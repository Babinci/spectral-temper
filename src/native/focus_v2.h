// SPDX-License-Identifier: GPL-3.0-or-later
// Include inside namespace sfs_ft in ft_engine.h in place of FocusRot through FocusState.
struct FocusRot {
    double c[4]{}, s[4]{}, elc[4]{}, els[4]{}, e1c[4]{}, e1s[4]{};
    double rl[4]{}, il[4]{}, rr[4]{}, ir[4]{};
    void reset_state() {
        for (int j=0; j<4; ++j) rl[j]=il[j]=rr[j]=ir[j]=0.0;
    }
};

struct FocusWin {
    int l = 4;
    double w = 0.0, b = 0.0, u3 = 0.0, u4 = 1.0;
    double suml = 0.0, sumr = 0.0;
    FocusRot rot;
    void reset_state() {
        suml = sumr = 0.0;
        rot.reset_state();
    }
};

// Two fixed-frequency estimates. Keep only the component supported
// over both time scales. No samples beyond the current input are read.
struct CurrentEstimate {
    double real=0, imag=0, slow=0, quad=0, previous=0;
    double energy=0, mismatch=0, correction=0, support=0;
    bool empty() const {
        return real==0. && imag==0. && slow==0. && quad==0. && previous==0. &&
               energy==0. && mismatch==0. && correction==0. && support==0.;
    }
    double tick(double x,double c,double s,double a,double b,double ctrl) {
        const double p=c*real-s*imag, q=s*real+c*imag;
        const double y=c*slow-s*quad, z=s*slow+c*quad;
        const double e=x-p;
        // Release the two-sample power envelope over several samples.
        // A genuine silent pair still drains the estimator immediately.
        const double pair=x*x+previous*previous;
        previous=clean_scalar(x);
        support=clean_scalar(std::min(65536.*pair,std::max(pair,0.5*support)));
        real=clean_scalar(p+a*e); imag=clean_scalar(q);
        slow=clean_scalar(y+b*(x-y)); quad=clean_scalar(z);
        const double d=(real-slow)*(real-slow)+(q-z)*(q-z);
        const double n=slow*slow+z*z;
        // Smooth both powers before division and the correction after it.
        energy=clean_scalar(energy+ctrl*(n-energy));
        mismatch=clean_scalar(mismatch+ctrl*(d-mismatch));
        const double loss=0.004*mismatch/(energy+0.004*mismatch+1e-14);
        correction=clean_scalar(correction+ctrl*(loss-correction));
        const double g=1.-correction;
        const double k=std::min(1.0, 16384.0*support/(n*s*s+1e-14));
        if(k<1.) { real*=k; imag*=k; slow*=k; quad*=k; }
        return (p+0.5*a*e)*k*g;
    }
};
struct FocusSlot {
    CurrentEstimate leftNow, rightNow;
    double rateNow=0, rateSlow=0, lowNow=0;
    int active = 0;
    int configured = 0;
    int chan = 0; // 0=linked stereo, 1=Mid, 2=Side
    double fc = 1000.0, q = 4.0;
    FocusWin w1, w2;
    bool same_window = false;
    // The windows a moving bell leaves behind, faded out over the hop.
    FocusWin x1, x2;
    bool fading = false;
    CurrentEstimate leftOld, rightOld;
    double cOld=0, sOld=0, rateOld=0, rateSlowOld=0, lowOld=0;
    double dens_to = 0.0, dens_step = 0.0;
    double e_sum = 0.0, h_sum = 0.0;
    double thr_floor = 0.0;
    double gain_sm = 0.0, disagreement = 0.0, applied = 0.0;
    double dens_taper = 1.0;
    int cut_idx = 0;
    double cut_frac = 0.0;
    double last_cut_fc = -1.0;
    double str_cur_l = 0.0, str_cur_r = 0.0;
    double str_step_l = 0.0, str_step_r = 0.0;
    std::vector<double> e_hist, h_hist;

    void alloc(int len) {
        e_hist.assign(len, 0.0);
        h_hist.assign(len, 0.0);
    }
    void reset_state() {
        leftNow=rightNow=CurrentEstimate{};
        rateNow = rateSlow = lowNow = 0.0;
        active = 0;
        configured = 0;
        chan = 0;
        fc = q = 0.0;
        last_cut_fc = -1.0;
        dens_taper = 1.0;
        fading = false;
        dens_to = dens_step = 0.0;
        w1.reset_state();
        w2.reset_state();
        e_sum = h_sum = gain_sm = disagreement = applied = 0.0;
        str_cur_l = str_cur_r = str_step_l = str_step_r = 0.0;
        std::fill(e_hist.begin(), e_hist.end(), 0.0);
        std::fill(h_hist.begin(), h_hist.end(), 0.0);
    }
};

struct FocusState {
    static constexpr int kMask = 4095;
    static constexpr int kRing = 4096;
    static constexpr double kEps = 1e-22;

    double sr = 48000.0;
    // Tiles cannot cross a hop or overtake the oldest sample needed by a window.
    static constexpr int tileCapacity=128;
    bool causal=false;
    bool pristine=true;
    int zero_run=2*kRing;
    int delay = 144;
    int len = 96;
    double agree = 0.0, fine = 0.0;
    double speed = 0.0, slew = 0.0, ctrl = 0.0, reject = 0.0, guard = 0.0;
    int pos = 0, warm = 0, t = 0;
    double hist = 0.0, pp = 0.0, last = 0.0;
    std::array<double, kRing> dryl{}, dryr{}, left{}, right{};
    std::array<FocusSlot, kMaxPoints> slots;
    bool density_dirty = true;
    int active_count = 0, order[kMaxPoints]{};
    double contribution[kMaxPoints][kMaxPoints]{};
    bool dirty[kMaxPoints]{};

    static inline void setup_rot(FocusRot& m, int j, double w, int l) {
        m.c[j] = std::cos(w); m.s[j] = std::sin(w);
        m.elc[j] = std::cos(l * w); m.els[j] = -std::sin(l * w);
        m.e1c[j] = std::cos((l + 1) * w); m.e1s[j] = std::sin((l + 1) * w);
    }
    static inline double fc_dir(int l, double w) {
        double z = std::sin(w * 0.5);
        return std::fabs(z) < 1e-11 ? (double)(2 * l + 1) : std::sin((l + 0.5) * w) / z;
    }
    static inline double fc_window(int l, double b, double w) {
        return fc_dir(l, w) + 0.5 * (fc_dir(l, w + b) + fc_dir(l, w - b));
    }
    void setup_win(FocusWin& u, double f, double q, double mult) const {
        double w = 2.0 * kPi * f / sr;
        double rad = std::max(4.0, std::min((double)(delay - 1),
                     (0.83 + 1.25 * std::pow(q / 3.0, 0.98)) * sr / f * mult));
        int l = (int)std::floor(rad);
        double b = kPi / rad;
        u.l = l; u.w = w; u.b = b;
        double s0 = fc_window(l, b, 0.0);
        double s1 = fc_window(l, b, w);
        double s2 = 0.5 * (s0 + fc_window(l, b, 2.0 * w));
        u.u3 = s1 / s0;
        u.u4 = 1.0 / (s2 - u.u3 * s1);
        setup_rot(u.rot, 0, w, l);
        setup_rot(u.rot, 1, w - b, l);
        setup_rot(u.rot, 2, w + b, l);
        setup_rot(u.rot, 3, b, l);
    }
    static inline double fc_tone(const FocusWin& u, double w) {
        return (0.5 * (fc_window(u.l, u.b, w + u.w) + fc_window(u.l, u.b, w - u.w))
                - u.u3 * fc_window(u.l, u.b, w)) * u.u4;
    }
    void prefill_rot(FocusRot& m, int j, double w, int l, int ref_pos) const {
        double rl = 0.0, il = 0.0, rr = 0.0, ir = 0.0;
        for (int n = -l; n <= l; ++n) {
            int idx = (ref_pos + n) & kMask;
            double xl = left[idx], xr = right[idx];
            double cw = std::cos(w * n), sw = -std::sin(w * n);
            rl += xl * cw; il += xl * sw;
            rr += xr * cw; ir += xr * sw;
        }
        m.rl[j] = rl; m.il[j] = il; m.rr[j] = rr; m.ir[j] = ir;
    }
    void prefill_win(FocusWin& u, int ref_pos) const {
        double sl = 0.0, srr = 0.0;
        for (int n = -u.l; n <= u.l; ++n) {
            int idx = (ref_pos + n) & kMask;
            sl += left[idx];
            srr += right[idx];
        }
        u.suml = sl; u.sumr = srr;
        prefill_rot(u.rot, 0, u.w, u.l, ref_pos);
        prefill_rot(u.rot, 1, u.w - u.b, u.l, ref_pos);
        prefill_rot(u.rot, 2, u.w + u.b, u.l, ref_pos);
        prefill_rot(u.rot, 3, u.b, u.l, ref_pos);
    }
    // Weights from the script (hr_update) keep overlapping bells inside Max cut. Null: older projects.
    const double* weights=nullptr;
    int fade_pos=0;
    double fade_inv=0.0;
    static void fadeWindows(double w,double x1l,double x1r,double x2l,double x2r,
                     double& l1,double& r1,double& l2,double& r2) {
        l1=x1l+w*(l1-x1l); r1=x1r+w*(r1-x1r);
        l2=x2l+w*(l2-x2l); r2=x2r+w*(r2-x2r);
    }
    void recompute_density() {
        int* act = order;
        int na = 0;
        // Live processes the residual. Keep the shared stereo estimators
        // upstream of both independent halves, stable within each pass.
        for (int pass = 0; pass <= int(causal); ++pass)
            for (int i = 0; i < kMaxPoints; ++i)
                if (slots[i].active && slots[i].configured &&
                    (!causal || int(slots[i].chan != 0) == pass)) act[na++] = i;
        active_count = na;
        for (int ai = 0; ai < na; ++ai) {
            int i = act[ai];
            double wi = slots[i].w1.w;
            double sum = 0.0;
            for (int aj = 0; aj < (weights ? 0 : na); ++aj) {
                int j = act[aj];
                // A routed point cannot change shared or opposite-half weights.
                if (slots[j].chan && slots[i].chan != slots[j].chan) continue;
                // Rebuild only affected rows/columns. Preserve original sum order.
                if (!density_dirty && !dirty[i] && !dirty[j]) {
                    sum += contribution[i][j];
                    continue;
                }
                const FocusSlot& m = slots[j];
                double a = fc_tone(m.w1, wi);
                double b = fc_tone(m.w2, wi);
                double d = a - b;
                double c = (a * a) / (a * a + 1.2 * d * d + kEps);
                contribution[i][j] = std::max(0.0, (a + 0.45 * c * d) * (0.95 + 0.05 * c));
                sum += contribution[i][j];
            }
            double dens = weights ? weights[i] : 1.0 / std::max(1.0, sum);
            double fhz = wi * sr / (2.0 * kPi);
            double low = std::max(0.0, std::min(1.0, (fhz - 150.0) / 150.0));
            slots[i].lowNow=low*low*(3.0-2.0*low);
            slots[i].dens_taper = dens * low * low * (3.0 - 2.0 * low);
        }
        // The kept contributions are not refreshed while the script supplies the weights.
        std::fill_n(dirty, kMaxPoints, false);
        density_dirty = weights != nullptr;
    }
    void prepare(double sample_rate) {
        sr = std::max(8000.0, sample_rate);
        delay = std::max(8, (int)std::floor(0.003 * sr + 0.5));
        len = std::max(4, (int)std::floor(0.002 * sr + 0.5));
        ctrl = 1.0 - std::exp(-1.0 / (0.002 * sr));
        agree = 1.0 - std::exp(-1.0 / (0.005 * sr));
        fine = 1.0 - std::exp(-1.0 / (0.003 * sr));
        speed = 1.0 - std::exp(-1.0 / (0.0007 * sr));
        slew = 1.0 - std::exp(-1.0 / (0.00045 * sr));
        for (auto& s : slots) {
            s.alloc(len);
            s.configured = 0;
            s.active = 0;
            s.thr_floor = (double)len * std::pow(10.0, (-6.0 - 68.0) / 10.0);
        }
        active_count = 0;
        reset();
    }
    void reset() {
        dryl.fill(0.0); dryr.fill(0.0); left.fill(0.0); right.fill(0.0);
        pos = warm = t = 0;
        pristine=true;
        zero_run=2*kRing;
        hist = pp = last = reject = guard = 0.0;
        for (auto& s : slots) s.reset_state();
        active_count = 0;
        density_dirty = true;
    }
    void update_hop(const double* cut_l, const double* cut_r,
                    const double* pt_on, const double* pt_freq, const double* pt_q,
                    const double* pt_chan, int hop_len, const double* linked_cut = nullptr,
                    const double* script_weights = nullptr) {
        double inv_hop = 1.0 / std::max(1, hop_len);
        weights = script_weights;
        fade_pos = 0;
        fade_inv = inv_hop;
        int ref_pos = (pos - delay - 1) & kMask;
        bool need_dens = density_dirty;
        for (int p = 0; p < kMaxPoints; ++p) {
            FocusSlot& s = slots[p];
            bool on = pt_on[p] >= 0.5;
            s.fading = false;
            if (s.dens_step != 0.0) { s.dens_taper = s.dens_to; s.dens_step = 0.0; }
            if (!on) {
                if (s.active) { s.active = 0; s.str_cur_l = s.str_cur_r = s.str_step_l = s.str_step_r = 0.0; need_dens = true; }
                continue;
            }
            double fc = std::max(60.0, std::min(sr * 0.45, pt_freq[p]));
            double q = std::max(0.3, std::min(40.0, pt_q[p]));
            int ch = std::max(0, std::min(2, (int)(pt_chan[p] + 0.5)));
            bool geom_changed = !s.configured || std::fabs(s.fc - fc) > 1e-4 * fc || std::fabs(s.q - q) > 1e-3;
            bool was_off = !s.active;
            if (s.chan != ch) need_dens = true;
            if (geom_changed || was_off || s.chan != ch) dirty[p] = true;
            if (weights && causal && geom_changed && !was_off && s.chan == ch) {
                s.leftOld=s.leftNow; s.rightOld=s.rightNow;
                s.cOld=s.w1.rot.c[0]; s.sOld=s.w1.rot.s[0];
                s.rateOld=s.rateNow; s.rateSlowOld=s.rateSlow; s.lowOld=s.lowNow;
                s.fading=true;
            }
            if (was_off || s.chan!=ch || (!weights && std::fabs(s.fc-fc)>.15*std::max(60.,s.fc))) {
                s.leftNow=s.rightNow=CurrentEstimate{};
                s.disagreement=s.applied=0.0;
            }
            if (geom_changed || was_off || s.chan!=ch) {
                const double w=2*kPi*fc/sr;
                const double k=3.25*std::sin(w)/(5.0*std::pow(std::max(1.0,q)/5.0,q>5?1.15:0.56));
                s.rateNow=2*k/(2+k);
                s.rateSlow=s.rateNow*0.87;
            }
            if (geom_changed) {
                if (weights && !causal && !was_off && warm > 0) {
                    s.x1 = s.w1; s.x2 = s.same_window ? s.w1 : s.w2;
                    prefill_win(s.x1, ref_pos); prefill_win(s.x2, ref_pos);
                    s.fading = true;
                }
                setup_win(s.w1, fc, q, 1.0);
                setup_win(s.w2, fc, q, 1.65);
                // Only equal fractional radii, never merely equal integer lengths.
                s.same_window = s.w1.b == s.w2.b && s.w1.l == s.w2.l;
                s.fc = fc; s.q = q; s.configured = 1;
                if (warm > 0) {
                    prefill_win(s.w1, ref_pos);
                    if (!s.same_window) prefill_win(s.w2, ref_pos);
                } else {
                    s.w1.reset_state(); s.w2.reset_state();
                }
                need_dens = true;
            } else if (was_off && warm > 0) {
                prefill_win(s.w1, ref_pos);
                if (!s.same_window) prefill_win(s.w2, ref_pos);
            }
            s.active = 1;
            s.chan = ch;
            if (was_off) need_dens = true;

            // Key cache on exact fc (not geom_changed deadband) so JSFX==native stays bit-exact.
            if (fc != s.last_cut_fc) {
                s.last_cut_fc = fc;
                if (fc <= 20.0) { s.cut_idx = 0; s.cut_frac = 0.0; }
                else {
                    double p_log = 24.0 * std::log(fc / 20.0) / kLog2;
                    if (p_log <= 0.0) { s.cut_idx = 0; s.cut_frac = 0.0; }
                    else if (p_log >= kBands - 1) { s.cut_idx = kBands - 2; s.cut_frac = 1.0; }
                    else { s.cut_idx = (int)p_log; s.cut_frac = p_log - s.cut_idx; }
                }
            }
            const double cf = s.cut_frac;
            const int ci = s.cut_idx;
            const bool shared = ch == 0 && linked_cut;
            const double* src_l = shared ? linked_cut : cut_l;
            double dbl = src_l[ci] * (1.0 - cf) + src_l[ci + 1] * cf;
            double dbr = shared ? dbl : (cut_r[ci] * (1.0 - cf) + cut_r[ci + 1] * cf);
            if (ch == 1) dbr = dbl;
            if (ch == 2) dbl = dbr;
            if (weights && causal) { dbl *= weights[p]; dbr *= weights[p]; }
            double rl = db_to_rem(dbl);
            double rr = db_to_rem(dbr);
            if (ch == 0) {
                double avg = 0.5 * (rl + rr);
                rl = rr = avg;
            }
            // Keep the full hop ramp. Live alone damps small control motions.
            if (causal) {
                const double dl=rl-s.str_cur_l, dr=rr-s.str_cur_r;
                const double al=s.str_cur_l<0.0001 || rl==0.0 ? 1.0 : std::min(1.0,(dl>0?0.1:0.11)+1.5*dl*dl);
                const double ar=s.str_cur_r<0.0001 || rr==0.0 ? 1.0 : std::min(1.0,(dr>0?0.1:0.11)+1.5*dr*dr);
                rl=s.str_cur_l+al*dl;
                rr=s.str_cur_r+ar*dr;
            }
            s.str_step_l = (rl - s.str_cur_l) * inv_hop;
            s.str_step_r = (rr - s.str_cur_r) * inv_hop;
        }
        if (weights) {
            for (auto& s : slots) s.dens_to = s.dens_taper;
            recompute_density();
            if (!causal)
                for (auto& s : slots)
                    if (s.active && s.applied > 0.0 && s.dens_taper != s.dens_to) {
                        std::swap(s.dens_taper, s.dens_to);
                        s.dens_step = (s.dens_to - s.dens_taper) * inv_hop;
                    }
        } else if (need_dens) recompute_density();
    }
#if defined(__GNUC__) && defined(__x86_64__) && !defined(FOCUS_SCALAR)
    // Each lane uses the old scalar operation order, including both magnitude checks.
    template<bool wide>
    static inline __attribute__((always_inline)) void turn(
            const FocusRot& m, double* re, double* im, double enter, double leave) {
        if (wide) {
            typedef double V __attribute__((vector_size(32)));
            typedef long long Mask __attribute__((vector_size(32)));
            V r,z,c,s,ec,es,lc,ls;
            std::memcpy(&r,re,32); std::memcpy(&z,im,32);
            std::memcpy(&c,m.c,32); std::memcpy(&s,m.s,32);
            std::memcpy(&ec,m.elc,32); std::memcpy(&es,m.els,32);
            std::memcpy(&lc,m.e1c,32); std::memcpy(&ls,m.e1s,32);
            const V p=c*r-s*z+ec*enter-lc*leave, q=s*r+c*z+es*enter-ls*leave;
            // Match clean_scalar exactly, including NaNs, infinities and 1e-24.
            const Mask sign={0x7fffffffffffffffLL,0x7fffffffffffffffLL,
                             0x7fffffffffffffffLL,0x7fffffffffffffffLL};
            // Unsigned range [bits(1e-24),bits(inf)) via a single signed compare.
            using U=unsigned long long __attribute__((vector_size(32)));
            constexpr auto bias=0x8000000000000000ULL-0x3af357c299a88ea7ULL;
            constexpr auto limit=(long long)(0x7ff0000000000000ULL+bias);
            const Mask ap=(Mask)((U)((Mask)p & sign)+bias), aq=(Mask)((U)((Mask)q & sign)+bias);
            const V clean_p=(V)((Mask)p & (ap<limit));
            const V clean_q=(V)((Mask)q & (aq<limit));
            std::memcpy(re,&clean_p,32); std::memcpy(im,&clean_q,32);
        } else {
            for(int i=0;i<4;i+=2){
                typedef double V __attribute__((vector_size(16)));
                typedef long long Mask __attribute__((vector_size(16)));
                V r,z,c,s,ec,es,lc,ls;
                std::memcpy(&r,re+i,16); std::memcpy(&z,im+i,16);
                std::memcpy(&c,m.c+i,16); std::memcpy(&s,m.s+i,16);
                std::memcpy(&ec,m.elc+i,16); std::memcpy(&es,m.els+i,16);
                std::memcpy(&lc,m.e1c+i,16); std::memcpy(&ls,m.e1s+i,16);
                const V p=c*r-s*z+ec*enter-lc*leave, q=s*r+c*z+es*enter-ls*leave;
                // Match clean_scalar exactly, including NaNs, infinities and 1e-24.
                const Mask sign={0x7fffffffffffffffLL,0x7fffffffffffffffLL};
                const V ap=(V)((Mask)p & sign), aq=(V)((Mask)q & sign);
                const V clean_p=(V)((Mask)p & (ap>=1e-24) & (ap<=__DBL_MAX__));
                const V clean_q=(V)((Mask)q & (aq>=1e-24) & (aq<=__DBL_MAX__));
                std::memcpy(re+i,&clean_p,16); std::memcpy(im+i,&clean_q,16);
            }
        }
    }
#else
    template<bool wide>
    static inline void turn(const FocusRot& m, double* re, double* im, double enter, double leave) {
        for (int i=0; i<4; ++i) {
            double r=re[i], z=im[i];
            re[i]=clean_scalar(m.c[i]*r-m.s[i]*z+m.elc[i]*enter-m.e1c[i]*leave);
            im[i]=clean_scalar(m.s[i]*r+m.c[i]*z+m.els[i]*enter-m.e1s[i]*leave);
        }
    }
#endif
    template<bool wide>
#if defined(__GNUC__)
    __attribute__((always_inline))
#endif
    inline
    void fit(FocusWin& u, int kpos, double& fp, double& fq) const {
        const int j=(kpos+u.l)&kMask, k=(kpos-u.l-1)&kMask;
        const double fx=left[j], fy=right[j], fa=left[k], fb=right[k];
        u.suml=clean_scalar(u.suml+fx-fa);
        u.sumr=clean_scalar(u.sumr+fy-fb);
        FocusRot& m=u.rot;
        turn<wide>(m,m.rl,m.il,fx,fa);
        turn<wide>(m,m.rr,m.ir,fy,fb);
        double l=m.rl[0]+0.5*m.rl[1]+0.5*m.rl[2];
        double r=m.rr[0]+0.5*m.rr[1]+0.5*m.rr[2];
        fp=(l-u.u3*(u.suml+m.rl[3]))*u.u4;
        fq=(r-u.u3*(u.sumr+m.rr[3]))*u.u4;
    }
    // After routing, both sides of a point receive the same target. Round
    // small changes at hop boundaries without delaying a large gain move.
    inline void advance_strength(FocusSlot& s) const {
        s.str_cur_l += s.str_step_l;
        s.str_cur_r += s.str_step_r;
        const double target = s.str_cur_l;
        const double sm = s.applied + fine * (target - s.applied);
        s.applied = target <= 1e-12 ? 0.0
                  : std::max(target - 1e-4, std::min(target + 1e-4, sm));
    }

    template<bool wide>
#if defined(__GNUC__)
    __attribute__((always_inline))
#endif
    inline
    void stepImpl(double in_l, double in_r, double& dry_l, double& dry_r, double& wet_l, double& wet_r) {
        feed(in_l,in_r);

        int kpos = (pos - delay) & kMask;
        ++fade_pos;
        double dl = 0.0, dr = 0.0;
        for (int i = 0; i < active_count; ++i) {
            FocusSlot& s = slots[order[i]];
            advance_strength(s);
            double l1, r1, l2, r2;
            fit<wide>(s.w1, kpos, l1, r1);
            if (s.same_window) { l2 = l1; r2 = r1; }
            else fit<wide>(s.w2, kpos, l2, r2);
            s.dens_taper += s.dens_step;
            if (s.fading) {
                double a, b, c, d;
                fit<wide>(s.x1, kpos, a, b); fit<wide>(s.x2, kpos, c, d);
                fadeWindows(std::min(1.0, fade_pos*fade_inv), a, b, c, d, l1, r1, l2, r2);
            }
            accumulate(s,l1,r1,l2,r2,t,warm,dl,dr);
        }
        dry_l = dryl[kpos];
        dry_r = dryr[kpos];
        wet_l = dry_l - clean_scalar(dl);
        wet_r = dry_r - clean_scalar(dr);
        pos = (pos + 1) & kMask;
        if (warm < delay) {
            warm++;
        } else {
            t++;
            if (t >= len) t = 0;
        }
        flush_silence();
    }
#if defined(__GNUC__) && defined(__x86_64__) && defined(__ELF__) && !defined(SFS_NO_CLONES) && !defined(FOCUS_SCALAR)
    __attribute__((target("avx2"), noinline))
    void stepWide(double l, double r, double& dl, double& dr, double& wl, double& wr) {
        stepImpl<true>(l,r,dl,dr,wl,wr);
    }
#endif
    // Only the estimator sleeps. The side chain, hop detector, ramps and
    // delay clocks are still live. Even a single nonzero sample wakes the tile.
    bool sleep(double* l,double* r,double* wl,double* wr,int n) {
        if (!pristine) return false;
        if (!causal && (zero_run < 2*kRing || guard!=0. || reject!=0.)) return false;
        for (int k=0;k<n;++k) if (l[k]!=0. || r[k]!=0.) return false;
        for (int i=0;i<active_count;++i) {
            FocusSlot& u=slots[order[i]];
            // Efficient may use fused operations in its original tile.
            // Leave all moving controls to that exact path until settled.
            if (!causal && (u.dens_step!=0. || u.fading || u.applied!=0. || u.str_cur_l!=0. || u.disagreement!=0. ||
                            u.str_step_l!=0. || u.str_step_r!=0.)) return false;
            if (u.str_step_l==0. && u.str_step_r==0.) continue;
            // Keep the original Live addition order, including hop rounding.
            for (int k=0;k<n;++k) {
                u.str_cur_l+=u.str_step_l;
                u.str_cur_r+=u.str_step_r;
            }
        }
        fade_pos+=n;
        if (causal) {
            for(int k=0;k<n;++k){ wl[k]=l[k]; wr[k]=r[k]; }
        } else {
            // The ring is empty. Continue to write signed zero for the dry tap.
            for(int k=0;k<n;++k){
                dryl[pos]=l[k]; dryr[pos]=r[k];
                const int center=(pos-delay)&kMask;
                wl[k]=l[k]=dryl[center]; wr[k]=r[k]=dryr[center];
                pos=(pos+1)&kMask;
                if(warm<delay) ++warm;
                else if(++t>=len) t=0;
            }
        }
        return true;
    }
    void checkLiveSleep(double l,double r) {
        if(l!=0. || r!=0.) { pristine=false; zero_run=0; return; }
        // Test actual fields. No amplitude threshold or assumed release time.
        if(++zero_run<256) return;
        zero_run=0;
        for(int i=0;i<active_count;++i){
            const auto& u=slots[order[i]];
            if(!u.leftNow.empty() || !u.rightNow.empty()) return;
        }
        for(auto& u:slots) u.fading=false;
        pristine=true;
    }
    // Estimate on the remaining signal in point order. The windowed
    // path's density compensation would count the overlap a second time.
    void current(double l,double r,double& wl,double& wr) {
        double dl=0, dr=0;
        ++fade_pos;
        for(int i=0;i<active_count;++i) {
            FocusSlot& u=slots[order[i]];
            const int ch=u.chan;
            const double a0=l-dl, b0=r-dr;
            const double x=ch==1?.5*(a0+b0):ch==2?.5*(a0-b0):a0;
            const double y=ch==0?b0:0;
            const double c=u.w1.rot.c[0], s=u.w1.rot.s[0];
            u.str_cur_l+=u.str_step_l; u.str_cur_r+=u.str_step_r;
            double a=u.leftNow.tick(x,c,s,u.rateNow,u.rateSlow,ctrl)*(u.lowNow*u.str_cur_l);
            double b=u.rightNow.tick(y,c,s,u.rateNow,u.rateSlow,ctrl)*(u.lowNow*u.str_cur_r);
            if(u.fading) {
                const double w=std::min(1.0,fade_pos*fade_inv);
                a=w*a+(1.-w)*u.leftOld.tick(x,u.cOld,u.sOld,u.rateOld,u.rateSlowOld,ctrl)*(u.lowOld*u.str_cur_l);
                b=w*b+(1.-w)*u.rightOld.tick(y,u.cOld,u.sOld,u.rateOld,u.rateSlowOld,ctrl)*(u.lowOld*u.str_cur_r);
            }
            dl+=a; dr+=ch==1?a:ch==2?-a:b;
        }
        wl=l-clean_scalar(dl); wr=r-clean_scalar(dr);
        checkLiveSleep(l,r);
    }
    inline void step(double l, double r, double& dl, double& dr, double& wl, double& wr) {
        if (pristine && sleep(&l,&r,&wl,&wr,1)) { dl=l; dr=r; return; }
        if(causal) { dl=l; dr=r; current(l,r,wl,wr); return; }
#if defined(__GNUC__) && defined(__x86_64__) && defined(__ELF__) && !defined(SFS_NO_CLONES) && !defined(FOCUS_SCALAR)
        if (__builtin_cpu_supports("avx2")) {
            stepWide(l,r,dl,dr,wl,wr);
            return;
        }
#endif
        stepImpl<false>(l,r,dl,dr,wl,wr);
    }

    template<bool wide>
#if defined(__GNUC__)
    __attribute__((always_inline))
#endif
    inline bool fitMono(FocusWin& win, int p0, int n, double* outL,double* outR) const {
        const int j=(p0-delay+win.l)&kMask, p=(p0-delay-win.l-1)&kMask;
        if(std::max(j,p)+n>kMask+1 ||
           std::memcmp(&win.suml,&win.sumr,8) ||
           std::memcmp(win.rot.rl,win.rot.rr,sizeof win.rot.rl) ||
           std::memcmp(win.rot.il,win.rot.ir,sizeof win.rot.il) ||
           std::memcmp(&left[j],&right[j],n*8) || std::memcmp(&left[p],&right[p],n*8))return false;
        auto u=win;
        for(int d=0;d<n;++d){
            const double x=left[j+d], a=left[p+d];
            u.suml=clean_scalar(u.suml+x-a);
            turn<wide>(u.rot,u.rot.rl,u.rot.il,x,a);
            const double v=u.rot.rl[0]+.5*u.rot.rl[1]+.5*u.rot.rl[2];
            outL[d]=outR[d]=(v-u.u3*(u.suml+u.rot.rl[3]))*u.u4;
        }
        std::memcpy(u.rot.rr,u.rot.rl,sizeof u.rot.rl);
        std::memcpy(u.rot.ir,u.rot.il,sizeof u.rot.il);
        u.sumr=u.suml;
        win=u;
        return true;
    }
    template<bool wide>
#if defined(__GNUC__)
    __attribute__((always_inline))
#endif
    inline void fitRun(FocusWin& win, int p0, int n, double* outL, double* outR) const {
        auto u=win;

        int j=(p0-delay+u.l)&kMask, p=(p0-delay-u.l-1)&kMask;
        int k=0;
        while(k<n) {
            const int run=std::min(n-k,kMask+1-std::max(j,p));
            for(int d=0;d<run;++d){
                const double fx=left[j+d], fy=right[j+d], fa=left[p+d], fb=right[p+d];
                u.suml=clean_scalar(u.suml+fx-fa);
                u.sumr=clean_scalar(u.sumr+fy-fb);
                FocusRot& m=u.rot;
                turn<wide>(m,m.rl,m.il,fx,fa);
                turn<wide>(m,m.rr,m.ir,fy,fb);
#if defined(__GNUC__) && defined(__x86_64__) && !defined(FOCUS_SCALAR)
                using V2=double __attribute__((vector_size(16)));
                const V2 v0={m.rl[0],m.rr[0]}, v1={m.rl[1],m.rr[1]};
                const V2 v2={m.rl[2],m.rr[2]}, v3={m.rl[3],m.rr[3]};
                const V2 sum={u.suml,u.sumr};
                const V2 fit=(v0+.5*v1+.5*v2-u.u3*(sum+v3))*u.u4;
                outL[k+d]=fit[0]; outR[k+d]=fit[1];
#else
                const double l=m.rl[0]+.5*m.rl[1]+.5*m.rl[2];
                const double r=m.rr[0]+.5*m.rr[1]+.5*m.rr[2];
                outL[k+d]=(l-u.u3*(u.suml+m.rl[3]))*u.u4;
                outR[k+d]=(r-u.u3*(u.sumr+m.rr[3]))*u.u4;
#endif
            }
            k+=run; j=(j+run)&kMask; p=(p+run)&kMask;
        }
        win=u;
    }
    inline void accumulate(FocusSlot& s,double l1,double r1,double l2,double r2,
                           int t,int warm,double& dl,double& dr) const {
        double a = l1 - l2, b = r1 - r2;
        if (warm >= delay) {
            double e, h;
            if (s.chan == 1) {
                double ml = 0.5 * (l1 + r1), ma = 0.5 * (a + b);
                e = ml * ml; h = ma * ma;
            } else if (s.chan == 2) {
                double sl = 0.5 * (l1 - r1), sa = 0.5 * (a - b);
                e = sl * sl; h = sa * sa;
            } else {
                e = 0.5 * (l1 * l1 + r1 * r1);
                h = 0.5 * (a * a + b * b);
            }
            s.e_sum = clean_scalar(s.e_sum + e - s.e_hist[t]);
            s.h_sum = clean_scalar(s.h_sum + h - s.h_hist[t]);
            s.e_hist[t] = e;
            s.h_hist[t] = h;
            double v = std::max(0.0, s.e_sum);
            double d = std::max(0.0, s.h_sum);
            double vt = v + s.thr_floor;
            s.disagreement = clean_scalar(s.disagreement + agree * (1.2 * d / (vt + 1.2 * d + kEps) - s.disagreement));
            double c = 1.0 - s.disagreement;
            double g = (0.95 + 0.05 * c) * v / (vt + kEps);
            s.gain_sm = clean_scalar(s.gain_sm + slew * (g - s.gain_sm));
            double sc = s.gain_sm * s.dens_taper;
            if (sc > 0.0) {
                if (s.chan == 1) {
                    double res = (0.5 * (l1 + r1) + 0.45 * c * 0.5 * (a + b)) * sc * s.applied;
                    dl += res; dr += res;
                } else if (s.chan == 2) {
                    double res = (0.5 * (l1 - r1) + 0.45 * c * 0.5 * (a - b)) * sc * s.applied;
                    dl += res; dr -= res;
                } else {
                    dl += (l1 + 0.45 * c * a) * sc * s.applied;
                    dr += (r1 + 0.45 * c * b) * sc * s.applied;
                }
            }
        }
    }

    inline void flush_silence(){
        if(!pristine && zero_run>=kRing && hist==0. && pp==0. && last==0.){
            for(auto& sl:slots){
                sl.w1.reset_state(); sl.w2.reset_state();
                sl.e_sum=sl.h_sum=0.;
                std::fill(sl.e_hist.begin(),sl.e_hist.end(),0.);
                std::fill(sl.h_hist.begin(),sl.h_hist.end(),0.);
                if(zero_run>=2*kRing) sl.gain_sm=0.;
            }
            if(zero_run>=2*kRing) pristine=true;
        }
    }
    inline void feed(double in_l,double in_r){
        if(in_l!=0. || in_r!=0.) { pristine=false; zero_run=0; }
        else if(zero_run<2*kRing) ++zero_run;
        dryl[pos] = in_l; dryr[pos] = in_r;
        double power = 0.5 * (in_l * in_l + in_r * in_r);
        int prev = (pos - 1) & kMask;
        double r = last / (32.0 * hist + 12.0 * (pp + power) + 1e-14);
        r *= r;
        reject = clean_scalar(reject + slew * (r * r / (1.0 + r * r) - reject));
        guard = clean_scalar(guard + slew * (reject - guard));
        // Preserve the immediate response to an isolated spike. The
        // emergency guard uses 8x the ratio threshold (8^4 = 4096).
        double wt = (1.0 - guard) / (1.0 + r * r / 4096.0);
        hist = clean_scalar(hist + speed * (last - hist));
        left[prev] = wt * dryl[prev];
        right[prev] = wt * dryr[prev];
        pp = last; last = power;
    }
    // Process a point at a time, retaining the original order of every sum.
    template<bool wide>
#if defined(__GNUC__)
    __attribute__((always_inline))
#endif
    inline
    void tileImpl(double* xl, double* xr, double* yl, double* yr, int n) {
        const int p0=pos, t0=t, w0=warm, f0=fade_pos;
        fade_pos+=n;
        for(int k=0;k<n;++k){
            const double in_l=xl[k], in_r=xr[k];
            feed(in_l,in_r);
            const int center=(pos-delay)&kMask;
            xl[k]=dryl[center]; xr[k]=dryr[center];
            yl[k]=yr[k]=0.;
            pos=(pos+1)&kMask;
        }
        for (int i=0;i<active_count;++i) {
            FocusSlot& s=slots[order[i]];
            // Before the first nonzero input every projection and history is zero.
            // Never sleep a decaying window. Continue detector ramps and ring clocks.
            if(pristine){
                for(int k=0;k<n;++k){
                    advance_strength(s);
                    s.dens_taper += s.dens_step;
                    if (s.disagreement != 0.0)
                        s.disagreement = clean_scalar(s.disagreement - agree * s.disagreement);
                }
                continue;
            }
            double al[tileCapacity], ar[tileCapacity], bl[tileCapacity], br[tileCapacity];
            if(!fitMono<wide>(s.w1,p0,n,al,ar)) fitRun<wide>(s.w1,p0,n,al,ar);
            if(!s.same_window && !fitMono<wide>(s.w2,p0,n,bl,br)) fitRun<wide>(s.w2,p0,n,bl,br);
            double cl[tileCapacity], cr[tileCapacity], el[tileCapacity], er[tileCapacity];
            if(s.fading){ fitRun<wide>(s.x1,p0,n,cl,cr); fitRun<wide>(s.x2,p0,n,el,er); }
            int t=t0;
            for(int k=0;k<n;++k){
                const int warm=w0+k;
                double &dl=yl[k], &dr=yr[k];
                advance_strength(s);
                double l1=al[k], r1=ar[k];
                double l2=s.same_window?l1:bl[k], r2=s.same_window?r1:br[k];
                s.dens_taper += s.dens_step;
                if(s.fading) fadeWindows(std::min(1.0,(f0+k+1)*fade_inv),cl[k],cr[k],el[k],er[k],l1,r1,l2,r2);
                accumulate(s,l1,r1,l2,r2,t,warm,dl,dr);
                if(warm>=delay && ++t>=len) t=0;
            }
        }
        for(int k=0;k<n;++k){
            yl[k]=xl[k]-clean_scalar(yl[k]);
            yr[k]=xr[k]-clean_scalar(yr[k]);
            if(warm<delay) ++warm;
            else if(++t>=len) t=0;
        }
        flush_silence();
        // OPT-04: re-enter pristine sleep earlier (2*delay+2 instead of 2*kRing)
        // only when ring state and every active slot state are exact zero.
        if(!pristine && zero_run >= 2 * delay + 2 && hist == 0.0 && pp == 0.0 && last == 0.0){
            bool all_zero = true;
            for(int i=0;i<active_count && all_zero;++i){
                const FocusSlot& s = slots[order[i]];
                if(s.e_sum != 0.0 || s.h_sum != 0.0 || s.gain_sm != 0.0 || s.disagreement != 0.0 ||
                   s.w1.suml != 0.0 || s.w1.sumr != 0.0) { all_zero = false; break; }
                for(int j=0;j<4;++j)
                    if(s.w1.rot.rl[j] != 0.0 || s.w1.rot.il[j] != 0.0 ||
                       s.w1.rot.rr[j] != 0.0 || s.w1.rot.ir[j] != 0.0) { all_zero = false; break; }
                if(all_zero && !s.same_window){
                    if(s.w2.suml != 0.0 || s.w2.sumr != 0.0) { all_zero = false; break; }
                    for(int j=0;j<4;++j)
                        if(s.w2.rot.rl[j] != 0.0 || s.w2.rot.il[j] != 0.0 ||
                           s.w2.rot.rr[j] != 0.0 || s.w2.rot.ir[j] != 0.0) { all_zero = false; break; }
                }
                if(all_zero){
                    for(int j=0;j<len;++j)
                        if(s.e_hist[j] != 0.0 || s.h_hist[j] != 0.0) { all_zero = false; break; }
                }
            }
            if(all_zero) pristine = true;
        }
    }
#if defined(__GNUC__) && defined(__x86_64__) && defined(__ELF__) && !defined(SFS_NO_CLONES) && !defined(FOCUS_SCALAR)
    __attribute__((target("avx2,fma"), noinline))
    void wideTileFma(double* l,double* r,double* a,double* b,int n) {
        tileImpl<true>(l,r,a,b,n);
    }
    __attribute__((target("avx2"), noinline))
    void wideTile(double* l,double* r,double* a,double* b,int n) {
        tileImpl<true>(l,r,a,b,n);
    }
#endif
#if defined(__GNUC__) && defined(__x86_64__) && defined(__ELF__) && !defined(SFS_NO_CLONES) && !defined(FOCUS_SCALAR)
    // Paired left/right samples, identical to clean_scalar (including NaN/Inf).
    // Signed compare after biasing the unsigned magnitude range.
    __attribute__((target("avx2"),always_inline))
    static inline __m128d cleanPair(__m128d x) {
        const auto sign=_mm_set1_epi64x(0x7fffffffffffffffLL);
        const auto bias=_mm_set1_epi64x(0x8000000000000000ULL-0x3af357c299a88ea7ULL);
        const auto lim=_mm_set1_epi64x(0x7ff0000000000000ULL+0x8000000000000000ULL-0x3af357c299a88ea7ULL);
        const auto mag=_mm_and_si128(_mm_castpd_si128(x),sign);
        return _mm_and_pd(x,_mm_castsi128_pd(_mm_cmpgt_epi64(lim,_mm_add_epi64(mag,bias))));
    }
    // A tile ends before any hop change. Each point still sees exactly the
    // preceding residual in the same order. Only the two channels run in parallel.
    __attribute__((target("avx2"),noinline))
    void liveTile(const double* l,const double* r,double* wl,double* wr,int n) {
        using V=__m128d;
        V sum[tileCapacity]{}, dry[tileCapacity];
        for(int k=0;k<n;++k) dry[k]=_mm_set_pd(r[k],l[k]);
        for(int i=0;i<active_count;++i) {
            auto& u=slots[order[i]];
            const int ch=u.chan;
            const V c=_mm_set1_pd(u.w1.rot.c[0]), s=_mm_set1_pd(u.w1.rot.s[0]);
            const V a=_mm_set1_pd(u.rateNow), b=_mm_set1_pd(u.rateSlow);
            const V rate=_mm_set1_pd(ctrl), low=_mm_set1_pd(u.lowNow);
            V strength=_mm_set_pd(u.str_cur_r,u.str_cur_l);
            const V step=_mm_set_pd(u.str_step_r,u.str_step_l);
            auto& L=u.leftNow;
            auto& R=u.rightNow;
            V real=_mm_set_pd(R.real,L.real), imag=_mm_set_pd(R.imag,L.imag);
            V slow=_mm_set_pd(R.slow,L.slow), quad=_mm_set_pd(R.quad,L.quad);
            V previous=_mm_set_pd(R.previous,L.previous), support=_mm_set_pd(R.support,L.support);
            V energy=_mm_set_pd(R.energy,L.energy), mismatch=_mm_set_pd(R.mismatch,L.mismatch);
            V correction=_mm_set_pd(R.correction,L.correction);
            for(int j=0;j<n;++j) {
                V x=dry[j]-sum[j];
                if(ch) x=_mm_set_sd(ch==1?.5*(x[0]+x[1]):.5*(x[0]-x[1]));
                strength+=step;
                const V p=c*real-s*imag, q=s*real+c*imag;
                const V y=c*slow-s*quad, z=s*slow+c*quad;
                const V e=x-p, pair=x*x+previous*previous;
                previous=cleanPair(x);
                support=cleanPair(_mm_min_pd(_mm_max_pd(.5*support,pair),65536.*pair));
                real=cleanPair(p+a*e); imag=cleanPair(q);
                slow=cleanPair(y+b*(x-y)); quad=cleanPair(z);
                const V d=(real-slow)*(real-slow)+(q-z)*(q-z);
                const V power=slow*slow+z*z;
                energy=cleanPair(energy+rate*(power-energy));
                mismatch=cleanPair(mismatch+rate*(d-mismatch));
                const V loss=.004*mismatch/(energy+.004*mismatch+1e-14);
                correction=cleanPair(correction+rate*(loss-correction));
                const V k=_mm_min_pd(16384.*support/(power*s*s+1e-14),_mm_set1_pd(1.));
                real*=k; imag*=k; slow*=k; quad*=k;
                V v=(p+.5*a*e)*k*(1.-correction)*(low*strength);
                if(ch) v=_mm_set_pd(ch==1?v[0]:-v[0],v[0]);
                sum[j]+=v;
            }
            u.str_cur_l=strength[0]; u.str_cur_r=strength[1];
            L.real=real[0]; L.imag=imag[0]; L.slow=slow[0]; L.quad=quad[0];
            R.real=real[1]; R.imag=imag[1]; R.slow=slow[1]; R.quad=quad[1];
            L.previous=previous[0]; L.energy=energy[0]; L.mismatch=mismatch[0];
            R.previous=previous[1]; R.energy=energy[1]; R.mismatch=mismatch[1];
            L.correction=correction[0]; L.support=support[0];
            R.correction=correction[1]; R.support=support[1];
        }
        for(int k=0;k<n;++k){
            const auto v=dry[k]-cleanPair(sum[k]);
            wl[k]=v[0]; wr[k]=v[1];
        }
        // Check the final state only. Never mark a tile pristine if any
        // subsequent sample in that tile could have woken the estimators.
        int tail=0;
        while(tail<n && l[n-1-tail]==0. && r[n-1-tail]==0.) ++tail;
        if(tail<n){ pristine=false; zero_run=0; }
        zero_run+=tail;
        if(zero_run>=256) checkLiveSleep(0.,0.);
    }
#endif

    void tile(double* l,double* r,double* a,double* b,int n) {
        if (pristine && sleep(l,r,a,b,n)) return;
        if(causal) {
#if defined(__GNUC__) && defined(__x86_64__) && defined(__ELF__) && !defined(SFS_NO_CLONES) && !defined(FOCUS_SCALAR)
            bool fading=false;
            for(int i=0;i<active_count;++i) fading|=slots[order[i]].fading;
            if(!fading && __builtin_cpu_supports("avx2")) return liveTile(l,r,a,b,n);
#endif
            for(int i=0;i<n;++i) current(l[i],r[i],a[i],b[i]);
            return;
        }
#if defined(__GNUC__) && defined(__x86_64__) && defined(__ELF__) && !defined(SFS_NO_CLONES) && !defined(FOCUS_SCALAR)
        if(__builtin_cpu_supports("avx2")) {
            if(__builtin_cpu_supports("fma")) return wideTileFma(l,r,a,b,n);
            return wideTile(l,r,a,b,n);
        }
#endif
        tileImpl<false>(l,r,a,b,n);
    }
};
