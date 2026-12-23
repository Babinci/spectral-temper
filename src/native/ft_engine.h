// SPDX-License-Identifier: GPL-3.0-or-later
// Filter stages share a detector and the same 32 threshold points.
// Internal DSP IDs are independent of menu positions.
//   4 = Canopy (fixed-pole parallel bank, 72 fixed poles, min-phase LS weights, 0 ms)
//   6 = Heron (dual-window harmonic-free residual canceller, Live 0 ms / Efficient 3 ms)
//   7 = Swallow (adaptive tracking observer, 0 ms)
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>
#include "vmath.h"

#if defined(SFS_CLONES)
#define FT_CLONES SFS_CLONES
#else
#define FT_CLONES
#endif
#if defined(__GNUC__) && defined(__x86_64__) && defined(__ELF__) && !defined(SFS_NO_CLONES)
#include <immintrin.h>
#endif
namespace sfs_ft {

static constexpr int kBands = 240;
static constexpr int kMaxPoints = 32;
static constexpr int kBankPoles = 72;
static constexpr int kBankGrid = 240;
static constexpr int kCepN = 4096;
static constexpr double kPi = 3.14159265358979323846;
static constexpr double kLog2 = 0.69314718055994530942;
static constexpr double kDbToLn = 0.11512925464970228420;  // ln(10)/20

inline double flush_denorm(double x) {
    if (!std::isfinite(x)) return 0.0;
    return std::fabs(x) < 1e-24 ? 0.0 : x;
}

inline double clean_scalar(double x) {
#if defined(__x86_64__) || defined(_M_X64) || defined(__aarch64__)
    uint64_t bits, lo;
    constexpr double floor=1e-24;
    std::memcpy(&lo,&floor,sizeof lo);
    std::memcpy(&bits,&x,sizeof bits);
    const uint64_t mag=bits & 0x7fffffffffffffffULL;
    bits &= uint64_t(0)-uint64_t(mag-lo < 0x7ff0000000000000ULL-lo);
    std::memcpy(&x,&bits,sizeof bits);
    return x;
#else
    return !std::isfinite(x) || std::fabs(x)<1e-24 ? 0.0 : x;
#endif
}

inline double smoothstep(double u) {
    u = std::max(0.0, std::min(1.0, u));
    return u * u * (3.0 - 2.0 * u);
}

inline double db_to_rem(double db) {
    if (!std::isfinite(db) || db >= -1e-6) return 0.0;
    if (db < -60.0) db = -60.0;
    return std::max(0.0, std::min(0.999, 1.0 - std::exp(db * kDbToLn)));
}

inline double interp_cut_db(const double* cut240, double freq) {
    if (freq <= 20.0) return cut240[0];
    double pos = 24.0 * std::log(freq / 20.0) / kLog2;
    if (pos <= 0.0) return cut240[0];
    if (pos >= kBands - 1) return cut240[kBands - 1];
    int idx = (int)pos;
    double frac = pos - idx;
    return cut240[idx] * (1.0 - frac) + cut240[idx + 1] * frac;
}

struct BankState {
    double sr = 48000.0;
    double fc[kBankPoles] = {};
    double a1[kBankPoles] = {};
    double a2[kBankPoles] = {};
    double fgrid[kBankGrid] = {}, gridFr[kBankGrid] = {};
    int gridBase[kBankGrid] = {};
    // pinv transposed, 32-byte aligned rows for AVX2+FMA tiled GEMV.
    std::vector<double> pinv;
    std::vector<double> pinv_aligned_storage;
    const double* pinv_ptr = nullptr;
    std::vector<double> cep_re, cep_im;
    const double* bins=nullptr;
    int peaks=0;
    std::vector<double> guardGrid;
    double ceiling = 24, lastLimit[2] = {};
    const double* room[2] = {};
    double last_cut[2][kBands] = {};
    double last_w[2][2 * kBankPoles] = {};
    bool last_valid[2] = {};
    double s1[2][kBankPoles] = {};
    double s2[2][kBankPoles] = {};
    double b0[2][kBankPoles] = {};
    double b1[2][kBankPoles] = {};
    double db0[2][kBankPoles] = {};
    double db1[2][kBankPoles] = {};
    bool use_ms = false;
    // Optional external real FFT (e.g. pffftd from sfs_native.cpp):
    //   inverse=false: real[N] -> packed complex[N] (DC at [0], Nyq at [1], k>=1 at [2k, 2k+1])
    //   inverse=true:  packed complex[N] -> unscaled real[N]
    using RealFftFn = void (*)(void* ctx, const double* in, double* out, bool inverse);
    RealFftFn ext_rfft = nullptr;
    void* ext_rfft_ctx = nullptr;

    // A real/imag pair per butterfly. Reuse the same multiply order as cfft.
    struct BankFFT {
        std::array<double,kCepN> wr{}, wi{};
        std::array<int,kCepN> rev{};
        void prepare(){
            for(int i=1;i<kCepN;++i) rev[i]=(rev[i>>1]>>1)|((i&1)*(kCepN>>1));
            for(int h=1;h<kCepN;h*=2){
                const double a=2.0*kPi/(2*h), r=std::cos(a), t=std::sin(a);
                double x=1., y=0.;
                for(int j=0;j<h;++j){
                    wr[h+j]=x; wi[h+j]=y;
                    const double v=x*r-y*t;
                    y=x*t+y*r;
                    x=v;
                }
            }
        }
        template<bool inv>
        FT_CLONES void run(double* __restrict re,double* __restrict im) const {
            for(int i=0;i<kCepN;++i) if(i<rev[i]){
                std::swap(re[i],re[rev[i]]); std::swap(im[i],im[rev[i]]);
            }
            for(int h=1;h<kCepN;h*=2){
                for(int i=0;i<kCepN;i+=2*h){
                    for(int j=0;j<h;++j){
                        double x=wr[h+j], y=inv?wi[h+j]:-wi[h+j];
                        const int u=i+j,v=u+h;
                        const double r=re[u],t=im[u];
                        const double p=re[v]*x-im[v]*y,q=re[v]*y+im[v]*x;
                        re[u]=r+p; im[u]=t+q; re[v]=r-p; im[v]=t-q;
                    }
                }
            }
            if(inv) for(int i=0;i<kCepN;++i){re[i]*=1.0/kCepN; im[i]*=1.0/kCepN;}
        }
    } fft;
    int baseBin[kCepN/2+1]{}, needed[kCepN/2+1]{}, nNeeded=0;
    double fraction[kCepN/2+1]{};
    void prepare(double sample_rate) {
        sr = sample_rate;
        const int M = kBankPoles;
        const int K = kBankGrid;
        const int P = 2 * M;
        const int R = 2 * K;
        double fmin = 40.0;
        double fmax = std::min(18000.0, sr * 0.45);
        double log_ratio = std::log(fmax / fmin) / std::max(1, M - 1);
        double ratio = std::exp(log_ratio);
        for (int m = 0; m < M; ++m) {
            fc[m] = fmin * std::exp(log_ratio * m);
            double bw = fc[m] * (ratio - 1.0) * 1.2;
            double r = std::exp(-kPi * bw / sr);
            double w = 2.0 * kPi * fc[m] / sr;
            a1[m] = -2.0 * r * std::cos(w);
            a2[m] = r * r;
        }
        guardGrid.resize(721 * 2 * M);
        for (int k = 0; k <= 720; ++k) {
            const double a = -2*kPi*std::min(.5,20*std::exp(std::log(2.)*k/72)/sr);
            const double c=std::cos(a), s=std::sin(a);
            for (int m=0; m<M; ++m) {
                const double r=1+a1[m]*c+a2[m]*(c*c-s*s), i=a1[m]*s+a2[m]*(2*c*s);
                const double inv=1/(r*r+i*i);
                guardGrid[2*(k*M+m)] = r*inv;
                guardGrid[2*(k*M+m)+1] = (r*c+i*s)*inv;
            }
        }
        double lg_step = std::log(std::min(19500.0, sr * 0.48) / 25.0) / (K - 1);
        for (int k = 0; k < K; ++k) fgrid[k] = 25.0 * std::exp(lg_step * k);
        for(int k=0;k<K;++k){
            const double idx=std::max(0.0,std::min((double)(kCepN/2-1),fgrid[k]*kCepN/sr));
            gridBase[k]=(int)idx;
            gridFr[k]=idx-gridBase[k];
        }

        fft.prepare();
        for(int k=0;k<=kCepN/2;++k){
            const double hz=k*sr/kCepN;
            baseBin[k]=-1; fraction[k]=0;
            if(hz<20.0 || hz>20000.0) continue;
            const double u=std::min(double(kBands-1),std::max(0.,24.*std::log(hz/20.)/kLog2));
            baseBin[k]=int(u); fraction[k]=u-baseBin[k];
        }
        bool used[kCepN/2+1]={}; nNeeded=0;
        for(int i=0;i<kBankGrid;++i){
            const int k=int(std::max(0.,std::min(double(kCepN/2-1),fgrid[i]*kCepN/sr)));
            used[k]=used[k+1]=true;
        }
        for(int i=0;i<=kCepN/2;++i) if(used[i]) needed[nNeeded++]=i;
        // Build real design matrix A (R x P)
        std::vector<double> A(R * P, 0.0);
        for (int k = 0; k < K; ++k) {
            double ang = -2.0 * kPi * fgrid[k] / sr;
            double z1r = std::cos(ang), z1i = std::sin(ang);
            double z2r = z1r * z1r - z1i * z1i, z2i = 2.0 * z1r * z1i;
            for (int m = 0; m < M; ++m) {
                double dr = 1.0 + a1[m] * z1r + a2[m] * z2r;
                double di = a1[m] * z1i + a2[m] * z2i;
                double inv_d = 1.0 / (dr * dr + di * di + 1e-24);
                double h0r = dr * inv_d, h0i = -di * inv_d;
                double h1r = h0r * z1r - h0i * z1i;
                double h1i = h0r * z1i + h0i * z1r;
                A[k * P + 2 * m] = h0r;
                A[(k + K) * P + 2 * m] = h0i;
                A[k * P + 2 * m + 1] = h1r;
                A[(k + K) * P + 2 * m + 1] = h1i;
            }
        }

        // Solve (A^T A + lam I) pinv = A^T via Gauss-Jordan
        const double lam = 1e-4;
        std::vector<double> G(P * P, 0.0);
        for (int i = 0; i < P; ++i) {
            for (int j = i; j < P; ++j) {
                double s = 0.0;
                for (int r = 0; r < R; ++r) s += A[r * P + i] * A[r * P + j];
                if (i == j) s += lam;
                G[i * P + j] = G[j * P + i] = s;
            }
        }
        std::vector<double> invG(P * P, 0.0);
        for (int i = 0; i < P; ++i) invG[i * P + i] = 1.0;
        for (int i = 0; i < P; ++i) {
            int piv = i;
            double best = std::fabs(G[i * P + i]);
            for (int r = i + 1; r < P; ++r) {
                double v = std::fabs(G[r * P + i]);
                if (v > best) { best = v; piv = r; }
            }
            if (piv != i) {
                for (int c = 0; c < P; ++c) {
                    std::swap(G[i * P + c], G[piv * P + c]);
                    std::swap(invG[i * P + c], invG[piv * P + c]);
                }
            }
            double diag = G[i * P + i];
            if (std::fabs(diag) < 1e-18) diag = 1e-18;
            double id = 1.0 / diag;
            for (int c = 0; c < P; ++c) { G[i * P + c] *= id; invG[i * P + c] *= id; }
            for (int r = 0; r < P; ++r) {
                if (r == i) continue;
                double f = G[r * P + i];
                if (f == 0.0) continue;
                for (int c = 0; c < P; ++c) {
                    G[r * P + c] -= f * G[i * P + c];
                    invG[r * P + c] -= f * invG[i * P + c];
                }
            }
        }
        cep_re.assign(kCepN, 0.0);
        cep_im.assign(kCepN, 0.0);
        pinv.assign(P * R, 0.0);
        pinv_aligned_storage.assign(P * R + 8, 0.0);
        uintptr_t base_addr = (reinterpret_cast<uintptr_t>(pinv_aligned_storage.data()) + 31u) & ~uintptr_t(31u);
        double* pa = reinterpret_cast<double*>(base_addr);
        pinv_ptr = pa;
        for (int i = 0; i < P; ++i) {
            for (int r = 0; r < R; ++r) {
                double s = 0.0;
                for (int j = 0; j < P; ++j) s += invG[i * P + j] * A[r * P + j];
                pinv[r * P + i] = s;
                pa[r * P + i] = s;
            }
        }
        reset();
    }

    void reset() {
        std::memset(s1, 0, sizeof(s1));
        std::memset(s2, 0, sizeof(s2));
        std::memset(b0, 0, sizeof(b0));
        std::memset(b1, 0, sizeof(b1));
        std::memset(db0, 0, sizeof(db0));
        std::memset(db1, 0, sizeof(db1));
        last_valid[0] = last_valid[1] = false;
    }

#if defined(__GNUC__) && defined(__x86_64__) && defined(__ELF__) && !defined(SFS_NO_CLONES)
    __attribute__((target("avx2,fma"), noinline))
    void weights_fma(const double* __restrict y, double* __restrict w) const {
        constexpr int P = 2 * kBankPoles, R = 2 * kBankGrid;
        const double* __restrict mat = pinv_ptr ? pinv_ptr : pinv.data();
        for (int j = 0; j < P; j += 16) {
            __m256d a0 = _mm256_setzero_pd();
            __m256d a1 = _mm256_setzero_pd();
            __m256d a2 = _mm256_setzero_pd();
            __m256d a3 = _mm256_setzero_pd();
            if (j + 16 <= P) {
                for (int r = 0; r < R; ++r) {
                    const __m256d yr = _mm256_set1_pd(y[r]);
                    const double* row = mat + P * r + j;
                    a0 = _mm256_fmadd_pd(_mm256_load_pd(row),      yr, a0);
                    a1 = _mm256_fmadd_pd(_mm256_load_pd(row + 4),  yr, a1);
                    a2 = _mm256_fmadd_pd(_mm256_load_pd(row + 8),  yr, a2);
                    a3 = _mm256_fmadd_pd(_mm256_load_pd(row + 12), yr, a3);
                }
                _mm256_storeu_pd(w + j,      a0);
                _mm256_storeu_pd(w + j + 4,  a1);
                _mm256_storeu_pd(w + j + 8,  a2);
                _mm256_storeu_pd(w + j + 12, a3);
            }
        }
    }
#endif
    void weights(const double* y, double* __restrict w) const {
#if defined(__GNUC__) && defined(__x86_64__) && defined(__ELF__) && !defined(SFS_NO_CLONES)
        static_assert((2 * kBankPoles) % 16 == 0, "P must be multiple of 16");
        if (__builtin_cpu_supports("avx2") && __builtin_cpu_supports("fma")) {
            weights_fma(y, w);
            return;
        }
#endif
        constexpr int P = 2 * kBankPoles, R = 2 * kBankGrid;
        const double* __restrict mat = pinv_ptr ? pinv_ptr : pinv.data();
        for (int r = 0; r < R; ++r) {
            const double* row = mat + P * r;
            for (int j = 0; j < P; ++j) w[j] += row[j] * y[r];
        }
    }

    // Bound the fitted cut, including between the 240 design frequencies.
    // abs(1-R) >= 1-real(R). Scale both numerators together before ramping.
    void guard_fit(double* w, double limit, const double* budget, int ch) const {
        double scale=1;
        const double available=1-std::exp(-kDbToLn*limit);
        for(int p=0; p<peaks; ++p) for(int j0=-3;j0<=3;++j0) {
            if (bins[32+p] && bins[32+p]!=ch+1) continue;
            const int i=std::max(0,std::min(int(bins[p])+j0,720));
            const double* row=guardGrid.data()+i*2*kBankPoles;
            double r=0;
            for (int j=0; j<2*kBankPoles; ++j) r+=*row++ * w[j];
            const int k=std::min(i/3,239);
            const double cap=budget ? std::min(budget[k],budget[std::min(239,k+1)]) : available;
            if(r>0) scale=std::min(scale,cap/(1.03*r));
        }
        for (int j=0; j<2*kBankPoles; ++j) w[j]*=scale;
    }

    void solve_channel(int ch, const double* cut240, int hop_len) {
        double* re = cep_re.data();
        double* im = cep_im.data();
        double max_cut = 0.0;
        for (int i = 0; i < kBands; ++i) max_cut = std::max(max_cut, -cut240[i]);
        double inv_hop = 1.0 / std::max(1, hop_len);
        if (max_cut < 1e-4) {
            last_valid[ch] = false;
            for (int m = 0; m < kBankPoles; ++m) {
                db0[ch][m] = (0.0 - b0[ch][m]) * inv_hop;
                db1[ch][m] = (0.0 - b1[ch][m]) * inv_hop;
            }
            return;
        }
        // Cache hit: identical cut240 produces identical optimal weights (Lean: bank_cache_exact).
        const double limit=ceiling;
        if (!peaks && !room[ch] && last_valid[ch] && lastLimit[ch]==limit && std::memcmp(cut240, last_cut[ch], kBands * sizeof(double)) == 0) {
            for (int m = 0; m < kBankPoles; ++m) {
                db0[ch][m] = (last_w[ch][2 * m]     - b0[ch][m]) * inv_hop;
                db1[ch][m] = (last_w[ch][2 * m + 1] - b1[ch][m]) * inv_hop;
            }
            return;
        }
        // Causal minimum-phase target H_min from log-magnitude cepstrum
        if (ext_rfft) {
            // Fast path: two real FFTs via pffftd (input is real-even, then real-causal).
            auto lm_at = [&](int k) -> double {
                const int b = baseBin[k];
                const double f = fraction[k];
                double db = b < 0 ? 0.0 : b == kBands - 1 ? cut240[b] : cut240[b] * (1. - f) + cut240[b + 1] * f;
                if (db > 0.0) db = 0.0;
                if (db < -48.0) db = -48.0;
                return db * kDbToLn;
            };
            re[0] = lm_at(0);
            re[1] = lm_at(kCepN / 2);
            for (int k = 1; k < kCepN / 2; ++k) {
                re[2 * k] = lm_at(k);
                re[2 * k + 1] = 0.0;
            }
            ext_rfft(ext_rfft_ctx, re, im, true);
            const double invN = 1.0 / kCepN;
            im[0] *= invN;
            for (int k = 1; k < kCepN / 2; ++k) im[k] *= 2.0 * invN;
            im[kCepN / 2] *= invN;
            std::memset(im + kCepN / 2 + 1, 0, (kCepN / 2 - 1) * sizeof(double));
            ext_rfft(ext_rfft_ctx, im, re, false);
            // Convert packed spectrum to separate re/im for only needed bins using vmath.
            const double dc = std::exp(re[0]), nyq = std::exp(re[1]);
            for (int i = 0; i < nNeeded; ++i) {
                const int k = needed[i];
                if (k == 0) { im[0] = 0.0; }
                else if (k == kCepN / 2) { im[k] = 0.0; }
                else {
                    const double mag = vmath::vexp(re[2 * k]);
                    double s, c;
                    vmath::vsincos(re[2 * k + 1], &s, &c);
                    re[2 * k] = mag * c;
                    re[2 * k + 1] = mag * s;
                }
            }
            re[0] = dc; re[1] = nyq;
            double y[2 * kBankGrid];
            for (int k = 0; k < kBankGrid; ++k) {
                const int i0 = gridBase[k];
                const double fr = gridFr[k];
                double r0, im0, r1, im1;
                if (i0 == 0) { r0 = re[0]; im0 = 0.0; }
                else { r0 = re[2 * i0]; im0 = re[2 * i0 + 1]; }
                if (i0 + 1 == kCepN / 2) { r1 = re[1]; im1 = 0.0; }
                else { r1 = re[2 * (i0 + 1)]; im1 = re[2 * (i0 + 1) + 1]; }
                double hr = r0 * (1.0 - fr) + r1 * fr;
                double hi = im0 * (1.0 - fr) + im1 * fr;
                y[k] = 1.0 - hr;
                y[k + kBankGrid] = -hi;
            }
            double w[2 * kBankPoles] = {};
            weights(y, w);
            guard_fit(w,limit,room[ch],ch);
            lastLimit[ch]=limit;
            std::memcpy(last_cut[ch], cut240, kBands * sizeof(double));
            std::memcpy(last_w[ch], w, sizeof(w));
            last_valid[ch] = !peaks && !room[ch];
            for (int m = 0; m < kBankPoles; ++m) {
                double w0 = w[2 * m], w1 = w[2 * m + 1];
                if (!std::isfinite(w0)) w0 = 0.0;
                if (!std::isfinite(w1)) w1 = 0.0;
                db0[ch][m] = (w0 - b0[ch][m]) * inv_hop;
                db1[ch][m] = (w1 - b1[ch][m]) * inv_hop;
            }
            return;
        }
        for (int k = 0; k <= kCepN / 2; ++k) {
            const int b=baseBin[k];
            const double f=fraction[k];
            double db=b<0 ? 0.0 : b==kBands-1 ? cut240[b] : cut240[b]*(1.-f)+cut240[b+1]*f;
            if (db > 0.0) db = 0.0;
            if (db < -48.0) db = -48.0;
            double lm = db * kDbToLn;
            re[k] = lm; im[k] = 0.0;
            if (k > 0 && k < kCepN / 2) { re[kCepN - k] = lm; im[kCepN - k] = 0.0; }
        }
        fft.run<true>(re,im);
        for (int k = 1; k < kCepN / 2; ++k) { re[k] *= 2.0; im[k] *= 2.0; }
        for (int k = kCepN / 2 + 1; k < kCepN; ++k) { re[k] = 0.0; im[k] = 0.0; }
        fft.run<false>(re,im);
        for(int i=0;i<nNeeded;++i){
            const int k=needed[i];
            double mag = vmath::vexp(re[k]);
            double s, c;
            vmath::vsincos(im[k], &s, &c);
            re[k] = mag * c;
            im[k] = mag * s;
        }
        // Residual target R_tgt = 1 - H_min on fgrid
        double y[2 * kBankGrid];
        for (int k = 0; k < kBankGrid; ++k) {
            const int i0=gridBase[k];
            const double fr=gridFr[k];
            double hr = re[i0] * (1.0 - fr) + re[i0 + 1] * fr;
            double hi = im[i0] * (1.0 - fr) + im[i0 + 1] * fr;
            y[k] = 1.0 - hr;
            y[k + kBankGrid] = -hi;
        }
        double w[2*kBankPoles]={};
        weights(y,w);
        guard_fit(w,limit,room[ch],ch);
        lastLimit[ch]=limit;
        std::memcpy(last_cut[ch], cut240, kBands * sizeof(double));
        std::memcpy(last_w[ch], w, sizeof(w));
        last_valid[ch] = !peaks && !room[ch];
        for (int m = 0; m < kBankPoles; ++m) {
            double w0=w[2*m], w1=w[2*m+1];
            if (!std::isfinite(w0)) w0 = 0.0;
            if (!std::isfinite(w1)) w1 = 0.0;
            db0[ch][m] = (w0 - b0[ch][m]) * inv_hop;
            db1[ch][m] = (w1 - b1[ch][m]) * inv_hop;
        }
    }

    void solve_pair(const double* l,const double* r,int hop){
        solve_channel(0,l,hop);
        if(!peaks && !room[0] && std::memcmp(l,r,kBands*sizeof(double))==0 &&
           std::memcmp(b0[0],b0[1],sizeof b0[0])==0 && std::memcmp(b1[0],b1[1],sizeof b1[0])==0){
            std::memcpy(db0[1],db0[0],sizeof db0[0]);
            std::memcpy(db1[1],db1[0],sizeof db1[0]);
        } else solve_channel(1,r,hop);
    }

#if defined(__GNUC__) && defined(__x86_64__) && defined(__ELF__) && !defined(SFS_NO_CLONES)
    // Single YMM accumulator across all 72 poles: 1 horizontal sum per sample (vs 18 before),
    // FMA for pole recurrence + output, signed-bias IEEE-754 range check (Lean: sfs_clean_scalar_equiv).
    __attribute__((target("avx2,fma"), noinline))
    void tile_channel_fma(int ch, const double* __restrict x, double* __restrict acc, int n) {
        using M = long long __attribute__((vector_size(32)));
        const M sign = {0x7fffffffffffffffLL, 0x7fffffffffffffffLL,
                        0x7fffffffffffffffLL, 0x7fffffffffffffffLL};
        constexpr auto bias = 0x8000000000000000ULL - 0x3af357c299a88ea7ULL;
        constexpr auto lim_s = (long long)(0x7ff0000000000000ULL + bias);
        const __m256i vbias = _mm256_set1_epi64x((long long)bias);
        const __m256i vlim = _mm256_set1_epi64x(lim_s);
        for (int i = 0; i < n; ++i) {
            const __m256d xv = _mm256_set1_pd(x[i]);
            __m256d sum = _mm256_setzero_pd();
#pragma GCC unroll 6
            for (int m = 0; m < kBankPoles; m += 4) {
                const __m256d g0 = _mm256_add_pd(_mm256_loadu_pd(b0[ch] + m), _mm256_loadu_pd(db0[ch] + m));
                const __m256d g1 = _mm256_add_pd(_mm256_loadu_pd(b1[ch] + m), _mm256_loadu_pd(db1[ch] + m));
                const __m256d q1 = _mm256_loadu_pd(s1[ch] + m);
                const __m256d q2 = _mm256_loadu_pd(s2[ch] + m);
                const __m256d v = _mm256_fnmadd_pd(_mm256_loadu_pd(a2 + m), q2,
                                  _mm256_fnmadd_pd(_mm256_loadu_pd(a1 + m), q1, xv));
                const __m256i ab = _mm256_add_epi64(_mm256_and_si256(_mm256_castpd_si256(v), (__m256i)sign), vbias);
                const __m256i keep = _mm256_cmpgt_epi64(vlim, ab);
                const __m256d cur = _mm256_castsi256_pd(_mm256_and_si256(_mm256_castpd_si256(v), keep));
                sum = _mm256_fmadd_pd(g1, q1, _mm256_fmadd_pd(g0, cur, sum));
                _mm256_storeu_pd(b0[ch] + m, g0);
                _mm256_storeu_pd(b1[ch] + m, g1);
                _mm256_storeu_pd(s1[ch] + m, cur);
                _mm256_storeu_pd(s2[ch] + m, q1);
            }
            const __m128d lo = _mm256_castpd256_pd128(sum);
            const __m128d hi = _mm256_extractf128_pd(sum, 1);
            const __m128d s2_ = _mm_add_pd(lo, hi);
            const double out = _mm_cvtsd_f64(_mm_add_sd(s2_, _mm_unpackhi_pd(s2_, s2_)));
            acc[i] = clean_scalar(out);
        }
    }
#endif
    void tile(const double* xl,const double* xr,double* yl,double* yr,int n){
        static const double zero[2*kBankPoles]={};
        if(n<=2*kBankPoles && !std::memcmp(xl,zero,n*8) && !std::memcmp(xr,zero,n*8)
           && !std::memcmp(s1,zero,sizeof s1) && !std::memcmp(s2,zero,sizeof s2)
           && !std::memcmp(db0,zero,sizeof db0) && !std::memcmp(db1,zero,sizeof db1)){
            std::fill_n(yl,n,0.); std::fill_n(yr,n,0.);
            return;
        }
#if defined(__GNUC__) && defined(__x86_64__) && defined(__ELF__) && !defined(SFS_NO_CLONES)
        if (!use_ms && n <= 2 * kBankPoles && __builtin_cpu_supports("avx2") && __builtin_cpu_supports("fma")) {
            double rl[2 * kBankPoles], rr[2 * kBankPoles];
            if (!std::memcmp(xl, xr, n * sizeof(double))
                && !std::memcmp(b0[0], b0[1], sizeof b0[0]) && !std::memcmp(b1[0], b1[1], sizeof b1[0])
                && !std::memcmp(db0[0], db0[1], sizeof db0[0]) && !std::memcmp(db1[0], db1[1], sizeof db1[0])
                && !std::memcmp(s1[0], s1[1], sizeof s1[0]) && !std::memcmp(s2[0], s2[1], sizeof s2[0])) {
                tile_channel_fma(0, xl, rl, n);
                for (int i = 0; i < n; ++i) yl[i] = yr[i] = xl[i] - rl[i];
                std::memcpy(b0[1], b0[0], sizeof b0[0]); std::memcpy(b1[1], b1[0], sizeof b1[0]);
                std::memcpy(s1[1], s1[0], sizeof s1[0]); std::memcpy(s2[1], s2[0], sizeof s2[0]);
            } else {
                tile_channel_fma(0, xl, rl, n);
                tile_channel_fma(1, xr, rr, n);
                for (int i = 0; i < n; ++i) { yl[i] = xl[i] - rl[i]; yr[i] = xr[i] - rr[i]; }
            }
            return;
        }
#endif
        if(!std::memcmp(xl,xr,n*sizeof(double))
           && !std::memcmp(b0[0],b0[1],sizeof b0[0]) && !std::memcmp(b1[0],b1[1],sizeof b1[0])
           && !std::memcmp(db0[0],db0[1],sizeof db0[0]) && !std::memcmp(db1[0],db1[1],sizeof db1[0])
           && !std::memcmp(s1[0],s1[1],sizeof s1[0]) && !std::memcmp(s2[0],s2[1],sizeof s2[0])){
            for(int i=0;i<n;++i){
                double r; step_channel(0,xl[i],r);
                yl[i]=yr[i]=xl[i]-r;
            }
            std::memcpy(b0[1],b0[0],sizeof b0[0]); std::memcpy(b1[1],b1[0],sizeof b1[0]);
            std::memcpy(s1[1],s1[0],sizeof s1[0]); std::memcpy(s2[1],s2[0],sizeof s2[0]);
        } else for(int i=0;i<n;++i) step(xl[i],xr[i],yl[i],yr[i]);
    }
    // Keep the left fold in pole order. Only independent terms are vectorized.
#if defined(__GNUC__) && defined(__x86_64__) && defined(__ELF__) && !defined(SFS_NO_CLONES)
    __attribute__((target("avx2"),noinline))
    double channel4(int ch,double x){
        using V=double __attribute__((vector_size(32)));
        const V sign=_mm256_set1_pd(-0.);
        double out=0.;
#pragma GCC unroll 6
        for(int m=0;m<kBankPoles;m+=4){
            const V g0=_mm256_loadu_pd(b0[ch]+m)+_mm256_loadu_pd(db0[ch]+m);
            const V g1=_mm256_loadu_pd(b1[ch]+m)+_mm256_loadu_pd(db1[ch]+m);
            const V q1=_mm256_loadu_pd(s1[ch]+m),q2=_mm256_loadu_pd(s2[ch]+m);
            const V v=x-_mm256_loadu_pd(a1+m)*q1-_mm256_loadu_pd(a2+m)*q2;
            const V u=_mm256_andnot_pd(sign,v);
            const V cur=_mm256_and_pd(v,(V)((u>=1e-24)&(u<=__DBL_MAX__)));
            const V w=g0*cur+g1*q1;
            out=out+w[0]+w[1]+w[2]+w[3];
            _mm256_storeu_pd(b0[ch]+m,g0);_mm256_storeu_pd(b1[ch]+m,g1);
            _mm256_storeu_pd(s1[ch]+m,cur);_mm256_storeu_pd(s2[ch]+m,q1);
        }
        return clean_scalar(out);
    }
#endif
    inline void step_channel(int ch,double x,double& resid){
#if defined(__GNUC__) && defined(__x86_64__) && defined(__ELF__) && !defined(SFS_NO_CLONES)
        if(__builtin_cpu_supports("avx2")){
            resid=channel4(ch,x);
            return;
        }
#endif
        double terms[kBankPoles];
        for (int m = 0; m < kBankPoles; ++m) {
            b0[ch][m] += db0[ch][m];
            b1[ch][m] += db1[ch][m];
            double s_cur = clean_scalar(x - a1[m] * s1[ch][m] - a2[m] * s2[ch][m]);
            terms[m] = b0[ch][m] * s_cur + b1[ch][m] * s1[ch][m];
            s2[ch][m] = s1[ch][m];
            s1[ch][m] = s_cur;
        }
        double r=0.;
        for(double term:terms) r+=term;
        resid = flush_denorm(r);
    }

    inline void step(double in_l, double in_r, double& wet_l, double& wet_r) {
        if (use_ms) {
            double m = 0.5 * (in_l + in_r), s = 0.5 * (in_l - in_r);
            double rm = 0.0, rs = 0.0;
            step_channel(0, m, rm);
            step_channel(1, s, rs);
            double om = m - rm, os = s - rs;
            wet_l = om + os;
            wet_r = om - os;
        } else {
            double rl = 0.0, rr = 0.0;
            step_channel(0, in_l, rl);
            step_channel(1, in_r, rr);
            wet_l = in_l - rl;
            wet_r = in_r - rr;
        }
    }
};


// =========================================================================
// Type 6: Heron (dual-window canceller, Live 0 ms / Efficient 3 ms latency)
// Dual-window harmonic-free residual canceller (Heron)
// Keeps exact per-sample work; stable slot indexing; no whole-arena reset on retune.
// =========================================================================
// Lanes are carrier, lower side, upper side and window. Keep reduction order fixed.
#include "focus_v2.h"

// =========================================================================
// Type 7: Swallow (adaptive tracking observer, 0 ms latency)
// Adaptive tracking observer (Swallow)
// =========================================================================
struct FollowSlot {
    int active = 0;
    int chan = 0; // 0=linked stereo, 1=Mid, 2=Side
    double fc = 1000.0, q = 4.0;
    double b = 0.0, k = 1.0, c = 0.0, b_over_c = 0.0, st_scale = 0.0;
    double w0 = 0.0, lim = 0.0, step_k = 0.0, thr = 1e-6;
    double co = 1.0, si = 0.0, z_off = 0.0;
    double en_det = 0.0, en_lp = 0.0, g_sm = 0.0, env_fast = 0.0;
    double fast_c = 0.0, en_lp_c = 0.0, agc_k = 0.00004;
    int sil_cnt = 0, sil_delay = 16, sil_ramp = 16;
    double p = 0.0, h = 0.0, qq = 0.0, j = 0.0;
    double acc_num = 0.0, acc_den = 0.0;
    double str_cur = 0.0, str_step = 0.0;

    void reset_state() {
        z_off = 0.0;
        co = std::cos(w0); si = std::sin(w0);
        en_det = en_lp = g_sm = env_fast = 0.0;
        sil_cnt = 0;
        p = h = qq = j = 0.0;
        acc_num = acc_den = 0.0;
        str_cur = str_step = 0.0;
    }
    void configure(double sr, double f, double q_in) {
        double w = 2.0 * kPi * std::min(0.45 * sr, std::max(60.0, f)) / sr;
        double qc = std::min(40.0, std::max(0.3, q_in));
        double bw = std::sin(w) * 3.8 * std::pow(6.0 / qc, 0.32) * std::sqrt(1.0 + std::pow(qc / 34.0, 4.0))
                    / (6.0 * std::pow(1.0 + std::pow(qc / 6.0, 4.0), 0.45));
        b = bw / (1.0 + 0.5 * bw);
        k = 1.0 - b;
        c = std::sqrt(std::max(0.0, 1.0 - k * k));
        b_over_c = (c > 1e-18) ? (b / c) : 0.0;
        st_scale = b / (2.0 - b);
        w0 = w;
        lim = 0.095 * w * std::min(1.0, std::max(0.0, (qc - 5.0) / 6.0));
        double step = std::min(0.04, 0.60 * bw);
        double alpha = std::max(0.0, std::min(1.0, (qc - 10.0) / 6.0));
        step_k = (1.0 - alpha) * 0.12 * step * std::min(1.0, 32.0 * step)
                 + alpha * std::min(0.05, 0.07 * w * std::pow(18.0 / qc, 1.42));
        thr = std::pow(10.0, (-6.0 - 54.0) / 10.0);
        z_off = std::min(lim, std::max(-lim, z_off));
        co = std::cos(w0 + z_off);
        si = std::sin(w0 + z_off);
        const double tau_fast = std::max(0.002, std::min(0.045, 2.0 / std::max(60.0, f)));
        fast_c = 1.0 - std::exp(-1.0 / (tau_fast * sr));
        en_lp_c = 1.0 - std::exp(-1000.0 / (2.0 * sr));
        agc_k = 0.00004 * (48000.0 / sr);
        sil_delay = std::max(8, (int)(0.75 * sr / std::max(60.0, f)));
        sil_ramp = std::max(8, (int)(0.50 * sr / std::max(60.0, f)));
        fc = f; q = qc;
    }
};

struct FollowState {
    static constexpr double kTiny = 1e-22;
    double sr = 48000.0;
    double fast = 0.0, atk = 0.0, rel = 0.0;
    int tick = 0, count = 0, order[kMaxPoints]{};
    std::array<FollowSlot, kMaxPoints> slots;

    void prepare(double sample_rate) {
        sr = std::max(8000.0, sample_rate);
        fast = 1.0 - std::exp(-2400.0 / sr);
        atk = 1.0 - std::exp(-1000.0 / (0.08 * sr));
        rel = 1.0 - std::exp(-1000.0 / (140.0 * sr));
        reset();
    }
    void reset() {
        count = tick = 0;
        for (auto& s : slots) { s.active = 0; s.reset_state(); }
    }
    void update_hop(const double* cut_l, const double* cut_r,
                    const double* pt_on, const double* pt_freq, const double* pt_q,
                    const double* pt_chan, int hop_len, const double* shared) {
        count=0;
        double inv_hop = 1.0 / std::max(1, hop_len);
        for (int p = 0; p < kMaxPoints; ++p) {
            FollowSlot& s = slots[p];
            if (pt_on[p] < 0.5) {
                s.active = 0;
                s.str_cur = s.str_step = 0.0;
                continue;
            }
            double fc = std::max(60.0, std::min(sr * 0.45, pt_freq[p]));
            double q = std::max(0.3, std::min(40.0, pt_q[p]));
            int ch = std::max(0, std::min(2, (int)(pt_chan[p] + 0.5)));
            bool jump = !s.active || std::fabs(s.fc - fc) / std::max(60.0, fc) > 0.15 || s.chan != ch;
            if (!s.active || s.fc!=fc || s.q!=q) s.configure(sr,fc,q);
            order[count++]=p;
            s.active = 1;
            s.chan = ch;
            if (jump) s.reset_state();

            const bool own = ch == 0 && shared;
            double dbl = interp_cut_db(own ? shared : cut_l, fc);
            double dbr = own ? dbl : interp_cut_db(cut_r, fc);
            double str = 0.0;
            if (ch == 1) str = db_to_rem(dbl);
            else if (ch == 2) str = db_to_rem(dbr);
            else str = 0.5 * (db_to_rem(dbl) + db_to_rem(dbr));
            str = std::min(1.0, std::max(0.0, str));
            // End a zero ramp exactly. Even 1e-14 can steer the tracker
            // on re-entry through sqrt(gain * strength).
            if (std::abs(s.str_cur) < 1e-12) s.str_cur = 0.0;
            s.str_step = (str - s.str_cur) * inv_hop;
        }
    }
#if defined(__GNUC__)
    __attribute__((always_inline))
#endif
    static inline void run_pair(FollowSlot& u, double& l, double& r,
                                double atk_c, double rel_c, double fast_c, int cur_tick) {
        (void)fast_c;
        u.en_lp = clean_scalar(u.en_lp + u.en_lp_c * (u.en_det - u.en_lp));
        double en = u.en_lp;
        double g = en / (en + u.thr + kTiny);
        // atk_c >= rel_c. The larger candidate is attack on a rise, release on a fall.
        const double ag=u.g_sm+atk_c*(g-u.g_sm), rg=u.g_sm+rel_c*(g-u.g_sm);
        g = std::max(ag,rg);
        u.g_sm = clean_scalar(g);
        double v = std::sqrt(std::max(0.0, u.g_sm * u.str_cur));
        double p = u.p, h = u.h, q = u.qq, j = u.j;
        double st = u.st_scale * (p * p + h * h + q * q + j * j);
        double in_en = l * l + r * r;
        u.env_fast = clean_scalar(u.env_fast + u.fast_c * (in_en - u.env_fast));
        if (in_en > 0.01 * st) u.sil_cnt = 0;
        else if (u.sil_cnt < u.sil_delay + u.sil_ramp) u.sil_cnt++;
        double sil_w = 0.0;
        if (u.sil_cnt > u.sil_delay) {
            double ts = std::min(1.0, double(u.sil_cnt - u.sil_delay) / double(std::max(1, u.sil_ramp)));
            sil_w = ts * ts * (3.0 - 2.0 * ts);
        }
        double num = std::max(0.0, st - 4.0 * u.env_fast);
        double den = u.env_fast + 0.015 * st + kTiny;
        // Keep the scalar reference's rounding through the feedback path.
        double keep = 1.0 / (1.0 + std::max(u.agc_k * num / den, sil_w * (u.agc_k / 0.015)));
        p *= keep; h *= keep; q *= keep; j *= keep;
        double x = v * l, y = v * r;
        double a = u.k * p + u.c * x;
        double t = u.k * q + u.c * y;
        double rl = 0.5 * (u.b * x + u.c * p);
        double rs = 0.5 * (u.b * y + u.c * q);
        u.en_det = clean_scalar(0.5 * (rl * rl + rs * rs + 0.01 * in_en));
        l -= v * rl;
        r -= v * rs;
        u.p  = clean_scalar(u.co * a - u.si * h);
        u.h  = clean_scalar(u.si * a + u.co * h);
        u.qq = clean_scalar(u.co * t - u.si * j);
        u.j  = clean_scalar(u.si * t + u.co * j);
        if (u.lim > 0.0) {
            double z = u.b_over_c;
            u.acc_num -= ((x - z * p) * h + (y - z * q) * j) * z;
            u.acc_den += st;
            if (cur_tick == 15) {
                double dir = std::min(0.25, std::max(-0.25, u.acc_num / (u.acc_den + kTiny)));
                double zn = std::min(u.lim, std::max(-u.lim, 0.992 * u.z_off + u.step_k * dir));
                u.z_off = zn;
                u.co = std::cos(u.w0 + zn);
                u.si = std::sin(u.w0 + zn);
                u.acc_num = u.acc_den = 0.0;
            }
        }
    }
    inline void step(double in_l, double in_r, double& wet_l, double& wet_r) {
        double rl = in_l, rr = in_r;
        const int cur_tick = tick;
        for (int i = 0; i < count; ++i) {
            FollowSlot& s = slots[order[i]];
            s.str_cur += s.str_step;
            if (s.str_cur < 1e-7 && s.g_sm < 1e-7) continue;
            if (s.chan == 0) {
                run_pair(s, rl, rr, atk, rel, fast, cur_tick);
            } else {
                const double invs2 = 0.70710678118654752440;
                double m = (rl + rr) * invs2;
                double sd = (rl - rr) * invs2;
                double zero = 0.0;
                if (s.chan == 1) run_pair(s, m, zero, atk, rel, fast, cur_tick);
                else             run_pair(s, sd, zero, atk, rel, fast, cur_tick);
                rl = (m + sd) * invs2;
                rr = (m - sd) * invs2;
            }
        }
        tick = (tick + 1) & 15;
        wet_l = clean_scalar(rl);
        wet_r = clean_scalar(rr);
    }
#if defined(__GNUC__) && defined(__x86_64__) && defined(__ELF__) && !defined(SFS_NO_CLONES)
    // Lane j is point i+j processing sample k-j. The triangle on either
    // side runs scalar. No sample advances before its predecessor at a point.
    using V4=double __attribute__((vector_size(32)));
    using M4=long long __attribute__((vector_size(32)));
    static inline __attribute__((target("avx2"),always_inline)) V4 clean4(V4 x){
        using M4u = unsigned long long __attribute__((vector_size(32)));
        const M4 sign={0x7fffffffffffffffLL,0x7fffffffffffffffLL,0x7fffffffffffffffLL,0x7fffffffffffffffLL};
        constexpr auto bias=0x8000000000000000ULL-0x3af357c299a88ea7ULL;
        constexpr auto limit=(long long)(0x7ff0000000000000ULL+bias);
        const M4 ax=(M4)((M4u)((M4)x & sign)+bias);
        return (V4)((M4)x & (ax<limit));
    }
    inline void edge(int i,int k,double* yl,double* yr){
        auto& u=slots[order[i]];
        u.str_cur+=u.str_step;
        if(!(u.str_cur<1e-7 && u.g_sm<1e-7))
            run_pair(u,yl[k],yr[k],atk,rel,fast,(tick+k)&15);
    }
    template<bool mono>
    __attribute__((target("avx2"),noinline))
    void four(int i, double* yl, double* yr, int n) {
        for(int z=0;z<3;++z) for(int k=0;k<3-z;++k) edge(i+z,k,yl,yr);
        FollowSlot &a0=slots[order[i]], &a1=slots[order[i+1]], &a2=slots[order[i+2]], &a3=slots[order[i+3]];
        V4 str_cur={a0.str_cur,a1.str_cur,a2.str_cur,a3.str_cur};
        V4 str_step={a0.str_step,a1.str_step,a2.str_step,a3.str_step};
        V4 en_det={a0.en_det,a1.en_det,a2.en_det,a3.en_det};
        V4 en_lp={a0.en_lp,a1.en_lp,a2.en_lp,a3.en_lp};
        V4 g_sm={a0.g_sm,a1.g_sm,a2.g_sm,a3.g_sm};
        V4 p={a0.p,a1.p,a2.p,a3.p};
        V4 h={a0.h,a1.h,a2.h,a3.h};
        V4 qq={a0.qq,a1.qq,a2.qq,a3.qq};
        V4 j={a0.j,a1.j,a2.j,a3.j};
        V4 env_fast={a0.env_fast,a1.env_fast,a2.env_fast,a3.env_fast};
        V4 fast_v={a0.fast_c,a1.fast_c,a2.fast_c,a3.fast_c};
        V4 en_lp_v={a0.en_lp_c,a1.en_lp_c,a2.en_lp_c,a3.en_lp_c};
        V4 agc_v={a0.agc_k,a1.agc_k,a2.agc_k,a3.agc_k};
        V4 agc_sil_v={a0.agc_k/0.015,a1.agc_k/0.015,a2.agc_k/0.015,a3.agc_k/0.015};
        V4 sil_cnt={(double)a0.sil_cnt,(double)a1.sil_cnt,(double)a2.sil_cnt,(double)a3.sil_cnt};
        V4 sil_delay={(double)a0.sil_delay,(double)a1.sil_delay,(double)a2.sil_delay,(double)a3.sil_delay};
        V4 sil_ramp={(double)std::max(1,a0.sil_ramp),(double)std::max(1,a1.sil_ramp),(double)std::max(1,a2.sil_ramp),(double)std::max(1,a3.sil_ramp)};
        V4 sil_max={(double)(a0.sil_delay+a0.sil_ramp),(double)(a1.sil_delay+a1.sil_ramp),(double)(a2.sil_delay+a2.sil_ramp),(double)(a3.sil_delay+a3.sil_ramp)};
        V4 b={a0.b,a1.b,a2.b,a3.b};
        V4 c={a0.c,a1.c,a2.c,a3.c};
        V4 k={a0.k,a1.k,a2.k,a3.k};
        V4 st_scale={a0.st_scale,a1.st_scale,a2.st_scale,a3.st_scale};
        V4 co={a0.co,a1.co,a2.co,a3.co};
        V4 si={a0.si,a1.si,a2.si,a3.si};
        V4 thr={a0.thr,a1.thr,a2.thr,a3.thr};
        V4 lim={a0.lim,a1.lim,a2.lim,a3.lim};
        V4 b_over_c={a0.b_over_c,a1.b_over_c,a2.b_over_c,a3.b_over_c};
        V4 acc_num={a0.acc_num,a1.acc_num,a2.acc_num,a3.acc_num};
        V4 acc_den={a0.acc_den,a1.acc_den,a2.acc_den,a3.acc_den};
        V4 l={yl[2],yl[1],yl[0],0.}, r={yr[2],yr[1],yr[0],0.};
        const V4 zero={};
        const V4 one={1.,1.,1.,1.};
        const V4 two={2.,2.,2.,2.};
        const V4 three={3.,3.,3.,3.};
        const V4 four_v={4.,4.,4.,4.};
        const bool any_lim = (a0.lim > 0.) || (a1.lim > 0.) || (a2.lim > 0.) || (a3.lim > 0.);
        for(int t=3;t<n;++t){
            l=_mm256_permute4x64_pd(l,0x90); r=_mm256_permute4x64_pd(r,0x90);
            l[0]=yl[t]; r[0]=yr[t];
            if(mono){ r=l; qq=p; j=h; }
            str_cur+=str_step;
            const M4 skip=(str_cur<1e-7)&(g_sm<1e-7);
            en_lp=skip?en_lp:clean4(en_lp+en_lp_v*(en_det-en_lp));
            const V4 g=en_lp/(en_lp+thr+kTiny);
            const V4 ag=g_sm+atk*(g-g_sm), rg=g_sm+rel*(g-g_sm);
            g_sm=skip?g_sm:clean4(ag<rg?rg:ag);
            const V4 v=_mm256_sqrt_pd(_mm256_max_pd(g_sm*str_cur,zero));
            const V4 st=st_scale*(p*p+h*h+qq*qq+j*j);
            const V4 en=l*l+r*r;
            env_fast=skip?env_fast:clean4(env_fast+fast_v*(en-env_fast));
            const V4 next_sil=(en>0.01*st)?zero:((sil_cnt<sil_max)?(sil_cnt+one):sil_cnt);
            sil_cnt=skip?sil_cnt:next_sil;
            const V4 ts=_mm256_min_pd(one,_mm256_max_pd(zero,(sil_cnt-sil_delay)/sil_ramp));
            const V4 sil_w=ts*ts*(three-two*ts);
            const V4 num=_mm256_max_pd(zero,st-four_v*env_fast);
            const V4 den=env_fast+.015*st+kTiny;
            const V4 term_max=_mm256_max_pd(agc_v*num/den,sil_w*agc_sil_v);
            const V4 keep=one/(one+term_max);
            const V4 pp=p*keep, hh=h*keep, pq=qq*keep, jj=j*keep;
            const V4 x=v*l, y=v*r, al=k*pp+c*x, ar=k*pq+c*y;
            const V4 rl=.5*(b*x+c*pp), rr=.5*(b*y+c*pq);
            en_det=skip?en_det:clean4(.5*(rl*rl+rr*rr+.01*en));
            l=skip?l:l-v*rl; r=skip?r:r-v*rr;
            p=skip?p:clean4(co*al-si*hh);
            h=skip?h:clean4(si*al+co*hh);
            qq=skip?qq:clean4(co*ar-si*jj);
            j=skip?j:clean4(si*ar+co*jj);
            yl[t-3]=l[3]; yr[t-3]=r[3];
            if(any_lim){
                const M4 advance=(lim>0.)&~skip;
                acc_num=advance?acc_num-((x-b_over_c*pp)*hh+(y-b_over_c*pq)*jj)*b_over_c:acc_num;
                acc_den=advance?acc_den+st:acc_den;
                const int z=(tick+t+1)&15;
                if(z<4 && advance[z]){
                    FollowSlot& u=slots[order[i+z]];
                    double dir=std::min(.25,std::max(-.25,acc_num[z]/(acc_den[z]+kTiny)));
                    double zn=std::min(u.lim,std::max(-u.lim,.992*u.z_off+u.step_k*dir));
                    u.z_off=zn;
                    // Match scalar retuning. Tiny phase differences feed back
                    // into the next detector and can change silence decisions.
                    co[z]=std::cos(u.w0+zn);
                    si[z]=std::sin(u.w0+zn);
                    acc_num[z]=acc_den[z]=0.;
                }
            }
        }
        for(int z=0;z<3;++z){ yl[n-1-z]=l[z]; yr[n-1-z]=r[z]; }
        for(int z=0;z<4;++z) {
            auto& u=slots[order[i+z]];
            u.str_cur=str_cur[z];
            u.en_det=en_det[z];
            u.en_lp=en_lp[z];
            u.sil_cnt=(int)sil_cnt[z];
            u.g_sm=g_sm[z];
            u.p=p[z];
            u.h=h[z];
            u.qq=qq[z];
            u.j=j[z];
            u.env_fast=env_fast[z];
            u.co=co[z];
            u.si=si[z];
            u.acc_num=acc_num[z];
            u.acc_den=acc_den[z];
        }
        for(int z=1;z<4;++z) for(int k=n-z;k<n;++k) edge(i+z,k,yl,yr);
    }
#endif
    void tile(const double* xl,const double* xr,double* yl,double* yr,int n){
        for(int k=0;k<n;++k){yl[k]=xl[k];yr[k]=xr[k];}
        for(int i=0;i<count;++i){
            FollowSlot& s=slots[order[i]];
            if(s.str_cur==0. && s.str_step==0. && s.g_sm<1e-7) continue;
#if defined(__GNUC__) && defined(__x86_64__) && defined(__ELF__) && !defined(SFS_NO_CLONES)
            if (i+3<count && __builtin_cpu_supports("avx2")) {
                bool ok=true, same=!std::memcmp(yl,yr,n*8);
                for(int l=0;l<4;++l) {
                    const FollowSlot& u=slots[order[i+l]];
                    if(u.chan!=0) ok=false;
                    if(same && (std::memcmp(&u.p,&u.qq,8) || std::memcmp(&u.h,&u.j,8))) same=false;
                }
                if(ok){
                    if(same) four<true>(i,yl,yr,n);
                    else four<false>(i,yl,yr,n);
                    i+=3;
                    continue;
                }
            }
#endif
            for(int k=0;k<n;++k){
                const int cur_tick=(tick+k)&15;
                double &rl=yl[k], &rr=yr[k];
                s.str_cur += s.str_step;
                if (s.str_cur < 1e-7 && s.g_sm < 1e-7) continue;
                if (s.chan == 0) {
                    run_pair(s, rl, rr, atk, rel, fast, cur_tick);
                } else {
                    const double invs2 = 0.70710678118654752440;
                    double m = (rl + rr) * invs2;
                    double sd = (rl - rr) * invs2;
                    double zero = 0.0;
                    if (s.chan == 1) run_pair(s, m, zero, atk, rel, fast, cur_tick);
                    else             run_pair(s, sd, zero, atk, rel, fast, cur_tick);
                    rl = (m + sd) * invs2;
                    rr = (m - sd) * invs2;
                }
            }
        }
        for(int k=0;k<n;++k){
            yl[k]=clean_scalar(yl[k]); yr[k]=clean_scalar(yr[k]);
        }
        tick=(tick+n)&15;
    }

};

struct FilterEngine {
    double sr = 48000.0;
    int active_ft = 6;
    int target_ft = 6;
    int xfade_pos = 0;
    int xfade_len = 480;  // 10 ms
    int xfade_from = 6;
    BankState bank;
    FocusState focus;
    FollowState follow;

    void prepare(double sample_rate) {
        sr = std::max(8000.0, sample_rate);
        xfade_len = std::max(32, (int)(0.010 * sr + 0.5));
        bank.prepare(sr);
        focus.prepare(sr);
        follow.prepare(sr);
        xfade_pos = 0;
    }

    void reset_all() {
        bank.reset();
        focus.reset();
        follow.reset();
        xfade_pos = 0;
    }

    void set_mode(int new_ft, bool immediate) {
        if (new_ft != 4 && new_ft != 6 && new_ft != 7) return;
        if (immediate) {
            if (new_ft != active_ft || xfade_pos != 0) {
                reset_all();
                active_ft = new_ft;
                target_ft = new_ft;
                xfade_pos = 0;
            }
            return;
        }
        if (new_ft != target_ft) {
            xfade_from = active_ft;
            target_ft = new_ft;
            xfade_pos = 1;
            if (new_ft == 4) bank.reset();
            if (new_ft == 6) focus.reset();
            if (new_ft == 7) follow.reset();
        }
    }

    void on_hop(const double* cut_l, const double* cut_r, bool is_ms,
                const double* pt_on, const double* pt_freq, const double* pt_q,
                const double* pt_chan, int hop_len, const double* linked_cut = nullptr, bool shelves = false,
                const double* weights = nullptr) {
        int ft = (xfade_pos > 0) ? target_ft : active_ft;
        if (ft == 4) {
            bank.use_ms = is_ms;
            bank.solve_pair(cut_l,cut_r,hop_len);
        } else if (ft == 6) {
            focus.update_hop(cut_l, cut_r, pt_on, pt_freq, pt_q, pt_chan, hop_len, linked_cut, weights);
        } else if (ft == 7) {
            follow.update_hop(cut_l, cut_r, pt_on, pt_freq, pt_q, pt_chan, hop_len, shelves ? linked_cut : nullptr);
        }
    }

    inline void step_ft(int ft, double in_l, double in_r,
                        double& dry_l, double& dry_r, double& wet_l, double& wet_r) {
        dry_l = in_l;
        dry_r = in_r;
        if (ft == 4) {
            bank.step(in_l, in_r, wet_l, wet_r);
        } else if (ft == 6) {
            focus.step(in_l, in_r, dry_l, dry_r, wet_l, wet_r);
        } else if (ft == 7) {
            follow.step(in_l, in_r, wet_l, wet_r);
        } else {
            wet_l = in_l;
            wet_r = in_r;
        }
    }

    // Always returns wet aligned to dry so Delta = dry - wet is exact.
    inline void process_sample(double in_l, double in_r,
                               double& dry_l, double& dry_r, double& wet_l, double& wet_r) {
        if (xfade_pos > 0) {
            double t = (double)xfade_pos / (double)std::max(1, xfade_len);
            double w = 0.5 - 0.5 * std::cos(kPi * t);
            double dl_a = in_l, dr_a = in_r, wl_a = in_l, wr_a = in_r;
            double dl_b = in_l, dr_b = in_r, wl_b = in_l, wr_b = in_r;
            step_ft(xfade_from, in_l, in_r, dl_a, dr_a, wl_a, wr_a);
            step_ft(target_ft, in_l, in_r, dl_b, dr_b, wl_b, wr_b);
            dry_l = dl_a * (1.0 - w) + dl_b * w;
            dry_r = dr_a * (1.0 - w) + dr_b * w;
            wet_l = wl_a * (1.0 - w) + wl_b * w;
            wet_r = wr_a * (1.0 - w) + wr_b * w;
            xfade_pos++;
            if (xfade_pos > xfade_len) {
                active_ft = target_ft;
                xfade_pos = 0;
            }
            return;
        }
        step_ft(active_ft, in_l, in_r, dry_l, dry_r, wet_l, wet_r);
    }
};

}  // namespace sfs_ft
#undef FT_CLONES
