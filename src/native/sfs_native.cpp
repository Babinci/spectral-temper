// SPDX-License-Identifier: GPL-3.0-or-later
// Native kernels for the embedded Spectral Temper engine (VST3/CLAP builds only).
// N1: pffft-backed real FFTs that return WDL's values in natural bin order.
//   sfs_fft_real(buf,n)   == fft_real(buf,n) followed by fft_permute(buf,n/2), up to rounding
//   sfs_ifft_real(buf,n)  == fft_ipermute(buf,n/2) followed by ifft_real(buf,n), up to rounding
//   sfs_fft_permute / sfs_fft_ipermute: no-ops (spectra are already in natural order)
// WDL's forward real FFT is exactly 2x pffft's forward; both inverses agree.
#include "WDL/eel2/ns-eel.h"
#include "WDL/eel2/ns-eel-int.h"
#include <pffft/pffft_double.h>
#include <cstring>
#include "vmath.h"
#include <cmath>
#include <vector>
#include <algorithm>
#include <cstdint>
#if defined(__x86_64__) && !defined(SFS_NO_CLONES)
#include <xmmintrin.h>
#endif
#include "WDL/fft.h"

// AVX2 clones where the toolchain has ifunc (GCC/Clang on x86-64 ELF); elsewhere the baseline build.
#if defined(__x86_64__) && defined(__ELF__) && !defined(SFS_NO_CLONES)
#define SFS_CLONES __attribute__((target_clones("avx2","default")))
#else
#define SFS_CLONES
#endif
#include "ft_engine.h"
namespace {
// Exact positive zero only. No level threshold, timer or history reset.
#if defined(__GNUC__) && defined(__x86_64__) && defined(__ELF__) && !defined(SFS_NO_CLONES)
__attribute__((target("avx2"), noinline))
static bool empty_span_avx2(const double* p, int n) {
  const uint64_t* u = reinterpret_cast<const uint64_t*>(p);
  int i = 0;
  __m256i accv = _mm256_setzero_si256();
  for (; i + 3 < n; i += 4)
    accv = _mm256_or_si256(accv, _mm256_loadu_si256(reinterpret_cast<const __m256i*>(u + i)));
  if (!_mm256_testz_si256(accv, accv)) return false;
  uint64_t acc = 0;
  for (; i < n; ++i) acc |= u[i];
  return acc == 0;
}
#endif
static inline bool empty_span(const double* p, int n) {
  if (n <= 0 || n > 8192) return n == 0;
#if defined(__GNUC__) && defined(__x86_64__) && defined(__ELF__) && !defined(SFS_NO_CLONES)
  if (__builtin_cpu_supports("avx2")) return empty_span_avx2(p, n);
#endif
  uint64_t acc = 0;
  for (int i = 0; i < n; ++i) {
    uint64_t u;
    std::memcpy(&u, p + i, 8);
    if (u != 0) return false;
    acc |= u;
  }
  return acc == 0;
}
// Scoped RAII FTZ/DAZ guard for x86-64 SSE/AVX: protects intermediate DSP math from
// denormal microcode assists while restoring the host's exact MXCSR on exit.
#if defined(__x86_64__) && !defined(SFS_NO_CLONES)
struct ScopedDenormGuard {
  unsigned int prev;
  ScopedDenormGuard() : prev(_mm_getcsr()) { _mm_setcsr(prev | 0x8040u); }
  ~ScopedDenormGuard() { _mm_setcsr(prev); }
};
#else
struct ScopedDenormGuard {};
#endif
struct Fft {
  PFFFTD_Setup* setup[16]={};
  double *in=nullptr,*out=nullptr,*work=nullptr;
  Fft(){ in=(double*)pffftd_aligned_malloc(32768*8); out=(double*)pffftd_aligned_malloc(32768*8); work=(double*)pffftd_aligned_malloc(32768*8); }
  ~Fft(){ for(auto* s:setup) if(s) pffftd_destroy_setup(s); pffftd_aligned_free(in); pffftd_aligned_free(out); pffftd_aligned_free(work); }
  PFFFTD_Setup* get(int bits){ if(!setup[bits]) setup[bits]=pffftd_new_setup(1<<bits,PFFFT_REAL); return setup[bits]; }
};
struct Det;
void destroy_det(Det* p);

struct NativeScratch {
  Fft fft;
  std::vector<double> scratch_a, scratch_b, scratch_c, scratch_d;
  Det* det = nullptr;
  ~NativeScratch() { destroy_det(det); }
};

// Raw pointer TLS has a trivial destructor (no __cxa_thread_atexit), so dlclose/FreeLibrary
// unloads the engine library cleanly once every instance has been destroyed.
thread_local NativeScratch* tl_scratch = nullptr;
inline NativeScratch& ns() {
  if (tl_scratch) return *tl_scratch;
  static NativeScratch* fallback = new NativeScratch();
  return *fallback;
}

// Same size and page checks as WDL's eel_fft.h fft_func for real transforms.
double* real_buffer(EEL_F** blocks,EEL_F* start,EEL_F* length,int& bits){
  const int offs=(int)(*start+0.0001); int l=(int)(*length+0.0001); bits=0;
  while(l>1 && bits<15){ bits++; l>>=1; }
  if(bits<4) return nullptr;
  const int n=1<<bits;
  if(offs/NSEEL_RAM_ITEMSPERBLOCK!=(offs+n-1)/NSEEL_RAM_ITEMSPERBLOCK) return nullptr;
  EEL_F* p=__NSEEL_RAMAlloc(blocks,offs);
  if(!p || p==&nseel_ramalloc_onfail) return nullptr;
  return p;
}

EEL_F* NSEEL_CGEN_CALL sfs_fft_real(EEL_F** blocks,EEL_F* start,EEL_F* length){
  int bits; EEL_F* p=real_buffer(blocks,start,length,bits); if(!p) return start;
  const int n=1<<bits;
  if(n<32){ // pffft needs N>=32 for real transforms: WDL plus the natural reorder
    double t[32]; WDL_real_fft(p,n,0); std::memcpy(t,p,n*8);
    for(int k=0;k<n/2;k++){ int r=WDL_fft_permute(n/2,k); p[2*k]=t[2*r]; p[2*k+1]=t[2*r+1]; }
    return start; }
  auto& fft = ns().fft;
  std::memcpy(fft.in,p,n*8);
  pffftd_transform_ordered(fft.get(bits),fft.in,fft.out,fft.work,PFFFT_FORWARD);
  for(int i=0;i<n;i++) p[i]=2*fft.out[i];
  return start;
}
EEL_F* NSEEL_CGEN_CALL sfs_ifft_real(EEL_F** blocks,EEL_F* start,EEL_F* length){
  int bits; EEL_F* p=real_buffer(blocks,start,length,bits); if(!p) return start;
  const int n=1<<bits;
  if(n<32){ double t[32]; std::memcpy(t,p,n*8);
    for(int k=0;k<n/2;k++){ int r=WDL_fft_permute(n/2,k); p[2*r]=t[2*k]; p[2*r+1]=t[2*k+1]; }
    WDL_real_fft(p,n,1); return start; }
  auto& fft = ns().fft;
  std::memcpy(fft.in,p,n*8);
  pffftd_transform_ordered(fft.get(bits),fft.in,fft.out,fft.work,PFFFT_BACKWARD);
  std::memcpy(p,fft.out,n*8);
  return start;
}
EEL_F* NSEEL_CGEN_CALL sfs_noop(EEL_F**,EEL_F* start,EEL_F*){ return start; }
}


// ---------------------------------------------------------------------------
// Access to EEL memory that may straddle a 64K page: a pointer when contiguous, else a gathered copy.
namespace {
struct View {
  EEL_F** blocks; int addr; int n; EEL_F* p; bool copy=false; std::vector<double> tmp;
  View(EEL_F** b,double a,int len,bool load=true):blocks(b),addr((int)(a+0.0001)),n(len){
    EEL_F* first=__NSEEL_RAMAlloc(blocks,addr);
    if(n>0 && addr/NSEEL_RAM_ITEMSPERBLOCK==(addr+n-1)/NSEEL_RAM_ITEMSPERBLOCK && first!=&nseel_ramalloc_onfail){ p=first; return; }
    copy=true; tmp.resize(n); p=tmp.data();
    if(load) for(int i=0;i<n;i++){ EEL_F* q=__NSEEL_RAMAlloc(blocks,addr+i); tmp[i]=q==&nseel_ramalloc_onfail?0:*q; }
  }
  void store(){ if(copy) for(int i=0;i<n;i++){ EEL_F* q=__NSEEL_RAMAlloc(blocks,addr+i); if(q!=&nseel_ramalloc_onfail) *q=tmp[i]; } }
  double& operator[](int i){ return p[i]; }
};
int bits_of(int n){ int b=0; while((1<<b)<n) b++; return b; }


double* aligned_scratch(std::vector<double>& v,int n){ if((int)v.size()<n+8) v.assign(n+8,0.0); auto p=(uintptr_t)v.data(); return (double*)((p+31)&~(uintptr_t)31); }

inline double band_power(const double* buf,int b,View& starts,View& counts,View& norms,View& idx,View& w){
  int pos=(int)starts[b]; const int count=(int)counts[b]; double sum=0;
  for(int c=0;c<count;c++,pos++){ const int k=(int)idx[pos]; const double re=buf[2*k],im=buf[2*k+1]; sum+=w[pos]*(re*re+im*im); }
  return sum*norms[b];
}
SFS_CLONES
void two_products(const double* __restrict spec, const double* cur,const double* prev,
                  double* __restrict x, double* __restrict z,int n){
  for(int i=0;i<n;i+=2){
    const double r=2*spec[i], j=2*spec[i+1];
    x[i]=r*cur[i]-j*cur[i+1]; x[i+1]=j*cur[i]+r*cur[i+1];
    z[i]=r*prev[i]-j*prev[i+1]; z[i+1]=j*prev[i]+r*prev[i+1];
  }
  x[0]=2*spec[0]*cur[0]; x[1]=2*spec[1]*cur[1];
  z[0]=2*spec[0]*prev[0]; z[1]=2*spec[1]*prev[1];
}
// inverse_product: DC/Nyquist real products, complexmul over (n/2)&~1 pairs, inverse FFT into out.
inline void inverse_product(Fft& fft,double* buf,const double* mask,int n,double* out){
  const double dc=buf[0]*mask[0], ny=buf[1]*mask[1];
  const int pairs=(n/2)&~1;
  for(int k=0;k<pairs;k++){ const double re=buf[2*k],im=buf[2*k+1]; buf[2*k]=re*mask[2*k]-im*mask[2*k+1]; buf[2*k+1]=im*mask[2*k]+re*mask[2*k+1]; }
  buf[0]=dc; buf[1]=ny;
  pffftd_transform_ordered(fft.get(bits_of(n)),buf,out,fft.work,PFFFT_BACKWARD);
}
// sfs_stream(ring,idx,pos,h,n,prev,cur,morph,dst,fade): stream_sample, including its 16-sample tiles.
// stream_sample on resolved pointers (ring: 16384, banks: 16384+size, dst: h, fade: 4096 doubles).
inline double taps(const double* ring,int idx,int pos,int size,const double* prev,const double* cur,bool morph,double* dst,const double* fade){
  const int fo=size==16384?2048:0;
  double old=0,nw=0; const int m=(pos&15)+1;
  if(idx>=m-1){
    const double* z=ring+idx;
    if(morph){
      for(int k=0;k<m;k++){ nw+=z[-k]*cur[k]; old+=z[-k]*prev[k]; }
      nw=old+fade[fo+pos]*(nw-old);
    } else for(int k=0;k<m;k++) nw+=z[-k]*cur[k];
  } else if(morph){
    for(int k=0;k<m;k++){ const double z=ring[(idx-k)&16383]; nw+=z*cur[k]; old+=z*prev[k]; }
    nw=old+fade[fo+pos]*(nw-old);
  } else for(int k=0;k<m;k++) nw+=ring[(idx-k)&16383]*cur[k];
  return dst[pos]+2*nw;
}
SFS_CLONES
double stream_ptr(const double* ring,int idx,int pos,int h,int size,const double* prev,const double* cur,bool morph,double* dst,const double* fade){
  auto& st = ns(); auto& fft = st.fft;
  const int fo=size==16384?2048:0;
  if(pos==0) std::memset(dst,0,h*8);
  if((pos&15)==0){
    int b,n,count,off;
    if(pos==0){ b=h;n=size;count=n-h;off=16384; } else { b=pos&(-pos);n=2*b;count=b;off=n; }
    double* sa=aligned_scratch(st.scratch_a,n); double* sb=aligned_scratch(st.scratch_b,n); double* t=aligned_scratch(st.scratch_c,n);
    const int src=(idx-count)&16383, len=std::min(count,16384-src);
    std::memcpy(sa,ring+src,len*8); if(len<count) std::memcpy(sa+len,ring,(count-len)*8);
    if(empty_span(sa,count)) return taps(ring,idx,pos,size,prev,cur,morph,dst,fade);
    std::memset(sa+count,0,b*8);
    pffftd_transform_ordered(fft.get(bits_of(n)),sa,t,fft.work,PFFFT_FORWARD);
    const double inv=.5/n; double* out=dst+pos;
    if(morph){
      two_products(t,cur+off,prev+off,sa,sb,n);
      pffftd_transform_ordered(fft.get(bits_of(n)),sb,t,fft.work,PFFFT_BACKWARD);
      std::memcpy(sb+count,t+count,b*8);
      pffftd_transform_ordered(fft.get(bits_of(n)),sa,t,fft.work,PFFFT_BACKWARD);
      for(int k=0;k<b;k++){ const double w=fade[fo+pos+k]; out[k]+=inv*(sb[count+k]+w*(t[count+k]-sb[count+k])); }
    } else {
      for(int i=0;i<n;i++) sa[i]=2*t[i];
      inverse_product(fft,sa,cur+off,n,t);
      for(int k=0;k<b;k++) out[k]+=inv*t[count+k];
    }
  }
  return taps(ring,idx,pos,size,prev,cur,morph,dst,fade);
}
double stream_core(EEL_F** blocks,double ring_,double idx_,double pos_,double h_,double size_,double prev_,double cur_,double morph_,double dst_,double fade_){
  const int size=(int)(size_+.0001), h=(int)(h_+.0001);
  View ring(blocks,ring_,16384), prev(blocks,prev_,16384+size), cur(blocks,cur_,16384+size), dst(blocks,dst_,h), fade(blocks,fade_,4096);
  return stream_ptr(ring.p,(int)(idx_+.0001),(int)(pos_+.0001),h,size,prev.p,cur.p,morph_!=0,dst.p,fade.p);
}
EEL_F NSEEL_CGEN_CALL sfs_stream(void* opaque,INT_PTR np,EEL_F** a){
  return stream_core((EEL_F**)opaque,*a[0],*a[1],*a[2],*a[3],*a[4],*a[5],*a[6],*a[7],*a[8],*a[9]);
}
}


// ---------------------------------------------------------------------------
// N4: dsp_detector (with harmonic protection, point scores, point targets and frequency smoothing).
namespace {
inline double emax(double a,double b){ return a>b?a:b; }   // EEL x64: max returns b on ties
inline double emin(double a,double b){ return b<a?b:a; }
struct Det {
  // arguments
  double *input,*ema,*previous,*smooth,*dst,*point_state; double w; int channel; bool activity_ok;
  double s1,s2,s7,s8,s12,s13,s14,sharp_curve,speed_curve,depth_curve; int mode; double samples_seen,long_fft,hop,srate,power_db,fast,slow; bool depth_negative,meter_monitor;
  double *init_l,*init_r,*hold,*r0p,*r1p,*blendp,*last_sharp,*last_sharp_curve,*floor_gate_p,*cal_p,*meter_ex_p;
  int det_n=0; double det_s[32]; const double *det_w=nullptr,*cut_w=nullptr;
  const double* shf=nullptr; bool sh_on=false;   // point Sharpness field of this detector
  const double *zatt=nullptr,*zbst=nullptr,*zmsk=nullptr,*poff=nullptr,*zcap=nullptr;
  double *alpha,*mirror,*hoff,*grid,*hwidth,*htaper,*point_offset,*cal_audio,*ear,*limit,*depth_count,*depth_offsets,*depth_amounts,*margin,*attack,*release;
  // per-thread cached derived sharpness state (recomputed whenever instance slider8/sharp_curve changes)
  double local_s8=-999, local_sc=-1;
  double sigma_det=0, det_r0=0, det_r1=1, det_blend=0, ref_h=15, ib_mix=0, e_mix=0, global_g=0;
  // scratch
  double le[240],base0[240],trimmed[240],prom[240],scores[240],z[240],tmp[240],combined[240],pad[272],scratch[240],fac[240],shtmp[240];
  double pref[241],det_score[240],vh_pre[240],vh_suf[240],sh_eff[240];
  double floor_gate=0,knee=0;
  double target_of(double score,double offset,int i,double band_s14){
    const double excess=(score-s2-offset)*floor_gate;
    const double soft=excess<=0 ? 0 : excess>=knee ? excess-.5*knee : excess*excess/(2*knee);
    const double raw_cut=3*(s1/100)*ear[i]*soft;
    const double cap=emax(0,1.35*score-emin(0,offset)-emin(0,s2));
    return -emin(band_s14,emin(cap,raw_cut))*limit[i]*w;
  }
  void harmonic_protect(){
    double best_merit=0,best_c=0; int best_k=0;
    for(int k=44;k<44+56;k++){
      double t1=-1000000,t2=-1000000,t3=-1000000,t4=-1000000,total=0;
      for(int j=0;j<6;j++){
        const double v=prom[k+(int)hoff[j]];
        total+=emax(0,emin(12,v));
        if(v>t1){ t4=t3;t3=t2;t2=t1;t1=v; } else if(v>t2){ t4=t3;t3=t2;t2=v; } else if(v>t3){ t4=t3;t3=v; } else if(v>t4) t4=v;
      }
      const double confidence=emax(0,emin(1,(t4-3.5)/1.5)), merit=confidence*total;
      if(merit>best_merit){ best_merit=merit; best_k=k; best_c=confidence; }
    }
    if(best_merit>0){
      const double s0=scores[best_k],s1_=scores[best_k+24],s2_=scores[best_k+38],s3=scores[best_k+48];
      const double reference=best_c*emax(0,emin(18,(s0+s1_+s2_+s3-emin(emin(s0,s1_),emin(s2_,s3))-emax(emax(s0,s1_),emax(s2_,s3)))*.5));
      const double f0=grid[best_k];
      for(int i=0;i<240;i++){
        const double f=grid[i], ratio=f/f0, harmonic=std::floor(ratio+.5);
        if(harmonic>=1 && htaper[i]>0 && ratio<12){
          double mask=emax(0,emin(1,(2-std::fabs(f-harmonic*f0)/hwidth[i])/.75));
          mask*=emax(0,emin(1,(12-ratio)*.25))*htaper[i];
          const double amount=reference*mask;
          scores[i]-=emin(emax(scores[i],0),amount);
        }
      }
    }
  }
  // Listens to (detect width; see dsp_apply_detect in the JSFX): same operations in the same order.
  void apply_detect(){
    constexpr double kTenDbToLn = 0.23025850929940456840; // ln(10)/10
    for(int k=0;k<det_n;k++){
      const double* w=det_w+k*240; double sum=0;
      for(int b=0;b<240;b++) if(w[b]>0) sum+=w[b]*vmath::vexp(scores[b]*kTenDbToLn);
      det_s[k]=10*std::log10(emax(sum,0.000000000000000000000000000001));
    }
    for(int k=0;k<det_n;k++){
      const double* cw=cut_w+k*240;
      for(int b=0;b<240;b++){ const double cc=cw[b]; if(cc>0) scores[b]+=cc*(det_s[k]-scores[b]); }
    }
  }
  void smooth_point_scores(){
    std::memcpy(z,scores,sizeof z);
    for(int pass=0;pass<3;pass++){
      double sum=0; for(int j=-4;j<=4;j++) sum+=z[(int)mirror[j]];
      for(int i=0;i<240;i++){ tmp[i]=sum/9; sum+=z[(int)mirror[i+5]]-z[(int)mirror[i-4]]; }
      std::memcpy(z,tmp,sizeof z);
    }
  }
  void compute_sharp_derived(double sv,double sc,bool write_eel){
    if(std::fabs(sc-1.0)<0.00001){
      if(write_eel){
        double sig;
        if(sv>100) sig=.5*emax(0,emin(1,(125-sv)/25));
        else { const double u=1-emax(0,emin(1,sv/100)); sig=.5+2.5*std::pow(u,2.321928); }
        *r0p=emax(0,emin(4,std::floor((std::sqrt(1+4*sig*sig)-1)/2)));
        *r1p=emin(5,*r0p+1);
        *blendp=(sig*sig-*r0p*(*r0p+1))/emax(1,*r1p*(*r1p+1)-*r0p*(*r0p+1));
      }
      sigma_det=0; det_r0=0; det_r1=1; det_blend=0;
      ref_h=15; ib_mix=0; e_mix=0;
      if(sv>125){ const double q=(emin(150,sv)-125)/25; global_g=.50*(q*q); } else global_g=0;
    } else if(std::fabs(sc-2.0)<0.00001){
      const double s=emax(0,emin(150,sv));
      const double sig50=.5+2.5*std::pow(.5,2.321928);
      const double l10=std::log(10/sig50);
      const double s3=50*(1-std::log(3/sig50)/l10);
      if(write_eel){
        double sig=0;
        if(s<50) sig=sig50*std::pow(10/sig50,1-s/50);
        else if(s<75) sig=sig50*std::pow((75-s)/25,l10/2);
        *r0p=emax(0,emin(9,std::floor((std::sqrt(1+4*sig*sig)-1)/2)));
        *r1p=emin(10,*r0p+1);
        *blendp=(sig*sig-*r0p*(*r0p+1))/emax(1,*r1p*(*r1p+1)-*r0p*(*r0p+1));
      }
      if(s<s3){
        const double t=emax(0,emin(1,(s3-s)/s3));
        const double wf=emax(0,emin(1,(s3-s)/6));
        sigma_det=5*t;
        det_r0=emax(0,emin(9,std::floor((std::sqrt(1+4*sigma_det*sigma_det)-1)/2)));
        det_r1=emin(10,det_r0+1);
        det_blend=(sigma_det*sigma_det-det_r0*(det_r0+1))/emax(1,det_r1*(det_r1+1)-det_r0*(det_r0+1));
        ref_h=15+21*t;
        ib_mix=wf;
        e_mix=wf;
      } else {
        sigma_det=0; det_r0=0; det_r1=1; det_blend=0;
        ref_h=15; ib_mix=0; e_mix=0;
      }
      if(s>75){ const double q=(s-75)/75; global_g=.50*(q*q); } else global_g=0;
    } else {
      const double s=emax(0,emin(150,sv));
      const double sig50=.5+2.5*std::pow(.5,2.321928);
      const double l10=std::log(10/sig50);
      const double lmax=std::log(16/sig50);
      const double la=lmax-l10;
      const double u3=(-l10+std::sqrt(l10*l10+4*la*std::log(3/sig50)))/(2*la);
      const double s3=50*(1-u3);
      if(write_eel){
        double sig=0;
        if(s<50){ const double u=1-s/50; sig=sig50*std::exp(l10*u+la*u*u); }
        else if(s<75) sig=sig50*std::pow((75-s)/25,l10/2);
        *r0p=emax(0,emin(15,std::floor((std::sqrt(1+4*sig*sig)-1)/2)));
        *r1p=emin(16,*r0p+1);
        *blendp=(sig*sig-*r0p*(*r0p+1))/emax(1,*r1p*(*r1p+1)-*r0p*(*r0p+1));
      }
      if(s<s3){
        const double t=emax(0,emin(1,(s3-s)/s3));
        const double wf=emax(0,emin(1,(s3-s)/6));
        sigma_det=6*t;
        det_r0=emax(0,emin(15,std::floor((std::sqrt(1+4*sigma_det*sigma_det)-1)/2)));
        det_r1=emin(16,det_r0+1);
        det_blend=(sigma_det*sigma_det-det_r0*(det_r0+1))/emax(1,det_r1*(det_r1+1)-det_r0*(det_r0+1));
        ref_h=15+27*t;
        ib_mix=wf;
        e_mix=wf;
      } else {
        sigma_det=0; det_r0=0; det_r1=1; det_blend=0;
        ref_h=15; ib_mix=0; e_mix=0;
      }
      if(s>75){ const double q=(s-75)/75; global_g=.50*(q*q); } else global_g=0;
    }
  }
  void update_sharpness(){
    const bool need_eel=!(std::fabs(s8-*last_sharp)<0.00001) || !(std::fabs(sharp_curve-*last_sharp_curve)<0.00001);
    if(need_eel){
      compute_sharp_derived(s8,sharp_curve,true);
      *last_sharp=s8; *last_sharp_curve=sharp_curve;
      local_s8=s8; local_sc=sharp_curve;
    } else if(local_s8!=*last_sharp || local_sc!=*last_sharp_curve){
      compute_sharp_derived(*last_sharp,*last_sharp_curve,false);
      local_s8=*last_sharp; local_sc=*last_sharp_curve;
    }
  }
  void box_blur(const double* src,double* out,double r0,double r1,double blend){
    const int i0=(int)r0, i1=(int)r1;
    std::memcpy(out,src,240*8);
    for(int pass=0;pass<3;pass++){
      std::memcpy(pad+16,out,240*8);
      for(int j=0;j<16;j++){ pad[15-j]=out[j]; pad[16+240+j]=out[239-j]; }
      double sum0=0,sum1=0;
      for(int j=-i1;j<=i1;j++){ sum1+=pad[16+j]; if(std::abs(j)<=r0) sum0+=pad[16+j]; }
      for(int b=0;b<240;b++){
        const double out0=sum0/(2*r0+1), out1=sum1/(2*r1+1);
        scratch[b]=out0*(1-blend)+out1*blend;
        if(b<239){ sum0+=pad[16+b+i0+1]-pad[16+b-i0]; sum1+=pad[16+b+i1+1]-pad[16+b-i1]; }
      }
      std::memcpy(out,scratch,240*8);
    }
  }
  void smooth_frequency(const double* src,double* out){
    update_sharpness();
    if(*r0p==0 && *blendp==0) std::memcpy(out,src,240*8);
    else box_blur(src,out,*r0p,*r1p,*blendp);
  }
  void run(){
    double frame_mean=0; for(int i=0;i<240;i++) frame_mean+=input[i]; frame_mean/=240;
    const bool active=s2<28 && samples_seen>=long_fft && frame_mean>0.000000000000000001 && activity_ok;
    double init=channel==0?*init_l:*init_r;
    if(active){
      update_sharpness();
      double flux=0,mean_le=0;
      for(int i=0;i<240;i++){
        const double raw=power_db*std::log(emax(input[i],0.000000000001));
        if(init!=0) ema[i]+=alpha[i]*(input[i]-ema[i]); else { ema[i]=input[i]; previous[i]=raw; }
        le[i]=power_db*std::log(emax(ema[i],0.000000000001));
        mean_le+=le[i];
        if(raw-previous[i]>4) flux+=1;
        previous[i]=raw;
      }
      init=1; mean_le/=240;
      const int h0=(int)std::floor(ref_h), h1=std::min(42,h0+1);
      const double hf=ref_h-h0;
      if(ib_mix>0){
        pref[0]=0; for(int i=0;i<240;i++) pref[i+1]=pref[i]+le[i];
        double sum=0; if(ib_mix<1) for(int j=-15;j<=15;j++) sum+=le[(int)mirror[j]];
        for(int i=0;i<240;i++){
          const int lo0=std::max(0,i-h0), hi0=std::min(239,i+h0);
          const double m0=(pref[hi0+1]-pref[lo0])/(hi0-lo0+1);
          const int lo1=std::max(0,i-h1), hi1=std::min(239,i+h1);
          const double m1=(pref[hi1+1]-pref[lo1])/(hi1-lo1+1);
          const double mean_ib=m0+hf*(m1-m0);
          base0[i]=ib_mix<1 ? (sum/31)*(1-ib_mix)+mean_ib*ib_mix : mean_ib;
          trimmed[i]=emax(base0[i]-2.5,emin(base0[i]+2.5,le[i]));
          if(ib_mix<1) sum+=le[(int)mirror[i+16]]-le[(int)mirror[i-15]];
        }
      } else {
        double sum=0; for(int j=-15;j<=15;j++) sum+=le[(int)mirror[j]];
        for(int i=0;i<240;i++){
          base0[i]=sum/31;
          trimmed[i]=emax(base0[i]-2.5,emin(base0[i]+2.5,le[i]));
          sum+=le[(int)mirror[i+16]]-le[(int)mirror[i-15]];
        }
      }
      if(*hold>0) *hold*=std::exp(-hop/(.015*srate));
      if(10*std::log(emax(fast,0.00000000000000000001)/emax(slow,0.00000000000000000001))/std::log(10.0)>6 && flux/240>.45) *hold=1;
      knee=emax(.001,s13);
      if(ib_mix>0){
        pref[0]=0; for(int i=0;i<240;i++) pref[i+1]=pref[i]+trimmed[i];
        double sum=0; if(ib_mix<1) for(int j=-15;j<=15;j++) sum+=trimmed[(int)mirror[j]];
        for(int i=0;i<240;i++){
          const int lo0=std::max(0,i-h0), hi0=std::min(239,i+h0);
          const double m0=(pref[hi0+1]-pref[lo0])/(hi0-lo0+1);
          const int lo1=std::max(0,i-h1), hi1=std::min(239,i+h1);
          const double m1=(pref[hi1+1]-pref[lo1])/(hi1-lo1+1);
          const double mean_ib=m0+hf*(m1-m0);
          const double base=ib_mix<1 ? (sum/31)*(1-ib_mix)+mean_ib*ib_mix : mean_ib;
          const double p=le[i]-base, broad=le[i]-mean_le;
          if(ib_mix<1) sum+=trimmed[(int)mirror[i+16]]-trimmed[(int)mirror[i-15]];
          prom[i]=p; scores[i]=(s7/100)*p+(1-s7/100)*broad;
        }
      } else {
        double sum=0; for(int j=-15;j<=15;j++) sum+=trimmed[(int)mirror[j]];
        for(int i=0;i<240;i++){
          const double base=sum/31, p=le[i]-base, broad=le[i]-mean_le;
          sum+=trimmed[(int)mirror[i+16]]-trimmed[(int)mirror[i-15]];
          prom[i]=p; scores[i]=(s7/100)*p+(1-s7/100)*broad;
        }
      }
      if(mode==0) harmonic_protect();
      if(sigma_det>0){
        box_blur(scores,det_score,det_r0,det_r1,det_blend);
        for(int i=0;i<240;i++){
          if(sh_on && shf[i]>0) scores[i]=det_score[i]+emin(1,3*shf[i])*(scores[i]-det_score[i]);
          else scores[i]=det_score[i];
        }
      }
      const bool eff_on=sh_on || global_g>0;
      if(eff_on){
        int vc=0;
        for(int i=0;i<240;i++){
          vh_pre[i]=vc==0 ? scores[i] : emax(vh_pre[i-1],scores[i]);
          if(++vc==17) vc=0;
        }
        vh_suf[239]=scores[239]; vc=1;
        for(int i=238;i>=0;i--){
          if(vc==0){ vh_suf[i]=scores[i]; vc=16; }
          else { vh_suf[i]=emax(vh_suf[i+1],scores[i]); vc--; }
        }
        for(int i=0;i<240;i++){
          const double v=emax(-1,emin(1,(sh_on ? shf[i] : 0)+global_g));
          sh_eff[i]=v; fac[i]=1;
          if(v>0){
            const double pk=i<8 ? vh_pre[i+8] : emax(vh_suf[i-8],vh_pre[std::min(239,i+8)]);
            fac[i]=std::exp(-std::log(2.0)*v*(pk-scores[i])/3);
          }
        }
      }
      if(det_n>0) apply_detect();
      bool has_negative=depth_negative, has_tail=false;
      for(int i=0;i<240;i++){
        if(point_offset[i]<0) has_negative=true;
        if(std::fabs(point_state[i])<0.00000000000001) point_state[i]=0; else has_tail=true;
      }
      const bool split=mode==0 && (has_negative||has_tail);
      if(split && has_negative) smooth_point_scores();
      double extra=0,neutral=0,target=0;
      double last_cal = *cal_p;
      for(int i=0;i<240;i++){
        const double score=scores[i];
        last_cal=cal_audio[i];
        floor_gate=emax(0,emin(1,(le[i]-last_cal+78)/6));
        const double offset=point_offset[i];
        const double band_s14=zcap[i]<s14 ? zcap[i] : s14;
        if(depth_curve>=2){
          const double zm=zatt[i]*zbst[i], zk=zmsk[i];
          const double cap=band_s14*limit[i]*w;
          if(depth_count[i]>0){
            int p=32*i;
            const double poff_i=poff[i];
            const double base_gr=target_of(score,poff_i,i,band_s14);
            target=base_gr*zm; extra=0;
            if(split && has_negative) neutral=target_of(z[i],0,i,band_s14);
            for(int c=0,m=(int)depth_count[i];c<m;c++,p++){
              const double layer=depth_offsets[p], ratio=depth_amounts[p];
              if(split){
                if(layer<0){
                  extra+=ratio*(target_of(z[i],layer,i,band_s14)-neutral);
                  if(poff_i>0) target+=ratio*zk*(target_of(score,0,i,band_s14)-base_gr);
                } else target+=ratio*zk*(target_of(score,layer,i,band_s14)-base_gr);
              } else target+=ratio*zk*(target_of(score,layer,i,band_s14)-base_gr);
            }
            if(zk<1) extra*=zk;
            target=emax(-cap,emin(0,target));
            extra=emax(-cap,emin(0,extra));
          } else {
            if(split){
              target=target_of(score,emax(offset,0),i,band_s14);
              if(zm<1 || zm>1) target=emax(-cap,target*zm);
              extra=offset<0 ? target_of(z[i],offset,i,band_s14)-target_of(z[i],0,i,band_s14) : 0;
              if(zk<1) extra*=zk;
            } else {
              const double excess=(score-s2-offset)*floor_gate;
              const double soft=excess<=0 ? 0 : excess>=knee ? excess-.5*knee : excess*excess/(2*knee);
              const double raw_cut=3*(s1/100)*ear[i]*soft;
              const double cap0=emax(0,1.35*score-emin(0,offset)-emin(0,s2));
              target=-emin(band_s14,emin(cap0,raw_cut))*limit[i]*w;
              if(zm<1 || zm>1) target=emax(-cap,target*zm);
              extra=0;
            }
          }
        } else {
          if(split){
            target=target_of(score,emax(offset,0),i,band_s14);
            extra=offset<0 ? target_of(z[i],offset,i,band_s14)-target_of(z[i],0,i,band_s14) : 0;
          } else {
            const double excess=(score-s2-offset)*floor_gate;
            const double soft=excess<=0 ? 0 : excess>=knee ? excess-.5*knee : excess*excess/(2*knee);
            const double raw_cut=3*(s1/100)*ear[i]*soft;
            const double cap=emax(0,1.35*score-emin(0,offset)-emin(0,s2));
            target=-emin(band_s14,emin(cap,raw_cut))*limit[i]*w;
          }
          if(depth_count[i]>0){
            int p=32*i;
            const double base_gr=target_of(score,0,i,band_s14);
            target=base_gr; extra=0;
            if(split && has_negative) neutral=target_of(z[i],0,i,band_s14);
            for(int c=0,m=(int)depth_count[i];c<m;c++,p++){
              const double layer=depth_offsets[p], ratio=depth_amounts[p];
              if(split && layer<0) extra+=ratio*(target_of(z[i],layer,i,band_s14)-neutral);
              else target+=ratio*(target_of(score,layer,i,band_s14)-base_gr);
            }
            const double cap=band_s14*limit[i]*w;
            target=emax(-cap,emin(0,target));
            extra=emax(-cap,extra);
          }
          if(zatt[i]<1) target*=zatt[i];
          if(zmsk[i]<1) extra*=zmsk[i];
        }
        if(meter_monitor){
          double ex=score-s2-(split?emax(0,offset):offset);
          if(split && offset<0) ex=emax(ex,z[i]-s2-offset);
          ex=w>0 && limit[i]>0 && floor_gate>0 && zmsk[i]>0.0001 ? ex*floor_gate : -240;
          margin[i]=channel ? emax(margin[i],ex) : ex;
          *meter_ex_p=ex;
        }
        if(eff_on){ target*=fac[i]; extra*=fac[i]; }
        double coef=target<smooth[i] ? attack[i] : release[i];
        if(target<smooth[i]) coef*=1-.85*(s12/100)*(*hold);
        smooth[i]+=coef*(target-smooth[i]);
        if(split){
          double pc=(speed_curve>=3 && extra>=point_state[i]) ? release[i] : attack[i];
          if(extra<point_state[i]) pc*=1-.85*(s12/100)*(*hold);
          point_state[i]+=pc*(extra-point_state[i]);
          const double penalty=band_s14*limit[i]*w;
          combined[i]=emax(-penalty,emin(0,smooth[i]+point_state[i]));
        }
      }
      *cal_p=last_cal;
      *floor_gate_p=floor_gate;
      smooth_frequency(split?combined:smooth,dst);
      if(sh_on){
        const double* src=split?combined:smooth; std::memcpy(shtmp,dst,240*8);
        for(int i=0;i<240;i++){
          const double v=sh_eff[i];
          if(v>0) dst[i]=shtmp[i]+emin(1,3*v)*(src[i]-shtmp[i]);
          if(v<0){ double pk=shtmp[i];
            for(int j=std::max(0,i-14);j<=std::min(239,i+14);j++){ const double q=(i-j)/(6*-v); pk=emin(pk,shtmp[j]*std::exp(-std::log(2.0)*(q*q))); }
            dst[i]=pk; }
        }
      }
      if(e_mix>0) for(int i=0;i<240;i++) dst[i]*=1-e_mix*(1-limit[i]);
      for(int i=0;i<240;i++){
        if(zmsk[i]<1) dst[i]*=zmsk[i];
        if(zcap[i]<s14) dst[i]=emax(-zcap[i]*limit[i]*w,dst[i]);
      }
    } else {
      if(!channel) for(int i=0;i<240;i++) margin[i]=-240;
      std::memset(dst,0,240*8); std::memset(smooth,0,240*8); std::memset(point_state,0,240*8);
      init=0;
    }
    (channel==0?*init_l:*init_r)=init;
  }
};
void destroy_det(Det* p) { delete p; }

EEL_F NSEEL_CGEN_CALL sfs_detector(void* opaque,INT_PTR np,EEL_F** a){
  EEL_F** blocks=(EEL_F**)opaque; auto& st = ns(); if(!st.det) st.det = new Det(); Det& d=*st.det; int k=0;
  if(np!=66) return 0;
  auto arr=[&](int n,bool load=true){ return View(blocks,*a[k++],n,load); };
  View input=arr(240),ema=arr(240),previous=arr(240),smooth=arr(240),dst=arr(240,false),pstate=arr(240);
  d.input=input.p;d.ema=ema.p;d.previous=previous.p;d.smooth=smooth.p;d.dst=dst.p;d.point_state=pstate.p;
  d.w=*a[k++]; d.channel=(int)(*a[k++]+.5); d.activity_ok=*a[k++]!=0;
  d.s1=*a[k++];d.s2=*a[k++];d.s7=*a[k++];d.s8=*a[k++];d.s12=*a[k++];d.s13=*a[k++];d.s14=*a[k++];
  d.mode=(int)std::floor(*a[k++]+.5);
  d.samples_seen=*a[k++];d.long_fft=*a[k++];d.hop=*a[k++];d.srate=*a[k++];d.power_db=*a[k++];d.fast=*a[k++];d.slow=*a[k++];
  d.depth_negative=*a[k++]!=0; d.meter_monitor=*a[k++]!=0;
  d.init_l=a[k++];d.init_r=a[k++];d.hold=a[k++];d.r0p=a[k++];d.r1p=a[k++];d.blendp=a[k++];d.last_sharp=a[k++];d.floor_gate_p=a[k++];d.cal_p=a[k++];d.meter_ex_p=a[k++];
  View alpha=arr(240); View mirror(blocks,*a[k++]-16,272); View hoff=arr(6),grid=arr(240),hw=arr(240),ht=arr(240),po=arr(240),cal=arr(240),ear=arr(240),lim=arr(240),
    dc=arr(240),doff=arr(240*32),damt=arr(240*32),margin=arr(240),att=arr(240),rel=arr(240);
  d.alpha=alpha.p;d.mirror=mirror.p+16;d.hoff=hoff.p;d.grid=grid.p;d.hwidth=hw.p;d.htaper=ht.p;d.point_offset=po.p;d.cal_audio=cal.p;d.ear=ear.p;d.limit=lim.p;
  d.depth_count=dc.p;d.depth_offsets=doff.p;d.depth_amounts=damt.p;d.margin=margin.p;d.attack=att.p;d.release=rel.p;
  d.det_n=(int)(*a[k++]+.5); View dw=arr(240*d.det_n),cw=arr(240*d.det_n); d.det_w=dw.p; d.cut_w=cw.p;
  View shf=arr(240); d.shf=shf.p; d.sh_on=*a[k++]!=0;
  d.sharp_curve=*a[k++]; d.last_sharp_curve=a[k++]; d.speed_curve=*a[k++];
  View zatt=arr(240),zbst=arr(240),zmsk=arr(240),poff=arr(240),zcap=arr(240);
  d.zatt=zatt.p; d.zbst=zbst.p; d.zmsk=zmsk.p; d.poff=poff.p; d.zcap=zcap.p;
  d.depth_curve=*a[k++];
  d.run();
  ema.store();previous.store();smooth.store();dst.store();pstate.store();margin.store();
  return 0;
}
}


// ---------------------------------------------------------------------------
// N6: dsp_spectrum_to_bands with window_channel (natural order).
namespace {
SFS_CLONES
void window_fft(View& a,View& b,int ch,bool ms,int position,View& w,int n,double* out){
  auto& st = ns(); auto& fft = st.fft;
  double* x=aligned_scratch(st.scratch_d,n);
  int pos=(position-n+16384)&16383;
  if(ms){ for(int i=0;i<n;i++){ const double v=ch==0?.5*(a[pos]+b[pos]):.5*(a[pos]-b[pos]); x[i]=v*w[i]; pos=(pos+1)&16383; } }
  else { View& src=ch==0?a:b; const int first=std::min(n,16384-pos);
    for(int i=0;i<first;i++) x[i]=src.p[pos+i]*w[i];
    for(int i=first;i<n;i++) x[i]=src.p[i-first]*w[i]; }
  if(empty_span(x,n)){std::memset(out,0,n*sizeof(double));return;}
  pffftd_transform_ordered(fft.get(bits_of(n)),x,out,fft.work,PFFFT_FORWARD);
  for(int i=0;i<n;i++) out[i]*=2;
}
// sfs_bands(a,b,ch,ms,dst,low_cache,refresh,position,long,short,window_low,window_high,grid,
//           low_start,low_count,low_norm,low_bins,low_weights,high_start,high_count,high_norm,high_bins,high_weights)
EEL_F NSEEL_CGEN_CALL sfs_bands(void* opaque,INT_PTR np,EEL_F** a){
  EEL_F** blocks=(EEL_F**)opaque;
  if(np!=23) return 0;
  View ra(blocks,*a[0],16384), rb(blocks,*a[1],16384);
  const int ch=(int)(*a[2]+.5); const bool ms=*a[3]!=0, refresh=*a[6]!=0;
  const int position=(int)(*a[7]+.5), nl=(int)(*a[8]+.5), ns_len=(int)(*a[9]+.5);
  View dst(blocks,*a[4],240,false), low(blocks,*a[5],240), wl(blocks,*a[10],nl), wh(blocks,*a[11],ns_len), grid(blocks,*a[12],240);
  View ls(blocks,*a[13],240),lc(blocks,*a[14],240),ln(blocks,*a[15],240),lb(blocks,*a[16],512),lw(blocks,*a[17],512);
  View hs(blocks,*a[18],240),hc(blocks,*a[19],240),hn(blocks,*a[20],240),hb(blocks,*a[21],2048),hw(blocks,*a[22],2048);
  double* y=ns().fft.out;
  if(refresh){
    window_fft(ra,rb,ch,ms,position,wl,nl,y);
    for(int j=0;j<240;j++) low[j]=grid[j]<700 ? band_power(y,j,ls,lc,ln,lb,lw) : 0;
    low.store();
  }
  window_fft(ra,rb,ch,ms,position,wh,ns_len,y);
  for(int j=0;j<240;j++){
    const double blend=emax(0,emin(1,(grid[j]-350)/350));
    const double lo=low[j], hi=grid[j]>350 ? band_power(y,j,hs,hc,hn,hb,hw) : 0;
    dst[j]=lo*(1-blend)+hi*blend;
  }
  dst.store();
  return 0;
}
}


// ---------------------------------------------------------------------------
// N9: native block engine. Replaces the per-sample @sample run in the embedded build: the same logic
// as the JSFX @sample, reading and writing the same EEL variables, calling the EEL hop/listen code.
namespace {
inline bool t_(double x){ return std::fabs(x)>=0.00001; }          // EEL truthiness
inline bool eq_(double a,double b){ return std::fabs(a-b)<0.00001; } // EEL ==
inline int64_t i_(double x){ return (int64_t)x; }
// EEL variable store (nseel_asm_assign): zero, denormals, exponent 1 and inf/NaN become +0.
inline double store_(double x){ uint64_t u; std::memcpy(&u,&x,8); const uint32_t e=((uint32_t)(u>>32)+0x00100000u)&0x7ff00000u; return e<=0x00200000u?0.0:x; }
// The control rate and all gain decisions remain in ds_update().
// b[0..63] follows the JSFX layout. DSP runs only on the audio thread.
namespace shelf {
inline double clean(double v){ return std::abs(v)<1e-24 ? 0. : store_(v); }
inline double band(double* p, double x, double g, bool high){
  constexpr double k=1.4142135623730951;
  double bp=(p[0]+g*(x-p[1]))/(1+g*(g+k));
  double lp=p[1]+g*bp;
  p[0]=clean(2*bp-p[0]); p[1]=clean(2*lp-p[1]);
  return high ? x-lp-k*bp : lp;
}
inline double key(double* b,double* p,double x){
  const bool high=b[2]!=0;
  double v=band(p,x,b[20],high);
  return b[9]>.005 ? band(p+2,v,b[21],!high) : v;
}
inline void meter(double* b,double l,double r){
  if(!b[1])return;
  l=key(b,b+40,l); r=key(b,b+44,r);
  const double v=.5*(b[3]==1 ? l+r : l-r);
  const double power=b[3]!=0 ? v*v : .5*(l*l+r*r);
  b[15]+=b[14]*(power-b[15]); b[16]+=b[14]*(b[15]-b[16]);
  if(b[15]<1e-25)b[15]=0;
  if(b[16]<1e-25)b[16]=0;
}
inline double residual(double* p,double x,double g,double k,double a,bool high,double inv){
  const double bp=(p[0]+g*(x-p[1]))*inv;
  const double lp=p[1]+g*bp;
  p[0]=clean(2*bp-p[0]); p[1]=clean(2*lp-p[1]);
  return (a*a-1)*(high ? x-lp-k*bp : lp)+k*(a-1)*bp;
}
inline void render(double* b,double& l,double& r){
  if(!b[38])return;
  b[24]+=b[27]; b[25]+=b[28]; b[26]+=b[29];
  b[31]+=b[34]; b[32]+=b[35];
  const double g=b[25], k=b[26], a=b[24], inv=1/(1+g*(g+k));
  const double m=b[31]*residual(b+56,.5*(l+r),g,k,a,b[2]!=0,inv);
  const double s=b[32]*residual(b+58,.5*(l-r),g,k,a,b[2]!=0,inv);
  l+=m+s; r+=m-s;
  if (b[69]>0) {
    b[68]+=b[70]; b[69]+=b[71];
    const auto smooth=[&](double* p,double x) {
      for (int i=0;i<4;++i) { p[i]+=b[63]*(x-p[i]); x=p[i]; }
      return x;
    };
    const double eg=smooth(b+84,b[69]), ea=smooth(b+80,b[68]);
    const auto section=[&](double* p,double damping) {
      const double scale=1/(1+eg*(eg+damping));
      const double mid=b[31]*residual(p,.5*(l+r),eg,damping,ea,b[2]!=0,scale);
      const double side=b[32]*residual(p+2,.5*(l-r),eg,damping,ea,b[2]!=0,scale);
      l+=mid+side; r+=mid-side;
    };
    section(b+72,1.8477590650225735);
    section(b+76,.7653668647301796);
  }
}
// One group of eight peak filters of the new shelves, on Mid (x[0]) and Side
// (x[1]). The layout follows sp_bank in the JSFX. The output is written as
// x*gain+offset, so the next filter waits for one multiply and one add only.
constexpr int slotSize=320, peakCount=8;
inline void peaks(double* b,double* x){
  double* p=b+176;
  for(int j=0;j<peakCount;++j,p+=18) if(p[13]>0){
    p[5]+=p[6]; p[9]+=p[10];
    const double a=p[5], g=p[7], d=p[9], inv=1/(1+g*(g+d)), c=d*(a*a-1)*inv;
    for(int k=0;k<2;++k){
      double* z=p+14+2*k;
      const double in=x[k], q=b[31+k]*c, u=z[0]-g*z[1];
      x[k]=in*(1+q*g)+q*u;
      const double h=(u+g*in)*inv, v=z[1]+g*h;
      z[0]=clean(2*h-z[0]); z[1]=clean(2*v-z[1]);
    }
  }
}
}


struct Engine {
  NSEEL_VMCTX vm; EEL_F** blocks;
  NSEEL_CODEHANDLE lift_update=nullptr,sat_block=nullptr,lift_release=nullptr,shelf=nullptr,shelves=nullptr,hop=nullptr,listen_block=nullptr,live_listen=nullptr,res_step=nullptr;
#define SFS_VARS(X) X(live) X(solo_target) X(solo_blend) X(solo_running) X(ear_dry) X(ear_band) X(ear_gain) \
  X(ear_pos) X(ear_h) X(det_l) X(det_r) X(dsp_position) X(mono_run) X(sc_mono_run) \
  X(look_n) X(tap_l) X(tap_r) X(tap_head) X(dsp_ring_l) X(dsp_ring_r) X(dsp_sc_l) \
  X(dsp_sc_r) X(dsp_delay) X(dsp_fast_power) X(dsp_slow_power) X(dsp_fast_coefficient) X(dsp_slow_coefficient) X(wet_flags) \
  X(dsp_out_position) X(dsp_wanted) X(dsp_wet_blend) X(dsp_blend_step) X(slider4) X(slider14) X(slider153) X(dsp_hop) \
  X(dsp_shelf_state_l) X(dsp_shelf_state_r) X(dsp_shelf_k) X(dsp_shelf_A) X(dsp_shelf_invA) X(dsp_mix_ramp_remaining) X(dsp_mix_smooth) \
  X(dsp_mix_ramp_step) X(dsp_mix_target) X(dsp_out_gain) X(ear_a) X(ear_b) X(ear_l) X(ear_r) \
  X(ear_rate) X(lab_bypass) X(bypass_mix) X(bypass_step) X(dsp_samples_seen) X(RING_SIZE) X(res_phase) \
  X(audio_ran) X(srate) X(ft_active) X(ft_target) X(ft_xf_pos) X(ft_native_mode) \
  X(dsp_cut_l) X(dsp_cut_r) X(dsp_point_filter) X(dsp_point_log_freq) X(dsp_point_q) X(point_channel) \
  X(ft_is_ms_hop) X(ds_running) X(ft_bins) X(ft_peaks) X(ft_room_l) X(ft_room_r) X(ds_low) X(ds_high) X(ds_clock) X(ds_shift) X(ds_key) X(sp_running) X(sp_n) X(sp_list) X(sp_bank) X(sp_clock) X(ms_merge) X(ms_cut0) \
  X(jump_left) X(jump_len) X(jump_fill) X(jump_l) X(jump_r) X(jump_dl) X(jump_dr) \
  X(jump_prev_l) X(jump_prev_r) X(jump_last_l) X(jump_last_r) \
  X(lift) X(lift_running) X(lift_clock) X(lift_now) X(lift_lp) X(lift_low_l) X(lift_low_r) X(lift_lo) X(lift_hi) \
  X(lift_energy) X(lift_trip) X(lift_free) X(lift_wait) X(lift_wlow_l) X(lift_wlow_r) X(lift_alow_l) X(lift_alow_r) \
  X(lift_before) X(lift_after) X(lift_long) X(lift_trim) X(lift_trim_step) X(lift_max) \
  X(sat_on) X(sat_live) X(sat_pos) X(sat_n) X(sat_c) X(sat_in) X(sat_out) X(sat_state) X(sat_sos) X(sat_same) \
  X(sat_b) X(sat_r) X(sat_q) X(sat_g) X(sat_gain) X(sat_m) X(sat_goal) X(sat_long) X(sat_short) X(sat_soft) X(sat_glide) \
  X(sat_top_gain) X(sat_wlow_l) X(sat_wlow_r) X(sat_alow_l) X(sat_alow_r) X(sat_before) X(sat_after) X(sat_trim) X(sat_step)
#define SFS_DECL(n) EEL_F* n=nullptr;
  SFS_VARS(SFS_DECL)
  EEL_F* ram(double addr){ int valid=0; return NSEEL_VM_getramptr(vm,(unsigned int)(int64_t)addr,&valid); }
  sfs_ft::FilterEngine ft;
  double ft_last_sr=0.0;
  double last_plf[32]={};
  double last_pf[32]={};
  bool last_pf_valid[32]={};
};

double stream_core(EEL_F** blocks,double ring_,double idx_,double pos_,double h_,double size_,double prev_,double cur_,double morph_,double dst_,double fade_);
double stream_ptr(const double* ring,int idx,int pos,int h,int size,const double* prev,const double* cur,bool morph,double* dst,const double* fade);
}

// Keep the process-time rate check for callers that skip explicit init.
static void bank_pffft_rfft(void*, const double* in, double* out, bool inverse){
  auto& fft = ns().fft;
  PFFFTD_Setup* plan = fft.get(bits_of(sfs_ft::kCepN));
  std::memcpy(fft.in, in, sfs_ft::kCepN * sizeof(double));
  pffftd_transform_ordered(plan, fft.in, fft.out, fft.work, inverse ? PFFFT_BACKWARD : PFFFT_FORWARD);
  std::memcpy(out, fft.out, sfs_ft::kCepN * sizeof(double));
}
extern "C" void sfs_block_prepare(void* p){
  Engine& e=*(Engine*)p;
  e.ft.bank.ext_rfft = &bank_pffft_rfft;
  e.ft.bank.ext_rfft_ctx = nullptr;
  if(e.srate && *e.srate>0 && *e.srate!=e.ft_last_sr){ e.ft.prepare(*e.srate); e.ft_last_sr=*e.srate; }
  // With the native engine bound, @slider can skip the JSFX-only filter bank.
  if(e.ft_native_mode) *e.ft_native_mode=1.0;
}
extern "C" void* sfs_block_create(NSEEL_VMCTX vm){
  EEL_F* flag=NSEEL_VM_regvar(vm,"sfs_native_block");
  if(!flag || !t_(*flag)) return nullptr;
  auto* e=new Engine; e->vm=vm;
  e->blocks=((compileContext*)vm)->ram_state->blocks;
#define SFS_BIND(n) e->n=NSEEL_VM_regvar(vm,#n);
  SFS_VARS(SFS_BIND)
  e->hop=NSEEL_code_compile_ex(vm,"dsp_process_hop();",0,NSEEL_CODE_COMPILE_FLAG_COMMONFUNCS);
  e->listen_block=NSEEL_code_compile_ex(vm,"listen_block();",0,NSEEL_CODE_COMPILE_FLAG_COMMONFUNCS);
  e->live_listen=NSEEL_code_compile_ex(vm,"live_listen();",0,NSEEL_CODE_COMPILE_FLAG_COMMONFUNCS);
  e->res_step=NSEEL_code_compile_ex(vm,"res_step();",0,NSEEL_CODE_COMPILE_FLAG_COMMONFUNCS);
  e->shelf=NSEEL_code_compile_ex(vm,"ds_update();",0,NSEEL_CODE_COMPILE_FLAG_COMMONFUNCS);
  e->shelves=NSEEL_code_compile_ex(vm,"sp_update();",0,NSEEL_CODE_COMPILE_FLAG_COMMONFUNCS);
  e->lift_update=NSEEL_code_compile_ex(vm,"lift_update();",0,NSEEL_CODE_COMPILE_FLAG_COMMONFUNCS);
  e->sat_block=NSEEL_code_compile_ex(vm,"sat_block();",0,NSEEL_CODE_COMPILE_FLAG_COMMONFUNCS);
  e->lift_release=NSEEL_code_compile_ex(vm,"lift_press(0);",0,NSEEL_CODE_COMPILE_FLAG_COMMONFUNCS);
  if(!e->lift_update || !e->sat_block || !e->lift_release || !e->shelf || !e->shelves || !e->hop || !e->listen_block || !e->live_listen || !e->res_step){
    if(e->lift_update) NSEEL_code_free(e->lift_update);
    if(e->sat_block) NSEEL_code_free(e->sat_block);
    if(e->lift_release) NSEEL_code_free(e->lift_release);
    if(e->shelf) NSEEL_code_free(e->shelf);
    if(e->shelves) NSEEL_code_free(e->shelves);
    if(e->hop) NSEEL_code_free(e->hop); if(e->listen_block) NSEEL_code_free(e->listen_block); if(e->live_listen) NSEEL_code_free(e->live_listen);
    if(e->res_step) NSEEL_code_free(e->res_step);
    delete e; return nullptr;
  }
  sfs_block_prepare(e);
  return e;
}
extern "C" void sfs_block_free(void* p){
  auto* e=(Engine*)p; if(!e) return;
  NSEEL_code_free(e->lift_update); NSEEL_code_free(e->sat_block); NSEEL_code_free(e->lift_release); NSEEL_code_free(e->shelf); NSEEL_code_free(e->shelves); NSEEL_code_free(e->hop); NSEEL_code_free(e->listen_block); NSEEL_code_free(e->live_listen); NSEEL_code_free(e->res_step); delete e;
}
// Lift: one sample of lift_tick(). The decisions stay in lift_update() and lift_hop(); the memory layout is the script's.
namespace lift {
inline double bell(const double* p,double* b,double x){
  const double a=x-b[1], v=p[20]*b[0]+p[21]*a, w=b[1]+p[21]*b[0]+p[22]*a;
  b[0]=shelf::clean(2*v-b[0]); b[1]=shelf::clean(2*w-b[1]);
  return p[23]*v;
}
inline void render(Engine& e,double* p,double x,double y,double& l,double& r){
  const double lp=*e.lift_lp, fast=*e.lift_energy, slow=*e.lift_long, h=.5*(x*x+y*y);
  double &lowL=*e.lift_low_l, &lowR=*e.lift_low_r;
  *e.lift_now=emax(*e.lift_now,h);
  lowL+=lp*(x-lowL); lowR+=lp*(y-lowR);
  *e.lift_lo+=fast*(.5*(lowL*lowL+lowR*lowR)-*e.lift_lo);
  *e.lift_hi+=fast*(h-*e.lift_hi);
  if(*e.lift_now>*e.lift_trip){
    const double q=*e.lift_trip/(*e.lift_now);
    *e.lift_free=emin(*e.lift_free,q*q);
    if(*e.lift_now>*e.lift_trip*2) *e.lift_wait=.125;
  }
  const double open=*e.lift_free;
  // Saturation reads what each point adds, see sat_tick().
  double* t=t_(*e.sat_live) ? e.ram(*e.sat_in)+(int)*e.sat_pos : nullptr;
  double a=0,b=0;
  for(int i=0;i<6;++i,p+=44) if(t_(p[11])){
    p[20]+=p[28]; p[21]+=p[29]; p[22]+=p[30]; p[23]+=p[31];
    double u=bell(p,p,x), v=bell(p,p+2,y);
    p[8]=emax(p[8],.5*(u*u+v*v));
    p[27]+=p[26]; p[33]+=p[32]; const double g=p[27]*open+p[33];
    u=bell(p,p+4,l); v=bell(p,p+6,r);
    u*=g; v*=g; a+=u; b+=v; if(t){ t[8192*i]=u; t[8192*i+4096]=v; }
  } else if(t) t[8192*i]=t[8192*i+4096]=0;
  const auto loud=[&](double z,double& low){ low+=lp*(z-low); return 1.6*z-.6*low; };
  double u=loud(l,*e.lift_wlow_l), v=loud(r,*e.lift_wlow_r);
  *e.lift_before+=slow*(u*u+v*v-*e.lift_before);
  l+=a; r+=b;
  u=loud(l,*e.lift_alow_l); v=loud(r,*e.lift_alow_r);
  *e.lift_after+=slow*(u*u+v*v-*e.lift_after);
  *e.lift_trim+=*e.lift_trim_step;
  const double g=1+(*e.lift_trim-1)*emin(1,*e.lift_max*10);
  l*=g; r*=g;
}
inline double pole(const double* q,double* s,double x){
  const double y=q[0]*x+s[0]; s[0]=shelf::clean(s[1]-q[1]*y); s[1]=shelf::clean(-q[0]*x-q[2]*y); return y;
}
// One sample of sat_tick(). Its block of tones is ready before the first of its samples.
inline void saturate(Engine& e,double& l,double& r){
  double x=0,y=0;
  if(t_(*e.sat_live)){
    const int at=(int)*e.sat_pos, k=at&((int)*e.sat_c-1);
    double* t=e.ram(*e.sat_in)+49152+at; const double *o=e.ram(*e.sat_out)+k,*q=e.ram(*e.sat_sos); double* s=e.ram(*e.sat_state);
    t[0]=l; t[4096]=r;
    if(l!=r) *e.sat_same=0; else *e.sat_same+=1;
    const auto band=[q](double* z,double v){ return pole(q+6,z+4,pole(q+3,z+2,pole(q,z,v))); };
    x=band(s,o[0]); y=band(s+6,o[128]);
    const double u=band(s+12,l), v=band(s+18,r);
    double &B=*e.sat_b,&R=*e.sat_r,&Q=*e.sat_q,&m=*e.sat_m;
    B=shelf::clean(B+*e.sat_long*(.5*(u*u+v*v)-B));
    double g=.5*(x*x+y*y); R=shelf::clean(R+*e.sat_long*(g-R)); Q=shelf::clean(Q+*e.sat_short*(g-Q));
    g=emin(std::sqrt(B/(R+.000000000003)),2*std::sqrt(B/(Q+.000000000003)));
    *e.sat_g+=*e.sat_soft*(emin(g,300)-*e.sat_g); *e.sat_gain=emin(*e.sat_g,1.2*g);
    m+=*e.sat_glide*(*e.sat_goal-m); if(std::fabs(m-*e.sat_goal)<.00000001) m=*e.sat_goal;
    g=m**e.sat_top_gain**e.sat_gain; x*=g; y*=g;
    *e.sat_pos=(at+1)&((int)*e.sat_n-1);
    if(*e.sat_goal<=0 && m<=0) *e.sat_live=0;
  }
  const double lp=*e.lift_lp, slow=*e.lift_long;
  const auto loud=[&](double z,double& low){ low+=lp*(z-low); return 1.6*z-.6*low; };
  double u=loud(l,*e.sat_wlow_l), v=loud(r,*e.sat_wlow_r);
  *e.sat_before+=slow*(u*u+v*v-*e.sat_before);
  l+=x; r+=y;
  u=loud(l,*e.sat_alow_l); v=loud(r,*e.sat_alow_r);
  *e.sat_after+=slow*(u*u+v*v-*e.sat_after);
  *e.sat_trim+=*e.sat_step;
  const double g=1+(*e.sat_trim-1)*emin(1,*e.lift_max*10);
  l*=g; r*=g;
}
}
// ins: code input count num_code_ins (missing ones are zero); writes spl0/spl1 to outs[0..1], other outs keep spl2/spl3.
extern "C" void sfs_block_process(void* p,const double* const* ins,double* const* outs,int num_ins,int num_outs,int frames){
  ScopedDenormGuard denorm_guard;
  Engine& e=*(Engine*)p;
  const int MASK=16383;
  EEL_F *det_l=e.ram(*e.det_l),*det_r=e.ram(*e.det_r),*tap_l=e.ram(*e.tap_l),*tap_r=e.ram(*e.tap_r);
  EEL_F *ring_l=e.ram(*e.dsp_ring_l),*ring_r=e.ram(*e.dsp_ring_r),*sc_l=e.ram(*e.dsp_sc_l),*sc_r=e.ram(*e.dsp_sc_r);
  EEL_F *wet_flags=e.ram(*e.wet_flags);
  if(e.srate && *e.srate>0 && *e.srate!=e.ft_last_sr){ e.ft.prepare(*e.srate); e.ft_last_sr=*e.srate; }
  if(e.ft_native_mode) *e.ft_native_mode=1.0;
  // @init also runs on a transport restart at the same sample rate.
  // Match prepare_filters' full history reset. A res_keep hop leaves
  // audio_ran set and must keep the running projections.
  if(frames>0 && !t_(*e.audio_ran)) e.ft.reset_all();
  if(e.ft.focus.causal!=t_(*e.live)) {
    e.ft.focus.causal=t_(*e.live);
    e.ft.focus.reset();
  }
  // Read the selection latched by @block. A later editor write belongs to the next block.
  // PDC is owned by the same code as the delay lines. Never derive it again from a raw parameter.
  {
    const int req=(int)*e.ft_target;
    const bool imm=!t_(*e.audio_ran) || !t_(*e.ft_xf_pos);
    if(req!=e.ft.target_ft || (imm && (req!=e.ft.active_ft || e.ft.xfade_pos))){
      e.ft.set_mode(req,imm);
      *e.ft_active=(double)e.ft.active_ft;
      *e.ft_xf_pos=(double)e.ft.xfade_pos;
    }
  }
  constexpr int tileSize = sfs_ft::FocusState::tileCapacity;
  static_assert(tileSize<=2*sfs_ft::kBankPoles,"zero span capacity");
  double xl[tileSize], xr[tileSize], yl[tileSize], yr[tileSize];
  const bool dsOn=t_(*e.ds_running);
  EEL_F* dl=dsOn ? e.ram(*e.ds_low) : nullptr;
  EEL_F* dh=dsOn ? e.ram(*e.ds_high) : nullptr;
  const bool spOn=t_(*e.sp_running);
  const double* spList=spOn ? e.ram(*e.sp_list) : nullptr;
  const auto slot=[&](int j){ return e.ram(*e.sp_bank+spList[j]*shelf::slotSize); };
  const bool liftOn=t_(*e.lift_running);
  double* lifted=liftOn ? e.ram(*e.lift) : nullptr;
  const double* keyL=t_(*e.ds_key) ? sc_l : det_l;
  const double* keyR=t_(*e.ds_key) ? sc_r : det_r;
  int available = 0, index = 0;
  for(int i=0;i<frames;i++){
    // The sample at each hop boundary still uses the general path. This loop
    // consumes one prepared tile without crossing a hop.
    if(!dsOn && !spOn && !liftOn && available>0 && (num_ins==2 || num_ins==4) && num_outs==2 && !t_(*e.res_phase)
       && *e.slider4<=0 && *e.dsp_mix_ramp_remaining<=0 && !t_(*e.solo_target) && *e.solo_blend<=0
       && !t_(*e.lab_bypass) && *e.bypass_mix<=0 && *e.look_n==0){
      int op=(int)*e.dsp_out_position;
      const int span=std::min((int)*e.dsp_hop-1-op,available);
      if(span>=8){
        const bool live=t_(*e.live), delta=*e.slider153>=.5;
        int pos=(int)*e.dsp_position, th=(int)*e.tap_head;
        double fast=*e.dsp_fast_power, slow=*e.dsp_slow_power, mono=*e.mono_run, scMono=*e.sc_mono_run;
        const double kf=*e.dsp_fast_coefficient,ks=*e.dsp_slow_coefficient;
        double blend=*e.dsp_wet_blend;
        const double step=*e.dsp_blend_step,wanted=*e.dsp_wanted,mix=*e.dsp_mix_smooth,level=*e.dsp_out_gain;
        for(int j=0;j<span;++j){
          const double a=ins[0][i+j], b=ins[1][i+j];
          const double c=num_ins==4?ins[2][i+j]:0., d=num_ins==4?ins[3][i+j]:0.;
          det_l[pos]=ring_l[pos]=tap_l[th]=a; det_r[pos]=ring_r[pos]=tap_r[th]=b;
          sc_l[pos]=c; sc_r[pos]=d;
          mono=a==b?mono+1:0; scMono=c==d?scMono+1:0;
          const double power=.5*(a*a+b*b);
          fast+=kf*(power-fast); slow+=ks*(power-slow);
          double enabled=wanted;
          if(!live){enabled=wet_flags[op]; wet_flags[op]=wanted;}
          if(t_(enabled)){if(blend<1) blend=emin(1,blend+step);}
          else if(blend>0) blend=emax(0,blend-step);
          const double dl=xl[index+j];
          const double dr=xr[index+j];
          const double wl=yl[index+j], wr=yr[index+j];
          outs[0][i+j]=store_(delta?blend*(dl-wl):(dl+mix*blend*(wl-dl))*level);
          outs[1][i+j]=store_(delta?blend*(dr-wr):(dr+mix*blend*(wr-dr))*level);
          th=(th+1)&MASK; pos=(pos+1)&MASK; ++op;
        }
        *e.dsp_fast_power=fast; *e.dsp_slow_power=slow; *e.mono_run=mono; *e.sc_mono_run=scMono;
        *e.solo_running=0; *e.dsp_wet_blend=blend; *e.dsp_position=pos; *e.tap_head=th;
        *e.dsp_out_position=op; *e.audio_ran=1; *e.dsp_samples_seen+=span;
        index+=span; available-=span;
        i+=span-1;
        continue;
      }
    }
    double spl[4]={0,0,0,0};
    if(num_ins==2 || num_ins==4){
      spl[0]=ins[0][i]; spl[1]=ins[1][i];
      if(num_ins==4){ spl[2]=ins[2][i]; spl[3]=ins[3][i]; }
    } else for(int c=0;c<num_ins && c<4;c++) spl[c]=ins[c][i];
    const bool live=t_(*e.live);
    if(!live && (t_(*e.solo_target) || *e.solo_blend>0)){
      if(!t_(*e.solo_running)){ *e.ear_dry=*e.ear_band=0; *e.ear_gain=1; }
      if(!t_(*e.solo_running) || *e.ear_pos>=*e.ear_h) NSEEL_code_execute(e.listen_block);
    } else if(!live || (!t_(*e.solo_target) && *e.solo_blend<=0)) *e.solo_running=0;
    const int64_t pos=i_(*e.dsp_position);
    det_l[pos]=spl[0]; det_r[pos]=spl[1];
    if(spl[0]==spl[1]) *e.mono_run+=1; else *e.mono_run=0;
    if(spl[2]==spl[3]) *e.sc_mono_run+=1; else *e.sc_mono_run=0;
    const int64_t read_idx=i_(*e.dsp_position-*e.look_n)&MASK;
    const double in_l=det_l[read_idx], in_r=det_r[read_idx];
    { const int64_t th=i_(*e.tap_head); tap_l[th]=in_l; tap_r[th]=in_r; *e.tap_head=(double)((th+1)&16383); }
    ring_l[pos]=in_l; ring_r[pos]=in_r; sc_l[pos]=spl[2]; sc_r[pos]=spl[3];
    const int64_t dry_index=i_(*e.dsp_position-*e.dsp_delay+*e.RING_SIZE)&MASK;
    const double dry_l=ring_l[dry_index], dry_r=ring_r[dry_index];
    const double mono_power=.5*(spl[0]*spl[0]+spl[1]*spl[1]);
    *e.dsp_fast_power+=*e.dsp_fast_coefficient*(mono_power-*e.dsp_fast_power);
    *e.dsp_slow_power+=*e.dsp_slow_coefficient*(mono_power-*e.dsp_slow_power);
    const int64_t opos=i_(*e.dsp_out_position);
    double wet_enabled;
    if(!live){ wet_enabled=wet_flags[opos]; wet_flags[opos]=*e.dsp_wanted; } else wet_enabled=*e.dsp_wanted;
    if(t_(*e.res_phase)) wet_enabled=0;
    if(t_(wet_enabled)){ if(*e.dsp_wet_blend<1) *e.dsp_wet_blend=emin(1,*e.dsp_wet_blend+*e.dsp_blend_step); }
    else if(*e.dsp_wet_blend>0) *e.dsp_wet_blend=emax(0,*e.dsp_wet_blend-*e.dsp_blend_step);
    double wet_l,wet_r;
    double eff_dry_l=dry_l, eff_dry_r=dry_r;
    {
      // Never cross a coefficient update, resolution switch or type fade.
      if(!available && !e.ft.xfade_pos && !t_(*e.res_phase) && num_ins>=2 &&
         (e.ft.active_ft==6 || e.ft.active_ft==7 || (e.ft.active_ft==4 && !e.ft.bank.use_ms)) && e.ft.active_ft==e.ft.target_ft) {
        const int n=std::min(tileSize,std::min(frames-i,(int)*e.dsp_hop-(int)opos));
        const int look=(int)*e.look_n;
        if(n>=8 && look>=0 && look<=MASK && *e.look_n==look && e.ft.focus.delay*2+n<4096) {
          for(int k=0;k<n;++k){
            const int d=k-look;
            xl[k]=d<0 ? det_l[(pos+d)&MASK] : ins[0][i+d];
            xr[k]=d<0 ? det_r[(pos+d)&MASK] : ins[1][i+d];
          }
          if(e.ft.active_ft==6) e.ft.focus.tile(xl,xr,yl,yr,n);
          else if(e.ft.active_ft==4) e.ft.bank.tile(xl,xr,yl,yr,n);
          else e.ft.follow.tile(xl,xr,yl,yr,n);
          available=n;
          index=0;
        }
      }
      if(available){
        eff_dry_l=xl[index]; eff_dry_r=xr[index];
        wet_l=yl[index]; wet_r=yr[index];
        --available; ++index;
      } else e.ft.process_sample(in_l,in_r,eff_dry_l,eff_dry_r,wet_l,wet_r);
      if(e.ft_active) *e.ft_active=(double)e.ft.active_ft;
      if(e.ft_xf_pos) *e.ft_xf_pos=(double)e.ft.xfade_pos;
    }
    if(*e.slider4>0 && *e.dsp_wet_blend>0){
      const double vl=(wet_l-*e.dsp_shelf_state_l)*(*e.dsp_shelf_k), lpl=vl+*e.dsp_shelf_state_l; *e.dsp_shelf_state_l=lpl+vl;
      const double vr=(wet_r-*e.dsp_shelf_state_r)*(*e.dsp_shelf_k), lpr=vr+*e.dsp_shelf_state_r; *e.dsp_shelf_state_r=lpr+vr;
      wet_l=*e.dsp_shelf_invA*lpl+*e.dsp_shelf_A*(wet_l-lpl);
      wet_r=*e.dsp_shelf_invA*lpr+*e.dsp_shelf_A*(wet_r-lpr);
    }
    if(dsOn){
      const int j=(pos-int(*e.ds_shift))&MASK;
      shelf::meter(dl,keyL[j],keyR[j]); shelf::meter(dh,keyL[j],keyR[j]);
      if(*e.ds_clock<=0) NSEEL_code_execute(e.shelf);
      *e.ds_clock-=1;
      shelf::render(dl,wet_l,wet_r); shelf::render(dh,wet_l,wet_r);
    }
    if(spOn){
      const int n=int(*e.sp_n);
      if(*e.sp_clock<=0) NSEEL_code_execute(e.shelves);
      *e.sp_clock-=1;
      if(n>0){
        double x[2]={.5*(wet_l+wet_r),.5*(wet_l-wet_r)};
        for(int k=0;k<n;++k) shelf::peaks(slot(k),x);
        wet_l=x[0]+x[1]; wet_r=x[0]-x[1];
      }
    }
    if(liftOn){
      if(*e.lift_clock<=0) NSEEL_code_execute(e.lift_update);
      *e.lift_clock-=1;
      if(t_(*e.sat_live) && !((int)*e.sat_pos&((int)*e.sat_c-1))) NSEEL_code_execute(e.sat_block);
      lift::render(e,lifted,eff_dry_l,eff_dry_r,wet_l,wet_r);
      if(t_(*e.sat_on)) lift::saturate(e,wet_l,wet_r);
    }
    if(*e.dsp_mix_ramp_remaining>0){
      *e.dsp_mix_smooth+=*e.dsp_mix_ramp_step; *e.dsp_mix_ramp_remaining-=1;
      if(*e.dsp_mix_ramp_remaining<=0) *e.dsp_mix_smooth=*e.dsp_mix_target;
    }
    if(*e.slider153>=.5){
      spl[0]=*e.dsp_wet_blend*(eff_dry_l-wet_l); spl[1]=*e.dsp_wet_blend*(eff_dry_r-wet_r);
    } else {
      const double mix=*e.dsp_mix_smooth*(*e.dsp_wet_blend);
      spl[0]=eff_dry_l+mix*(wet_l-eff_dry_l); spl[1]=eff_dry_r+mix*(wet_r-eff_dry_r);
      spl[0]*=*e.dsp_out_gain; spl[1]*=*e.dsp_out_gain;
      if(t_(*e.solo_target)) *e.solo_blend=emin(1,*e.solo_blend+*e.dsp_blend_step);
      else if(*e.solo_blend>0) *e.solo_blend=emax(0,*e.solo_blend-*e.dsp_blend_step);
      if(*e.solo_blend>0){
        if(live) NSEEL_code_execute(e.live_listen);
        else { EEL_F *el=e.ram(*e.ear_l),*er=e.ram(*e.ear_r); const int64_t ep=i_(*e.ear_pos); *e.ear_a=el[ep]; *e.ear_b=er[ep]; *e.ear_pos+=1; }
        *e.ear_dry+=*e.ear_rate*(dry_l*dry_l+dry_r*dry_r-*e.ear_dry);
        *e.ear_band+=*e.ear_rate*((*e.ear_a)*(*e.ear_a)+(*e.ear_b)*(*e.ear_b)-*e.ear_band);
        const double match=emin(4,emax(1,std::sqrt((*e.ear_dry+0.000000000001)/(*e.ear_band+0.000000000001))));
        *e.ear_gain+=*e.ear_rate*(match-*e.ear_gain);
        if(*e.solo_blend>=1){ spl[0]=*e.ear_gain*(*e.ear_a); spl[1]=*e.ear_gain*(*e.ear_b); }
        else { spl[0]+=(*e.ear_gain*(*e.ear_a)-spl[0])*(*e.solo_blend); spl[1]+=(*e.ear_gain*(*e.ear_b)-spl[1])*(*e.solo_blend); }
      }
    }
    if(t_(*e.lab_bypass) || *e.bypass_mix>0){
      *e.bypass_mix=emax(0,emin(1,*e.bypass_mix+(t_(*e.lab_bypass)?1:-1)*(*e.bypass_step)));
      if(eq_(*e.bypass_mix,1)){ spl[0]=eff_dry_l; spl[1]=eff_dry_r; }
      else { spl[0]+=(eff_dry_l-spl[0])*(*e.bypass_mix); spl[1]+=(eff_dry_r-spl[1])*(*e.bypass_mix); }
    }
    *e.audio_ran=1;
    *e.dsp_position=(double)((pos+1)&MASK); *e.dsp_out_position+=1; *e.dsp_samples_seen+=1;
    if(*e.dsp_out_position>=*e.dsp_hop){
      *e.dsp_out_position=0; NSEEL_code_execute(e.hop);
      {
        const double* cl=e.ram(*e.dsp_cut_l); const double* cr=e.ram(*e.dsp_cut_r);
        const double* pon=e.ram(*e.dsp_point_filter); const double* plf=e.ram(*e.dsp_point_log_freq);
        const double* pq=e.ram(*e.dsp_point_q); const double* pch=e.ram(*e.point_channel);
        double pf[32];
        if((e.ft.xfade_pos>0?e.ft.target_ft:e.ft.active_ft)!=4)
          for(int pi=0;pi<32;++pi){
            if(pon[pi]>=0.5){
              const double lf=plf[pi];
              if(!e.last_pf_valid[pi] || lf!=e.last_plf[pi]){
                e.last_plf[pi]=lf;
                e.last_pf[pi]=lf>0.01?std::exp(lf):1000.0;
                e.last_pf_valid[pi]=true;
              }
              pf[pi]=e.last_pf[pi];
            } else pf[pi]=1000.0;
          }
        const bool ms_h=e.ft_is_ms_hop && t_(*e.ft_is_ms_hop);
        const double* shared=t_(*e.ms_merge) ? e.ram(*e.ms_cut0) : nullptr;
        e.ft.bank.peaks=std::max(0,std::min(int(*e.ft_peaks),32));
        e.ft.bank.bins=e.ram(*e.ft_bins);
        e.ft.bank.ceiling=*e.slider14;
        e.ft.bank.room[0]=dsOn ? e.ram(*e.ft_room_l) : nullptr;
        e.ft.bank.room[1]=dsOn ? e.ram(*e.ft_room_r) : nullptr;
        e.ft.on_hop(cl,cr,ms_h,pon,pf,pq,pch,(int)*e.dsp_hop,shared,t_(*e.sp_running));
        if(t_(*e.lift_running)) NSEEL_code_execute(e.lift_release);
      }
    }
    if(t_(*e.res_phase)) NSEEL_code_execute(e.res_step);
    spl[0]=store_(spl[0]); spl[1]=store_(spl[1]);
    if(num_outs==2){outs[0][i]=spl[0]; outs[1][i]=spl[1];}
    else for(int c=0;c<num_outs;c++) outs[c][i]=spl[c<4?c:0];
  }
  // Apply the JSFX time-base transition after both scalar and tiled paths.
  // Steady state only needs the last two samples of each block.
  if(frames>0 && num_outs>=2){
    if(*e.jump_left>0){
      const auto smooth=[](double t){
        t=std::max(0.,std::min(t,1.));
        return t*t*(3.-2.*t);
      };
      const double len=*e.jump_len, fill=*e.jump_fill;
      for(int i=0;i<frames && *e.jump_left>0;i++){
        const double k=len+fill-*e.jump_left+1.;
        const double a=1.-smooth(k/len), b=smooth((k-fill)/len);
        const double t=std::max(0.,1.-3.*k/len), v=k*t*t*t;
        outs[0][i]=store_(a*(*e.jump_l+*e.jump_dl*v)+b*outs[0][i]);
        outs[1][i]=store_(a*(*e.jump_r+*e.jump_dr*v)+b*outs[1][i]);
        *e.jump_left-=1.;
      }
    }
    *e.jump_prev_l=frames>1?outs[0][frames-2]:*e.jump_last_l;
    *e.jump_prev_r=frames>1?outs[1][frames-2]:*e.jump_last_r;
    *e.jump_last_l=outs[0][frames-1];
    *e.jump_last_r=outs[1][frames-1];
  }
}

// sfs_ms_sum(l,r,m,s,bands): l = r = m + s.
EEL_F NSEEL_CGEN_CALL sfs_ms_sum(void* o,INT_PTR,EEL_F** a){
  EEL_F** B=(EEL_F**)o; const int n=(int)(*a[4]+.5);
  View l(B,*a[0],n,false),r(B,*a[1],n,false),m(B,*a[2],n),s(B,*a[3],n);
  for(int i=0;i<n;i++) l[i]=r[i]=m[i]+s[i];
  l.store(); r.store(); return 0;
}
// sfs_ms_curves(l,r,c0,m,s,rm,rs,bands): keep the main cut in c0, add each half's cut where its points reach.
EEL_F NSEEL_CGEN_CALL sfs_ms_curves(void* o,INT_PTR,EEL_F** a){
  EEL_F** B=(EEL_F**)o; const int n=(int)(*a[7]+.5);
  View l(B,*a[0],n),r(B,*a[1],n),c0(B,*a[2],n,false),m(B,*a[3],n),s(B,*a[4],n),rm(B,*a[5],n),rs(B,*a[6],n);
  for(int i=0;i<n;i++){
    const double p=l[i]; c0[i]=p;
    l[i]=rm[i]>0 ? p*(1-rm[i])+m[i] : p;
    r[i]=rs[i]>0 ? p*(1-rs[i])+s[i] : p;
  }
  l.store(); r.store(); c0.store(); return 0;
}

// sfs_tones(x,n,mix,c): sat_sing(), eight tones at a time. Per tone the last two samples and 2 cos w.
SFS_CLONES void tones(double* x,int n,double* mix,int c){
  constexpr int W=8;
  for(;n>0;n-=W,x+=3*W){
    const int k=std::min(n,W);
    alignas(32) double a[W]={},b[W]={},d[W]={};
    for(int j=0;j<k;++j){ a[j]=x[3*j]; b[j]=x[3*j+1]; d[j]=x[3*j+2]; }
    for(int i=0;i<c;i+=2){
      double u=0,v=0;
      for(int j=0;j<W;++j) b[j]=d[j]*a[j]-b[j];
      for(int j=0;j<W;++j) a[j]=d[j]*b[j]-a[j];
      for(int j=0;j<W;++j) u+=b[j];
      for(int j=0;j<W;++j) v+=a[j];
      mix[i]+=u; mix[i+1]+=v;
    }
    for(int j=0;j<k;++j){ x[3*j]=a[j]; x[3*j+1]=b[j]; }
  }
}
EEL_F NSEEL_CGEN_CALL sfs_tones(void* o,INT_PTR,EEL_F** a){
  EEL_F** B=(EEL_F**)o; const int n=(int)(*a[1]+.5),c=(int)(*a[3]+.5);
  View x(B,*a[0],3*n),mix(B,*a[2],c,false);
  for(int i=0;i<c;++i) mix[i]=0;
  tones(&x[0],n,&mix[0],c);
  x.store(); mix.store(); return 0;
}

// Saturation, one for one the script's sat_read(), sat_room(), sat_loss_map(), sat_allow() and sat_next_peak().
inline double soft(double x){ x=emax(0,emin(1,x)); return x*x*(3-2*x); }
inline double dB10(double x){ return 10/std::log(10.)*std::log(x); }
SFS_CLONES double powers(const double* __restrict b,double* __restrict m,int n){
  double top=0;
  for(int k=0;k<=n;++k) m[k]=b[2*k]*b[2*k]+b[2*k+1]*b[2*k+1];
  for(int k=0;k<=n;++k) top=m[k]>top ? m[k] : top;
  return top;
}
EEL_F NSEEL_CGEN_CALL sfs_sat_read(void* o,INT_PTR,EEL_F** a){
  EEL_F** B=(EEL_F**)o; const int at=(int)*a[2],n=(int)*a[3];
  View b(B,*a[0],n+2,false),p(B,*a[1],n),w(B,*a[4],n),m(B,*a[5],n/2+3,false);
  auto& fft=ns().fft; double *in=fft.in,*out=&b[0];
  for(int i=0;i<n-at;++i) in[i]=p[at+i]*w[i];
  for(int i=n-at;i<n;++i) in[i]=p[at+i-n]*w[i];
  pffftd_transform_ordered(fft.get(bits_of(n)),in,fft.out,fft.work,PFFFT_FORWARD);
  for(int i=0;i<n;++i) out[i]=2*fft.out[i];
  out[n]=out[1]; out[1]=out[n+1]=0;
  const double top=powers(out,&m[0],n/2);
  double s=0; for(int k=0;k<=n/2;++k) s+=m[k];
  m[n/2+1]=s; m[n/2+2]=top;
  b.store(); m.store(); return 0;
}
SFS_CLONES void room(const double* __restrict s,const double* __restrict m,double* __restrict wide,double* __restrict tight,double* __restrict q,int n){
  for(int k=0;k<=n;++k){
    const double x=s[k+20]-s[k-21]-s[k+6]+s[k-7], y=s[k+4]-s[k-5];
    wide[k]=(x>0?x:0)/28+.00000000000001; tight[k]=(y>0?y:0)/9+.00000000000001; q[k]=m[k]/wide[k];
  }
}
EEL_F NSEEL_CGEN_CALL sfs_sat_room(void* o,INT_PTR,EEL_F** a){
  EEL_F** B=(EEL_F**)o; const int n=(int)*a[5]; const bool held=*a[6]!=0;
  View m(B,*a[0],n+1),wide(B,*a[1],n+1,false),tight(B,*a[2],n+1,false),r(B,*a[3],n+1,false),q(B,*a[4],n+1,false),ridge(B,*a[7],n+1),h(B,*a[8],n+1);
  double sums[2048+42]; double* s=sums+21; double t=0; s[-21]=0;
  for(int k=-20;k<=n+20;++k){ t+=m[k<0 ? -1-k : k>n ? 2*n+1-k : k]; s[k]=t; }
  room(s,&m[0],&wide[0],&tight[0],&q[0],n);
  const double lim=held ? 2.238721 : 39.8107;
  for(int k=0;k<=n;++k){
    double p=ridge[k];
    if(q[k]>lim){ const double x=dB10(q[k]); double b=soft((x-16)*.2);
      if(held && h[k]>0) b=emax(b,soft((x-3.5)*.25)*soft(10*h[k]));
      p=emax(p,b); }
    r[k]=p;
  }
  wide.store(); tight.store(); r.store(); q.store(); return 0;
}
// Largest of 15 neighbours. Away from the ends in four steps of pairs.
SFS_CLONES void widest(const double* __restrict d,double* __restrict h,double* __restrict t,int n){
  for(int k=0;k<n;++k) t[k]=d[k]>d[k+1] ? d[k] : d[k+1];                 // 2
  for(int k=0;k+2<n;++k) h[k]=t[k]>t[k+2] ? t[k] : t[k+2];               // 4
  for(int k=0;k+6<n;++k) t[k]=h[k]>h[k+4] ? h[k] : h[k+4];               // 8
  for(int k=7;k+7<=n;++k) h[k]=t[k-7]>t[k] ? t[k-7] : t[k];              // 15
}
EEL_F NSEEL_CGEN_CALL sfs_sat_loss(void* o,INT_PTR,EEL_F** a){
  EEL_F** B=(EEL_F**)o; const int n=(int)*a[3];
  View loss(B,*a[0],240),band(B,*a[1],n+1),d(B,*a[2],n+1,false),ridge(B,*a[4],n+1,false),h(B,*a[5],n+1,false);
  double top=0; for(int i=0;i<240;++i) top=emax(top,loss[i]);
  if(top<=0) for(int k=0;k<=n;++k) d[k]=ridge[k]=h[k]=0;
  else {
    for(int k=0;k<=n;++k){
      int j=(int)band[k]; double m=emax(loss[j],loss[std::min(239,j+1)]);
      if(k<n) for(const int e=(int)band[k+1];++j<=e;) m=emax(m,loss[j]);
      d[k]=m;
    }
    for(int k=0;k<=n;++k){ const double x=emax(d[std::max(0,k-10)],d[std::min(n,k+10)]); ridge[k]=d[k]>x ? soft((d[k]-x-.55)/1.25) : 0; }
    double t[2049]; widest(&d[0],&h[0],t,n);
    for(int k=0;k<=n;++k){ if(k==7) k=n-6; double m=0; for(int j=std::max(0,k-7);j<=std::min(n,k+7);++j) m=emax(m,d[j]); h[k]=m; }
  }
  d.store(); ridge.store(); h.store(); return top>0;
}
EEL_F NSEEL_CGEN_CALL sfs_sat_allow(void* o,INT_PTR,EEL_F** a){
  EEL_F** B=(EEL_F**)o; const int k=(int)*a[3],n=(int)*a[4],age=(int)*a[5],now=(int)*a[6],lo=std::max(0,k-7),hi=std::min(n,k+7);
  double A=0,I=0,over=0,least=1000,most=0,m=0;
  for(int r=0;r<age;++r){
    View p(B,*a[0]+2049*r+lo,hi-lo+1),q(B,*a[1]+2049*r+k,1),d(B,*a[2]+2049*r+k,1);
    for(int j=lo;j<=hi;++j){ const double v=p[j-lo]; if(v>A) A=v; if(v>I && std::abs(j-k)<5) I=v; }
    least=emin(least,d[0]); most=emax(most,d[0]); over=emax(over,q[0]); if(r==now) m=d[0];
  }
  return 1-A+(A>I && m>0 ? (A-I)*soft(m)*(1-soft((most-least)*2.5))*soft((1-dB10(emax(over,.00000000000001)))*.25) : 0);
}
EEL_F NSEEL_CGEN_CALL sfs_sat_peak(void* o,INT_PTR,EEL_F** a){
  int k=(int)*a[1]; const int n=(int)*a[2]; const double lim=*a[3];
  View m((EEL_F**)o,*a[0],n+1);
  while(k<n && !(m[k]>lim && m[k]>m[k-1] && m[k]>=m[k+1])) ++k;
  return k;
}

extern "C" void* sfs_scratch_create(){ return new NativeScratch(); }
extern "C" void sfs_scratch_free(void* p){ delete static_cast<NativeScratch*>(p); }
extern "C" void* sfs_scratch_bind(void* p){
  NativeScratch* prev = tl_scratch;
  tl_scratch = static_cast<NativeScratch*>(p);
  return prev;
}

extern "C" void sfs_native_register(){
  NSEEL_addfunc_varparm("sfs_ms_sum",5,NSEEL_PProc_RAM,&sfs_ms_sum);
  NSEEL_addfunc_varparm("sfs_ms_curves",8,NSEEL_PProc_RAM,&sfs_ms_curves);
  NSEEL_addfunc_varparm("sfs_tones",4,NSEEL_PProc_RAM,&sfs_tones);
  NSEEL_addfunc_varparm("sfs_sat_read",6,NSEEL_PProc_RAM,&sfs_sat_read);
  NSEEL_addfunc_varparm("sfs_sat_room",9,NSEEL_PProc_RAM,&sfs_sat_room);
  NSEEL_addfunc_varparm("sfs_sat_loss",6,NSEEL_PProc_RAM,&sfs_sat_loss);
  NSEEL_addfunc_varparm("sfs_sat_allow",7,NSEEL_PProc_RAM,&sfs_sat_allow);
  NSEEL_addfunc_varparm("sfs_sat_peak",4,NSEEL_PProc_RAM,&sfs_sat_peak);
  NSEEL_addfunc_varparm("sfs_bands",1,NSEEL_PProc_RAM,&sfs_bands);
  NSEEL_addfunc_varparm("sfs_detector",1,NSEEL_PProc_RAM,&sfs_detector);
  NSEEL_addfunc_varparm("sfs_stream",10,NSEEL_PProc_RAM,&sfs_stream);
  NSEEL_addfunc_retptr("sfs_fft_real",2,NSEEL_PProc_RAM,&sfs_fft_real);
  NSEEL_addfunc_retptr("sfs_ifft_real",2,NSEEL_PProc_RAM,&sfs_ifft_real);
  NSEEL_addfunc_retptr("sfs_fft_permute",2,NSEEL_PProc_RAM,&sfs_noop);
  NSEEL_addfunc_retptr("sfs_fft_ipermute",2,NSEEL_PProc_RAM,&sfs_noop);
}
