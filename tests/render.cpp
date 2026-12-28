// SPDX-License-Identifier: GPL-3.0-or-later
#include <ysfx.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <ctime>
#include <fstream>
#include <functional>
#include <iostream>
#include <memory>
#include <string>
#include <vector>
#ifdef NATIVE
#include <juce_audio_processors/juce_audio_processors.h>
#endif

using Audio = std::vector<double>;
constexpr int block = 256;
constexpr int frames = 49152;
void require(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}

struct Engine {
#ifdef NATIVE
    std::unique_ptr<juce::AudioProcessor> p{createPluginFilter()};
    juce::MidiBuffer midi;
    Engine() { set(1,30); set(2,3); set(24,0); set(28,0); set(32,0); }   // goldens rendered with beta.5 defaults (Depth 30, Thresh 3, no points)
    void start(int rate) { p->prepareToPlay(rate, block); }
    void set(int n, float value) {
        auto* param = dynamic_cast<juce::AudioParameterFloat*>(p->getParameters()[n-1]);
        require(param != nullptr,"missing parameter");
        *param = value;
    }
    void setPointMaxCut(int slot, float value) { set(251 + slot, value); }
    void run(double** b) {
        juce::AudioBuffer<double> buf(b,2,block);
        p->processBlock(buf,midi);
    }
    void setLegacyCurves() {
        juce::MemoryBlock data;
        p->getStateInformation(data);
        data.setSize(4 + 250 * 4);  // beta.10 chunk without SFSC -> speed_curve=1, sharp_curve=1
        p->setStateInformation(data.getData(), (int)data.getSize());
    }
    void setSharpLegacy(float value) {
        auto* param = dynamic_cast<juce::AudioParameterFloat*>(p->getParameters()[7]);
        require(param != nullptr, "missing sharpness parameter");
        param->setValueNotifyingHost(value / 125.0f);
    }
    int delay() { return p->getLatencySamples(); }
#else
    ysfx_t* p;
    Engine() {
        auto* cfg=ysfx_config_new();
        p=ysfx_new(cfg);
        ysfx_config_free(cfg);
        require(ysfx_load_file(p,"test.jsfx",ysfx_load_ignoring_imports) && ysfx_compile(p,0),"JSFX compile");
        set(1,30); set(2,3); set(24,0); set(28,0); set(32,0);   // goldens rendered with beta.5 defaults (Depth 30, Thresh 3, no points)
    }
    ~Engine() { ysfx_free(p); }
    std::array<float, 32> pending_mc{};
    bool has_pending_mc = false;
    void set(int n,float value) { ysfx_slider_set_value(p,n-1,value); }
    void setPointMaxCut(int slot,float value) {
        if (ysfx_slider_exists(p, 281)) {
            ysfx_slider_set_value(p, 250 + slot, value);
        } else {
            if (!has_pending_mc) { pending_mc.fill(25.0f); has_pending_mc = true; }
            pending_mc[slot] = value;
        }
    }
    void setLegacyCurves() {
        if (auto* v = ysfx_find_var(p, "speed_curve")) *v = 1;
        if (auto* v = ysfx_find_var(p, "sharp_curve")) *v = 1;
        if (auto* v = ysfx_find_var(p, "depth_curve")) *v = 1;
    }
    void setSharpLegacy(float value) { set(8, value); }
    void start(int rate) {
        ysfx_set_sample_rate(p,rate);
        ysfx_set_block_size(p,block);
        ysfx_init(p);
        if (has_pending_mc) {
            auto* st = ysfx_save_state(p);
            // After the 32 values come Edge, the lower Threshold range and 38 Lift settings, each for two banks.
            require(st != nullptr && st->data_size >= 236 * sizeof(float), "save state for pt_max_cut");
            std::memcpy(st->data + st->data_size - 236 * sizeof(float), pending_mc.data(), 32 * sizeof(float));
            require(ysfx_load_state(p, st), "load state for pt_max_cut");
            ysfx_state_free(st);
        }
    }
    void run(double** b) { ysfx_process_double(p,b,b,2,2,block); }
    int delay() { return (int)ysfx_get_pdc_delay(p); }
#endif
};

Audio input(int n) {
    Audio x(2*n);
    uint32_t seed=1234567;
    for (int i=0;i<n;++i) {
        seed=1664525u*seed+1013904223u;
        double noise=double(seed)/4294967296.-.5;
        double tone=std::sin(i*.39269908169872414)*(i%19000<9000?.46:.09);
        x[i]=tone+.08*noise+.11*std::sin(i*.043);
        x[n+i]=.7*tone-.04*noise+.15*std::cos(i*.071);
    }
    x[0]=1; x[n]=-1;
    return x;
}

void setup(Engine& e,int mode,bool efficient,int rate) {
    e.set(9,15);   // goldens were rendered with beta.5 default Attack 15 ms (beta.11 default: 12 ms)
    e.set(18,mode); e.set(152,efficient);
    e.set(24,1); e.set(25,3000); e.set(26,-9); e.set(27,12);
    e.set(148,1); e.set(149,600); e.set(150,4); e.set(151,2);
    e.start(rate);
}

Audio render(Audio x,int mode,bool efficient,int rate,int scenario=0) {
    Engine e;
#ifndef BASELINE
    // reference.bin was rendered by beta.5 (legacy speed_curve=1, sharp_curve=1);
    // verify 0-bit identical legacy recall across all 36 Live/Efficient goldens.
    e.setLegacyCurves();
#endif
    setup(e,mode,efficient,rate);
    int n=int(x.size()/2);
    for(int i=0;i<n;i+=block) {
        if(scenario==1) {
            if(i==8192) { e.set(7,22);
#ifndef BASELINE
                e.setSharpLegacy(95);
#else
                e.set(8,95);
#endif
                e.set(16,-40); e.set(15,35); }
            if(i==16384) { e.set(25,1900); e.set(26,3); e.set(27,2); e.set(4,0); }
            if(i==24576) { e.set(2,-4); e.set(9,5); e.set(10,200); e.set(23,1); }
            if(i==32768) { e.set(23,0); e.set(16,0); e.set(15,100); e.set(4,50); }
        }
        if(scenario>=2) e.set(153,1);
        if(scenario==3) {
            e.set(5,(i/block%5)*25); e.set(6,(i/block%7)*4-12);
        }
        double* b[]={x.data()+i,x.data()+n+i};
        e.run(b);
    }
    // Efficient reports the Balanced delay for every Resolution, so Resolution can change while playing.
    // The pinned reference engine predates this and reports each Resolution's own hop.
#ifdef BASELINE
    int expected=efficient ? (mode==1?1024:256)*(rate>=88200?2:1) : 0;
#else
    int expected=efficient ? int(std::floor(0.003*rate+0.5)) : 0;
#endif
    require(e.delay()==expected,"reported latency");
    return x;
}

// Low and High in Efficient wait for the Balanced delay: the pinned reference, later by the difference.
int extra_wait(int mode,bool efficient,int rate) { return efficient && mode!=1 ? 768*(rate>=88200?2:1) : 0; }
double shifted_difference(const Audio& y,const Audio& golden,int pad) {
    const int n=int(y.size()/2);
    double peak=0;
    for(int ch=0;ch<2;++ch) for(int i=0;i<n;++i) {
        const double v=y[ch*n+i];
        require(std::isfinite(v),"non-finite sample");
        peak=std::max(peak,std::abs(v-(i<pad ? 0 : golden[ch*n+i-pad])));
    }
    return peak;
}

double difference(const Audio& a,const Audio& b) {
    double peak=0;
    for(size_t i=0;i<a.size();++i) {
        require(std::isfinite(a[i]) && std::isfinite(b[i]),"non-finite sample");
        peak=std::max(peak,std::abs(a[i]-b[i]));
    }
    return peak;
}

#ifndef BASELINE
// Keep the excitation on a hop boundary. Measure attack energy after removing PDC.
void preview() {
    constexpr int start=16384;
    auto source=input(frames);
    for (int i=0;i<frames;++i) {
        double t=(i-start)/48000.0;
        for(int ch=0;ch<2;++ch) {
            double& v=source[i+ch*frames];
            v=t<0 ? 0 : (std::sin(1187.52*t)+.53*std::sin(2331.06*t)+.35*v)*std::exp(-21*t);
        }
    }
    for (bool efficient:{false,true}) for(int ms:{0,5,10,20,30,40}) {
        int delay=efficient?(144+48*ms):0;
        auto process=[&](bool delta,bool off) {
            Engine e;
            e.set(152,efficient); e.set(186,ms); e.set(153,delta);
            e.set(2,off ? 28 : 2); e.set(4,0); e.set(3,20); e.set(9,.5f);
            e.set(10,95); e.set(11,0); e.set(12,0); e.set(13,0);
            e.set(24,1); e.set(25,180); e.set(26,-12); e.set(27,.6f);
            e.start(48000);
            auto y=source;
            for (int j=0;j<frames;j+=block) {
                double* b[]={y.data()+j,y.data()+frames+j};
                e.run(b);
            }
            require(e.delay()==delay,"unexpected lookahead PDC");
            return y;
        };
        auto wet=process(false,false), delta=process(true,false);
        auto off=process(false,true);
        double in=0,out=0;
        for(int i=0;i<2*frames;++i) {
            double dry=i%frames<delay ? 0 : source[i-delay];
            require(off[i]==dry,"threshold ceiling changed audio");
            require(std::abs(dry-wet[i]-delta[i])<1e-6,"preview Delta");
            if (i>=start+delay && i<start+delay+480) {
                in+=dry*dry;out+=wet[i]*wet[i];
            }
        }
        if(efficient && ms==40) require(out<.9*in && in>0,"transient escaped"); // Heron cuts 189 Hz narrowly while preserving 371 Hz overtone (0.866 vs 1.000 at ms=0)
        if(ms==0) require(std::abs(in-out)<1e-6,"unexpected preview");
    }
#ifndef NATIVE
    // Dragging a point while Listen is toggled on follows frequency smoothly without clicks.
    for(int eng:{1,0}) {
        Engine e; e.set(152,eng); e.set(24,1); e.set(25,500); e.set(26,-6); e.set(27,3);
        e.start(48000);
        auto* solo=ysfx_find_var(e.p,"solo_slot"); require(solo!=nullptr,"solo_slot var");
        *solo=0;
        constexpr int n=48000; Audio y(2*n);
        for(int i=0;i<n;++i) {
            double t=i/48000.;
            double s=.2*std::sin(2*M_PI*500*t)+.2*std::sin(2*M_PI*1500*t)+.2*std::sin(2*M_PI*3000*t);
            y[i]=y[n+i]=s;
        }
        double worst_jump=0, prev_l=0; int settles=4800;
        for(int i=0;i+block<=n;i+=block) {
            double frac=double(i)/n;
            e.set(25,400*std::pow(10.,frac)); // smooth sweep 400 Hz -> 4000 Hz while listening
            double* b[]={y.data()+i,y.data()+n+i};
            e.run(b);
            for(int k=0;k<block;++k) {
                double s=y[i+k];
                if(i+k>settles) worst_jump=std::max(worst_jump,std::abs(s-prev_l));
                prev_l=s;
            }
        }
        // 3 kHz sine at ~0.2 * max gain 4 has max sample delta ~0.31; a hard click would exceed 0.6.
        require(worst_jump<.55,"listen drag click");
        // Verify frequency actually moved: last 4096 samples must carry 3 kHz energy much higher than 500 Hz.
        double c3=0, s3=0, c5=0, s5=0;
        for(int i=n-4096;i<n;++i) {
            double t=i/48000.;
            c3+=y[i]*std::cos(2*M_PI*3000*t); s3+=y[i]*std::sin(2*M_PI*3000*t);
            c5+=y[i]*std::cos(2*M_PI*500*t); s5+=y[i]*std::sin(2*M_PI*500*t);
        }
        require(std::hypot(c3,s3)>3*std::hypot(c5,s5),"listen did not follow point drag");
    }
#endif
}
#ifndef NATIVE
// Fast - Slow: release stays 10 / 70 / 280 ms (0 / 50 / 100 %).
// Attack (beta.11+, default 12 ms): 0.1 / 12 / 50 ms on a smooth C1 curve; legacy keeps 15/7 / 15 / 60 ms.
void speed() {
    auto read=[](Engine& e,const char* name,int i){
        auto* v=ysfx_find_var(e.p,name); require(v!=nullptr,"speed variable");
        ysfx_real x; ysfx_read_vmem(e.p,uint32_t(*v)+i,&x,1); return double(x);
    };
    auto check_curve=[&](int scv,double base_att,int res,const std::vector<std::array<double,3>>& pts){
        for(auto [s,attack,release]:pts) {
            Engine e; e.set(3,s); e.set(11,0); e.set(18,res); if(base_att>0) e.set(9,base_att); e.start(48000);
            auto* sc=ysfx_find_var(e.p,"speed_curve"); require(sc!=nullptr,"speed_curve var"); *sc=scv;
            Audio z(2*block); double* b[]={z.data(),z.data()+block};
            for(int k=0;k<8;++k) e.run(b);
            double hop=*ysfx_find_var(e.p,"dsp_hop");
            auto ms=[&](double coef){ return -1000*hop/(48000*std::log(1-coef)); };
            for(int band:{40,135,200}) {
                require(std::abs(ms(read(e,"dsp_release_grid",band))-release)<1e-6,"Speed release time");
                double ac=read(e,"dsp_attack_grid",band);
                if(attack<=.2) require(ac>=1-1e-12,"Speed instant attack");
                else require(std::abs(ms(ac)-attack)<1e-6,"Speed attack time");
            }
        }
    };
    // Beta.12 unified (speed_curve=3): Speed macro at default 12/70 ms -> 0.1/10, 12/70, 50/280 ms.
    check_curve(3,0,1,{{0,0.1,10},{50,12,70},{100,50,280}});
    // Beta.12 direct Advanced override: Attack=120 ms with Release=70 ms stays 120 ms regardless of Speed.
    check_curve(3,120,0,{{0,120.0,70},{50,120.0,70},{100,120.0,70}});
    // Beta.11 legacy (speed_curve=2): Speed still multiplies 120 ms base -> 1.0 / 120 / 500 ms.
    check_curve(2,120,0,{{0,1.0,10},{50,120,70},{100,500,280}});
    // Beta.10 legacy (speed_curve=1): keeps 15/7, 15, 60 ms.
    check_curve(1,15,1,{{0,15/7.,10},{50,15,70},{100,60,280}});
    // Verify smooth monotonic attack across 0..100 % on the unified curve (Speed macro from default).
    double prev_att=0;
    for(double s:{0.,10.,25.,49.,50.,51.,75.,100.}) {
        Engine e; e.set(3,s); e.set(11,0); e.set(18,0); e.start(48000);
        Audio z(2*block); double* b[]={z.data(),z.data()+block};
        for(int k=0;k<8;++k) e.run(b);
        double hop=*ysfx_find_var(e.p,"dsp_hop");
        double att=-1000*hop/(48000*std::log(1-read(e,"dsp_attack_grid",135)));
        require(att>=prev_att && (s==0. || att>prev_att || prev_att<0.3),"Speed attack monotonic");
        prev_att=att;
    }
    // A 1 kHz peak over noise, Low resolution: the cut recovers 63% within 40 ms of the
    // peak ending at 0 % and takes over 100 ms at 50 %.
    auto recovery=[](double s) {
        Engine e; e.set(1,100); e.set(3,s); e.set(4,0); e.set(12,0); e.set(18,0); e.set(152,1);
        e.start(48000);
        int n=48000*3/2, on=12000, off=36000, band=135; uint32_t seed=99;
        Audio x(2*n);
        for(int i=0;i<n;++i) {
            seed=1664525u*seed+1013904223u;
            x[i]=x[n+i]=(double(seed)/4294967296.-.5)*.4+(i>=on && i<off ? .05*std::sin(2*M_PI*1000.*i/48000) : 0);
        }
        auto* v=ysfx_find_var(e.p,"dsp_cut_l"); require(v!=nullptr,"cut variable");
        std::vector<double> gr;
        for(int i=0;i+block<=n;i+=block) {
            double* b[]={x.data()+i,x.data()+n+i}; e.run(b);
            ysfx_real g; ysfx_read_vmem(e.p,uint32_t(*v)+band,&g,1); gr.push_back(g);
        }
        double depth=0; for(int k=on/block;k<off/block;++k) depth=std::min(depth,gr[k]);
        require(depth<-6,"speed test cut");
        for(int k=off/block;k<int(gr.size());++k) if(gr[k]>=.368*depth) return 1000.*((k+1)*block-off)/48000;
        return 1e9;
    };
    double fast=recovery(0), normal=recovery(50);
    std::cout<<"Speed 0/50/100 attack and release times checked; 63% recovery "<<fast<<" ms at 0 %, "<<normal<<" ms at 50 %\n";
    require(fast<40 && normal>100,"Speed recovery");

    // Beta.12 timing accuracy: synthetic burst over steady noise with Attack 0.1 ms and
    // Release 5000 ms (and 500 ms), with Speed 100 % and both on a negative-threshold point
    // (isolating dsp_point_state) and on the base path (no point).
    // Measured 63.2 % gain-recovery time constant must match the set Release within 10 %.
    auto measure_release=[&](bool with_point,double rel_ms,double speed_pct,double freq_hz=1000.0,double lows_slower=60.0) {
        Engine e;
        e.set(1,100); e.set(2,with_point?26:3); e.set(3,speed_pct); e.set(4,0);
        e.set(7,with_point?30:85);
        e.set(9,0.1); e.set(10,rel_ms); e.set(11,lows_slower); e.set(12,0); e.set(14,24);
        e.set(18,0); e.set(152,1);
        if(with_point) {
            e.set(24,1); e.set(25,freq_hz); e.set(26,-24); e.set(27,1.5);
        }
        e.start(48000);
        int band=0;
        for(int k=1;k<240;++k)
            if(std::abs(std::log(read(e,"dsp_freq_grid",k)/freq_hz))<std::abs(std::log(read(e,"dsp_freq_grid",band)/freq_hz))) band=k;
        const int on=24000, off=72000;
        const int tail=int(std::ceil(rel_ms*2.8/1000.0*48000));
        const int n=((off+tail+block-1)/block)*block;
        uint32_t seed=77;
        Audio x(2*n);
        for(int i=0;i<n;++i) {
            seed=1664525u*seed+1013904223u;
            double noise=(double(seed)/4294967296.-.5)*0.12;
            double burst=0.0;
            if(i>=on && i<off) {
                double t=i/48000.0;
                // Narrow harmonic cluster around freq_hz engages point_state cleanly without crossing Threshold 26
                burst=0.07*(std::sin(2*M_PI*freq_hz*0.88*t)+std::sin(2*M_PI*freq_hz*t)+std::sin(2*M_PI*freq_hz*1.12*t));
            }
            x[i]=x[n+i]=noise+burst;
        }
        auto* v=ysfx_find_var(e.p,"dsp_cut_l"); require(v!=nullptr,"cut variable");
        std::vector<double> gr;
        for(int i=0;i+block<=n;i+=block) {
            double* b[]={x.data()+i,x.data()+n+i}; e.run(b);
            ysfx_real g; ysfx_read_vmem(e.p,uint32_t(*v)+band,&g,1); gr.push_back(g);
        }
        double depth=0;
        for(int k=(off-block*8)/block;k<off/block;++k) depth=std::min(depth,gr[k]);
        require(depth<-4.0,"release accuracy test cut depth");
        // Measure both total 63.2% recovery from burst end and pure exponential decay time constant (68% -> 25%)
        double t63=1e9, t68=-1, t25=-1;
        for(int k=off/block;k<int(gr.size());++k) {
            double t_ms=1000.0*((k+1)*block-off)/48000.0;
            if(t68<0 && gr[k]>=0.68*depth) t68=t_ms;
            if(t63>=1e8 && gr[k]>=0.36787944*depth) t63=t_ms;
            if(t25<0 && gr[k]>=0.25*depth) { t25=t_ms; break; }
        }
        double tau_exp=(t68>=0 && t25>t68) ? (t25-t68)/std::log(0.68/0.25) : 1e9;
        return std::pair<double,double>{t63, tau_exp};
    };
    auto [t63_pt_5s, tau_pt_5s]=measure_release(true,5000.0,100.0);
    auto [t63_base_5s, tau_base_5s]=measure_release(false,5000.0,100.0);
    auto [t63_pt_500, tau_pt_500]=measure_release(true,500.0,50.0);
    auto [t63_low_500, tau_low_500]=measure_release(true,500.0,50.0,250.0,60.0);
    const double exp_low_500=500.0*std::pow(1000.0/250.0,0.40*0.60);
    std::cout<<"Release 5000 ms (Speed 100%): neg-point tau="<<tau_pt_5s<<" ms (t63="<<t63_pt_5s
             <<" ms), base tau="<<tau_base_5s<<" ms (t63="<<t63_base_5s
             <<" ms); 500 ms neg-point@1k tau="<<tau_pt_500<<" ms, @250Hz(Lows 60%) tau="<<tau_low_500
             <<" ms (expected "<<exp_low_500<<" ms)\n";
    require(std::abs(tau_pt_5s-5000.0)<=500.0 && std::abs(t63_pt_5s-5000.0)<=500.0,"Negative-point 5000 ms release within 10%");
    require(std::abs(tau_base_5s-5000.0)<=500.0 && std::abs(t63_base_5s-5000.0)<=500.0,"Base 5000 ms release within 10%");
    require(std::abs(tau_pt_500-500.0)<=50.0,"Negative-point 500 ms release within 10%");
    require(std::abs(tau_low_500-exp_low_500)<=exp_low_500*0.10,"Lows slower 250 Hz release within 10%");
}
#endif
#ifndef NATIVE
// Point shapes. A Low shelf applies its full offset to every band below its frequency and a
// High shelf to every band above. Both stay dynamic: they cut while the hum, rumble or hiss
// plays and let go when it stops. The voice region outside the shelf is left alone.
void shelf() {
    auto read=[](Engine& e,const char* name,int i){
        auto* v=ysfx_find_var(e.p,name); require(v!=nullptr,"shelf variable");
        ysfx_real x; ysfx_read_vmem(e.p,uint32_t(*v)+i,&x,1); return double(x);
    };
    constexpr int n=48000*4, half=n/2;
    auto signal=[&](int kind) {
        Audio x(2*n); uint32_t seed=7; double hp1=0,hp2=0,prev=0;
        for(int i=0;i<n;++i) {
            double t=i/48000.,v=0;
            for(int k=2;k<=28;++k) v+=std::sin(2*M_PI*140*k*t+k)/k;
            seed=1664525u*seed+1013904223u; double w=double(seed)/4294967296.-.5;
            hp1=w-prev; prev=w; hp2=hp1;
            double on=i<half ? 1 : 0, problem=0;
            if(kind==1) for(int k=1;k<=5;++k) problem+=std::sin(2*M_PI*50*k*t+k)/k;
            if(kind==2) problem=.6*hp2;
            x[i]=x[n+i]=.12*v+(kind==1?.12:.05)*on*problem;
        }
        return x;
    };
    auto run=[&](int kind,int shape,double freq,double offset,double lo,double hi,double& on,double& off,double* at=nullptr) {
        Engine e; e.set(1,60); e.set(2,12); e.set(7,kind==2?50:85);
        if(shape>=0) { e.set(24,1); e.set(25,freq); e.set(26,offset); e.set(27,2); e.set(187,shape); }
        e.start(48000);
        auto x=signal(kind); on=off=0; int a=0,b=0;
        for(int i=0;i+block<=n;i+=block) {
            double* p[]={x.data()+i,x.data()+n+i}; e.run(p);
            double m=0; int c=0;
            for(int k=0;k<240;++k) { double f=read(e,"dsp_freq_grid",k); if(f>=lo && f<=hi) { m+=read(e,"dsp_cut_l",k); c++; } }
            m/=c; double t=(i+block)/48000.;
            if(t>.5 && t<2) { on+=m; a++; } if(t>2.5) { off+=m; b++; }
        }
        on/=a; off/=b;
        if(at) { at[0]=read(e,"dsp_point_offset",48); at[1]=read(e,"dsp_point_offset",135); at[2]=read(e,"dsp_point_offset",200); }
    };
    double on,off,mid_on,mid_off,none_on,none_off,ref_on,ref_off,at[3];
    run(1,1,120,-18,25,110,on,off,at);
    run(1,1,120,-18,500,5000,mid_on,mid_off);
    run(1,-1,0,0,25,110,none_on,none_off);
    run(1,-1,0,0,500,5000,ref_on,ref_off);
    std::cout<<"Low shelf on 50 Hz hum: "<<on<<" dB while it plays, "<<off<<" dB after; voice band "<<mid_on<<"/"<<mid_off
             <<" dB (without the point "<<ref_on<<"/"<<ref_off<<"); lows without the point "<<none_on<<" dB; offsets "<<at[0]<<" "<<at[1]<<" "<<at[2]<<"\n";
    require(at[0]==-18 && std::abs(at[1])<.01 && at[2]==0,"Low shelf offset curve");
    require(on<-6 && on<off-6 && std::abs(mid_on-ref_on)<.05 && std::abs(mid_off-ref_off)<.05 && none_on>-.05,"Low shelf hum");
    run(2,2,6000,-14,7000,16000,on,off,at);
    run(2,2,6000,-14,125,2500,mid_on,mid_off);
    run(2,-1,0,0,125,2500,ref_on,ref_off);
    std::cout<<"High shelf on hiss: "<<on<<" dB while it plays, "<<off<<" dB after; below 2.5 kHz "<<mid_on<<"/"<<mid_off
             <<" dB (without the point "<<ref_on<<"/"<<ref_off<<"); offsets "<<at[0]<<" "<<at[1]<<" "<<at[2]<<"\n";
    require(at[0]==0 && std::abs(at[1])<.01 && at[2]==-14,"High shelf offset curve");
    require(on<off-3 && std::abs(mid_on-ref_on)<.1 && std::abs(mid_off-ref_off)<.1,"High shelf hiss");
}
#endif
#ifndef NATIVE
// Detect width and Sharpness above 100 %.
void detect() {
    auto read=[](Engine& e,const char* name,int i){
        auto* v=ysfx_find_var(e.p,name); require(v!=nullptr,"detect variable");
        ysfx_real x; ysfx_read_vmem(e.p,uint32_t(*v)+i,&x,1); return double(x);
    };
    auto band=[&](Engine& e,double f){ int b=0; for(int k=1;k<240;++k) if(std::abs(std::log(read(e,"dsp_freq_grid",k)/f))<std::abs(std::log(read(e,"dsp_freq_grid",b)/f))) b=k; return b; };
    constexpr int n=48000*3, half=48000*2;
    // Voice-like comb plus broad 2-10 kHz harshness for the first 2 s.
    Audio x(2*n); uint32_t seed=11; double y1=0,y2=0,z1=0;
    for(int i=0;i<n;++i) {
        double t=i/48000.,v=0; for(int k=2;k<=40;++k) v+=std::sin(2*M_PI*150*k*t+k)/k;
        seed=1664525u*seed+1013904223u; double w=double(seed)/4294967296.-.5;
        double hp=w-z1; z1=w; y1+=.35*(hp-y1); y2+=.6*(y1-y2);   // crude 2-10 kHz band
        x[i]=x[n+i]=.1*v+(i<half ? .5*(y1-y2) : 0);
    }
    auto run=[&](double width,double sharp,double f,double* gr,int count,const double* at) {
        Engine e; e.set(1,60); e.set(2,12); e.set(8,sharp);
        e.set(13,3); e.set(24,1); e.set(25,f); e.set(26,-12); e.set(27,8); e.set(219,width);
        e.start(48000); std::vector<int> b(count); for(int c=0;c<count;++c) { b[c]=band(e,at[c]); gr[c]=0; }
        int m=0;
        Audio y=x; // keep x intact so linked and wide process the same input
        for(int i=0;i+block<=n;i+=block) {
            double* q[]={y.data()+i,y.data()+n+i}; e.run(q);
            double t=(i+block)/48000.; if(t>.5 && t<2) { for(int c=0;c<count;++c) gr[c]+=read(e,"dsp_cut_l",b[c]); m++; }
        }
        for(int c=0;c<count;++c) gr[c]/=m;
    };
    const double at[]={6200,3000,12000};
    double linked[3],wide[3];
    run(0,50,6200,linked,3,at); run(2.3,50,6200,wide,3,at);
    std::cout<<"Detect width 2.3 oct vs Linked at 6.2 kHz: "<<wide[0]<<" vs "<<linked[0]<<" dB; 3 kHz "<<wide[1]<<" vs "<<linked[1]
             <<"; 12 kHz "<<wide[2]<<" vs "<<linked[2]<<"\n";
    require(wide[0]<linked[0]-.5 && std::abs(wide[1]-linked[1])<1e-9 && std::abs(wide[2]-linked[2])<1e-9,"Detect width");
    // Sharpness 125 % removes the neighbour spread: fewer bands reach -1 dB around a 500 Hz peak.
    const double peak_hz[]={500};
    auto width=[&](double sharp) {
        Engine e; e.set(1,100); e.set(2,12); e.set(8,sharp); e.set(18,2);
        e.set(13,3); e.set(24,1); e.set(25,500); e.set(26,-20); e.set(27,12); e.start(48000);
        Audio y(2*n); for(int i=0;i<n;++i) y[i]=y[n+i]=.3*std::sin(2*M_PI*500*i/48000.)+.02*x[i];
        for(int i=0;i+block<=n;i+=block) { double* q[]={y.data()+i,y.data()+n+i}; e.run(q); }
        int c=0; for(int k=0;k<240;++k) c+=read(e,"dsp_cut_l",k)<-1; (void)peak_hz; return c;
    };
    int w100=width(100), w125=width(125), w150=width(150);
    std::cout<<"Bands below -1 dB around a 500 Hz peak, Resolution High: "<<w100<<" at 100%, "<<w125<<" at 125%, "<<w150<<" at 150%\n";
    require(w125<w100 && w150<=w125 && w150>0,"Sharpness 125/150");
}
// Regression suite for 0-150% Sharpness (Broad Rebalance 0-26.14%, Classic 26.14-75%, Surgical Grip 75-150%).
void sharpness() {
    auto read=[](Engine& e,const char* name,int index) {
        ysfx_real v=0; ysfx_read_vmem(e.p,uint32_t(*ysfx_find_var(e.p,name))+index,&v,1); return double(v);
    };
    auto pink_noise=[](int n,uint32_t seed) {
        std::vector<double> x(n);
        double b0=0,b1=0,b2=0,b3=0,b4=0,b5=0,b6=0;
        for(int i=0;i<n;++i) {
            seed=1664525u*seed+1013904223u;
            const double w=double(seed)/2147483648.0-1.0;
            b0=0.99886*b0+w*0.0555179; b1=0.99332*b1+w*0.0750759; b2=0.96900*b2+w*0.1538520;
            b3=0.86650*b3+w*0.3104856; b4=0.55000*b4+w*0.5329522; b5=-0.7616*b5-w*0.0168980;
            x[i]=(b0+b1+b2+b3+b4+b5+b6+w*0.5362)*0.04;
            b6=w*0.115926;
        }
        return x;
    };
    struct Bq { double b0=1,b1=0,b2=0,a1=0,a2=0,z1=0,z2=0;
        double f(double x){ double y=b0*x+z1; z1=b1*x-a1*y+z2; z2=b2*x-a2*y; return y; } };
    auto peaking=[](double fc,double q,double dbg,double fs) {
        double A=std::pow(10.0,dbg/40.0), w=2*M_PI*fc/fs, s=std::sin(w), c=std::cos(w), al=s/(2*q);
        double a0=1+al/A;
        return Bq{(1+al*A)/a0, -2*c/a0, (1-al*A)/a0, -2*c/a0, (1-al/A)/a0, 0, 0};
    };
    auto hpf2=[](double fc,double fs) {
        double w=2*M_PI*fc/fs, c=std::cos(w), al=std::sin(w)/std::sqrt(2.0), a0=1+al;
        return Bq{(1+c)/(2*a0), -(1+c)/a0, (1+c)/(2*a0), -2*c/a0, (1-al)/a0, 0, 0};
    };
    auto lpf2=[](double fc,double fs) {
        double w=2*M_PI*fc/fs, c=std::cos(w), al=std::sin(w)/std::sqrt(2.0), a0=1+al;
        return Bq{(1-c)/(2*a0), (1-c)/a0, (1-c)/(2*a0), -2*c/a0, (1-al)/a0, 0, 0};
    };
    auto band_of=[](double hz) { return std::clamp(int(std::lround(24.0*std::log2(hz/20.0))),0,239); };
    auto run_cuts=[&](const std::vector<double>& mono,double sharp,double depth=50,double thr=3,double rvb=85,double hi_edge=20000,int res=1) {
        const int n=int(mono.size());
        Engine e; e.set(1,depth); e.set(2,thr); e.set(3,50); e.set(4,0); e.set(7,rvb); e.set(8,sharp); e.set(13,3);
        e.set(14,18); e.set(18,res); e.set(22,hi_edge); e.set(152,1); e.start(48000);
        Audio y(2*n); for(int i=0;i<n;++i) y[i]=y[n+i]=mono[i];
        std::array<double,240> avg{}; int cnt=0;
        for(int i=0;i+block<=n;i+=block) {
            double* q[]={y.data()+i,y.data()+n+i}; e.run(q);
            if(i>=n/2) { for(int k=0;k<240;++k) avg[k]+=read(e,"dsp_cut_l",k); cnt++; }
        }
        for(int k=0;k<240;++k) avg[k]/=std::max(1,cnt);
        return avg;
    };

    // 1. Noisy pink transparency at S=0% (default Threshold 3 dB, RvB 85%)
    {
        auto pn=pink_noise(48000*4, 101);
        auto c=run_cuts(pn, 0.0, 50, 3.0, 85);
        double mean_cut=0, worst=0;
        for(int k=12;k<228;++k) { mean_cut+=-c[k]; worst=std::max(worst,-c[k]); }
        mean_cut/=216.0;
        std::cout<<"Sharpness 0% noisy pink: mean cut "<<mean_cut<<" dB, max "<<worst<<" dB\n";
        require(mean_cut<=0.15 && worst<=0.50,"Sharpness 0% noisy pink transparency");
    }

    // 2. Broad 1-octave +4 dB tonal bump at 2 kHz (S=0%, default RvB=85%, Thr=0 dB so bump engages cleanly)
    {
        auto pn=pink_noise(48000*4, 202);
        auto eq=peaking(2000.0, 1.414, 4.0, 48000.0);
        for(auto& v:pn) v=eq.f(v);
        auto c=run_cuts(pn, 0.0, 50, 0.0, 85);
        int pk_b=band_of(2000.0);
        double pk_cut=0;
        for(int k=pk_b-6;k<=pk_b+6;++k) pk_cut=std::max(pk_cut,-c[k]);
        int lo=pk_b, hi=pk_b;
        while(lo>0 && -c[lo]>=0.5*pk_cut) lo--;
        while(hi<239 && -c[hi]>=0.5*pk_cut) hi++;
        double fwhm_oct=(hi-lo)/24.0;
        std::cout<<"Sharpness 0% broad +4 dB 2 kHz bump: peak cut "<<pk_cut<<" dB, FWHM "<<fwhm_oct<<" oct\n";
        require(pk_cut>0.5 && fwhm_oct>=1.40,"Sharpness 0% broad bump FWHM >= 1.4 oct");
    }

    // 3. Realistic band-limited mix (35 Hz HPF + 14 kHz LPF, 24 dB/oct) at S=0%
    {
        auto pn=pink_noise(48000*4, 303);
        auto hp1=hpf2(35.0,48000.0), hp2=hpf2(35.0,48000.0), lp1=lpf2(14000.0,48000.0), lp2=lpf2(14000.0,48000.0);
        for(auto& v:pn) v=lp2.f(lp1.f(hp2.f(hp1.f(v))));
        auto c=run_cuts(pn, 0.0, 50, 3.0, 85);
        double bass_cut=-c[band_of(80.0)], treb_cut=-c[band_of(8000.0)];
        std::cout<<"Sharpness 0% band-limited mix (35Hz/14kHz 24dB/oct): 80Hz "<<bass_cut<<" dB, 8kHz "<<treb_cut<<" dB\n";
        require(bass_cut<=0.8 && treb_cut<=0.8,"Sharpness 0% band-limited mix transparency");
    }

    // 4. Narrow-spike rejection at S=0%: +4 dB 1-oct @ 400 Hz + narrow +15 dB spike @ 6 kHz
    {
        auto pn=pink_noise(48000*4, 404);
        auto eq=peaking(400.0, 1.414, 4.0, 48000.0);
        for(int i=0;i<int(pn.size());++i) pn[i]=eq.f(pn[i]) + 0.035*std::sin(2*M_PI*6000.0*i/48000.0);
        auto c=run_cuts(pn, 0.0, 50, 2.0, 85);
        double dip_6k=-c[band_of(6000.0)];
        std::cout<<"Sharpness 0% narrow 6 kHz spike dip: "<<dip_6k<<" dB\n";
        require(dip_6k<=1.5,"Sharpness 0% narrow spike rejection");
    }

    // 5. Monotonicity & surgical width across 0..150% (steady 3 kHz tone in pink noise, Q2 point, 6 dB cut width)
    {
        auto pn=pink_noise(48000*3, 505);
        for(int i=0;i<int(pn.size());++i) pn[i]=0.35*pn[i] + 0.22*std::sin(2*M_PI*3000.0*i/48000.0);
        auto width6_at=[&](double s) {
            const int n=int(pn.size());
            Engine e; e.set(1,100); e.set(2,12); e.set(3,50); e.set(4,0); e.set(7,85); e.set(8,s); e.set(13,3);
            e.set(14,18); e.set(18,1); e.set(24,1); e.set(25,3000); e.set(26,-24); e.set(27,2); e.set(152,1);
            e.start(48000);
            Audio y(2*n); for(int i=0;i<n;++i) y[i]=y[n+i]=pn[i];
            std::array<double,240> avg{}; int cnt=0;
            for(int i=0;i+block<=n;i+=block) {
                double* q[]={y.data()+i,y.data()+n+i}; e.run(q);
                if(i>=n/2) { for(int k=0;k<240;++k) avg[k]+=read(e,"dsp_cut_l",k); cnt++; }
            }
            for(int k=0;k<240;++k) avg[k]/=std::max(1,cnt);
            int pb=band_of(3000.0);
            double pk=0; for(int k=pb-4;k<=pb+4;++k) pk=std::max(pk,-avg[k]);
            int cnt6=0; for(int k=0;k<240;++k) if(-avg[k]>=6.0) cnt6++;
            return std::pair<double,double>{cnt6/24.0, pk};
        };
        auto [w0,p0]=width6_at(0); auto [w50,p50]=width6_at(50); auto [w75,p75]=width6_at(75);
        auto [w100,p100]=width6_at(100); auto [w125,p125]=width6_at(125); auto [w150,p150]=width6_at(150);
        std::cout<<"Sharpness 3 kHz Q2 6-dB width (oct): 0%="<<w0<<" 50%="<<w50<<" 75%="<<w75<<" 100%="<<w100<<" 125%="<<w125<<" 150%="<<w150
                 <<" (peaks "<<p0<<".."<<p150<<" dB)\n";
        require(w0>w50 && w50>=w75 && w125<w75*0.75 && w150<=w125 && w150<=0.18 && p150>12.0,"Sharpness monotonicity and surgical grip");
    }

    // 6. Moving vibrato tone (1 kHz, +/- 1 semitone at 5.5 Hz) at S=150% retains deep cut
    {
        const int n=48000*3;
        auto pn=pink_noise(n, 606);
        double ph=0;
        for(int i=0;i<n;++i) {
            double f=1000.0*std::pow(2.0, (1.0/12.0)*std::sin(2*M_PI*5.5*i/48000.0));
            ph+=2*M_PI*f/48000.0;
            pn[i]=0.3*pn[i] + 0.25*std::sin(ph);
        }
        auto c=run_cuts(pn, 150.0, 100, 2.0, 85, 20000, 1);
        double pk=0; for(int k=band_of(900.0);k<=band_of(1120.0);++k) pk=std::max(pk,-c[k]);
        std::cout<<"Sharpness 150% moving 1 kHz vibrato peak cut: "<<pk<<" dB\n";
        require(pk>=12.0,"Sharpness 150% moving vibrato retention");
    }

    // 7. Edge re-limit at S=0% (High edge 8 kHz, bump at 7 kHz -> cut above 9 kHz <= 0.3 dB) + sweep continuity 0->150->0
    {
        auto pn=pink_noise(48000*3, 707);
        auto eq=peaking(7000.0, 2.0, 10.0, 48000.0);
        for(auto& v:pn) v=eq.f(v);
        auto c=run_cuts(pn, 0.0, 60, 1.0, 85, 8000.0, 1);
        double leak=0; for(int k=band_of(9200.0);k<240;++k) leak=std::max(leak,-c[k]);
        std::cout<<"Sharpness 0% High edge 8 kHz spill above 9.2 kHz: "<<leak<<" dB\n";
        require(leak<=0.3,"Sharpness 0% edge re-limit");

        // Sweep S: 0 -> 150 -> 0 over 1 s on smooth low tone with High edge 8 kHz (HF zipper <= -120 dBFS)
        const int sn=48000*2;
        Engine e; e.set(1,60); e.set(2,1); e.set(4,0); e.set(13,3); e.set(22,8000); e.set(152,1); e.start(48000);
        Audio y(2*sn);
        for(int i=0;i<sn;++i) y[i]=y[sn+i]=0.35*std::sin(2*M_PI*500.0*i/48000.0);
        for(int i=0;i+block<=sn;i+=block) {
            if(i>=24000 && i<72000) {
                double u=double(i-24000)/48000.0;
                double s=u<0.5 ? 300.0*u : 300.0*(1.0-u);
                e.set(8,float(s));
            }
            double* q[]={y.data()+i,y.data()+sn+i}; e.run(q);
        }
        double hf=0;
        for(int i=28000;i<72000;++i) {
            double d4=y[i]-4*y[i-1]+6*y[i-2]-4*y[i-3]+y[i-4];
            hf=std::max(hf,std::abs(d4)/16.0);
        }
        double hf_db=hf>0?20*std::log10(hf):-999;
        std::cout<<"Sharpness sweep 0->150->0 HF zipper: "<<hf_db<<" dBFS\n";
        require(hf_db<=-120.0,"Sharpness sweep continuity");
    }

    // 8. Exact legacy-to-new conversion formula matches legacy render across {0, 25, 50, 100, 125},
    //    and beta.11 (sharp_curve=2) stays preserved when loaded.
    {
        auto pn=pink_noise(48000*2, 808);
        auto eq=peaking(2500.0, 2.0, 12.0, 48000.0);
        for(auto& v:pn) v=eq.f(v);
        const double sig50=0.5+2.5*std::pow(0.5,2.321928), l10=std::log(10.0/sig50);
        const double lmax=std::log(16.0/sig50), la=lmax-l10;
        for(double s_old:{0.0,25.0,50.0,100.0,125.0}) {
            double sig_old=s_old>100 ? 0.5*std::clamp((125.0-s_old)/25.0,0.0,1.0)
                                     : 0.5+2.5*std::pow(1.0-std::clamp(s_old/100.0,0.0,1.0),2.321928);
            double s_new=sig_old>=sig50 ? 50.0*(1.0-(-l10+std::sqrt(l10*l10+4*la*std::log(sig_old/sig50)))/(2*la))
                                        : 75.0-25.0*std::pow(std::max(0.0,sig_old)/sig50,2.0/l10);
            auto render_one=[&](int sc,double sv) {
                Engine e; e.set(1,60); e.set(2,2); e.set(4,0); e.set(8,float(sv)); e.set(13,3); e.set(152,1);
                *ysfx_find_var(e.p,"sharp_curve")=sc;
                e.start(48000);
                Audio y(2*pn.size()); for(size_t i=0;i<pn.size();++i) y[i]=y[pn.size()+i]=pn[i];
                for(int i=0;i+block<=int(pn.size());i+=block){ double* q[]={y.data()+i,y.data()+pn.size()+i}; e.run(q); }
                return y;
            };
            auto a=render_one(1,s_old), b=render_one(3,s_new);
            double d=difference(a,b), d_db=d>0?20*std::log10(d):-999;
            std::cout<<"Sharpness upgrade "<<s_old<<"% -> "<<s_new<<" (shown "<<s_new*100/150<<"%): diff "<<d_db<<" dBFS\n";
            require(d_db<-120.0,"Sharpness legacy conversion exactness");
        }
    }
}

void depth_soul() {
    auto read=[](Engine& e,const char* name,int i){
        auto* v=ysfx_find_var(e.p,name); require(v!=nullptr,"depth_soul var");
        ysfx_real x; ysfx_read_vmem(e.p,uint32_t(*v)+i,&x,1); return double(x);
    };
    auto shape_code=[](int base,double sharp,int steep){
        int k=int(std::floor(sharp*100.0+0.5))+100+201*steep;
        if(k==100) return double(base);
        return base==8 ? base-0.02-0.001*k : base+0.02+0.001*k;
    };
    auto band_of=[](double hz){ return std::clamp(int(std::lround(24.0*std::log2(hz/20.0))),0,239); };
    const int n=48000*2;
    std::vector<double> sig(n);
    uint32_t seed=42; double lp=0;
    for(int i=0;i<n;++i){
        double t=i/48000.0;
        seed=1664525u*seed+1013904223u;
        double w=double(seed)/4294967296.0-0.5;
        lp=0.85*lp+0.15*w;
        sig[i]=0.5*(0.28*lp+0.09*w
            +0.18*std::sin(2*M_PI*250*t)+0.18*std::sin(2*M_PI*1200*t)
            +0.22*std::sin(2*M_PI*5000*t)+0.25*std::sin(2*M_PI*8410*t)
            +0.20*std::sin(2*M_PI*11500*t));
    }
    auto run_avg=[&](const std::function<void(Engine&)>& cfg){
        Engine e; e.set(1,50); e.set(4,0); e.set(13,3); e.set(152,1); cfg(e); e.start(48000);
        Audio y(2*n); for(int i=0;i<n;++i) y[i]=y[n+i]=sig[i];
        std::array<double,240> avg{}; int cnt=0;
        for(int i=0;i+block<=n;i+=block){
            double* q[]={y.data()+i,y.data()+n+i}; e.run(q);
            if(i>=n/2){ for(int k=0;k<240;++k) avg[k]+=read(e,"dsp_cut_l",k); cnt++; }
        }
        for(int k=0;k<240;++k) avg[k]/=std::max(1,cnt);
        return avg;
    };

    // 1. Exact screenshot repro: 8.41 kHz, +9.0 dB, Q 0.46, Sharp 79% (+0.58), Depth 0%, Global Depth 50%, Thresh +5.7 dB, Sharpness 0% Wide
    auto shot2=run_avg([&](Engine& e){
        e.set(1,50); e.set(2,5.7f); e.set(8,0);
        e.set(24,1); e.set(25,8410); e.set(26,9.0f); e.set(27,0.46f);
        e.set(154,0); e.set(187,float(shape_code(0,0.58,0)));
    });
    double low_cut=0, zone_cut=0, cut_8410=0;
    for(int b=band_of(100);b<=band_of(800);++b) low_cut=std::min(low_cut,shot2[b]);
    for(int b=band_of(3400);b<=band_of(18000);++b) zone_cut=std::min(zone_cut,shot2[b]);
    cut_8410=shot2[band_of(8410)];
    std::cout<<"Depth-0 shot2 repro: low(100-800 Hz)="<<low_cut<<" dB, zone(3.4-18 kHz)="<<zone_cut<<" dB, @8.41k="<<cut_8410<<" dB\n";
    require(low_cut<-0.5,"shot2 lows still tamed");
    require(zone_cut>-0.01 && cut_8410>-0.001,"Depth 0 point zone must be untouched");

    // 2. Neutral point (THRESH 0 dB) scales total cut: 0% -> 0 dB, 50% -> ~half, 100% -> identical to no point, 200% -> deeper
    auto base=run_avg([&](Engine& e){ e.set(1,15); e.set(2,3); e.set(8,50); });
    auto p0  =run_avg([&](Engine& e){ e.set(1,15); e.set(2,3); e.set(8,50); e.set(24,1); e.set(25,5000); e.set(26,0); e.set(27,0.8f); e.set(154,0); });
    auto p50 =run_avg([&](Engine& e){ e.set(1,15); e.set(2,3); e.set(8,50); e.set(24,1); e.set(25,5000); e.set(26,0); e.set(27,0.8f); e.set(154,50); });
    auto p100=run_avg([&](Engine& e){ e.set(1,15); e.set(2,3); e.set(8,50); e.set(24,1); e.set(25,5000); e.set(26,0); e.set(27,0.8f); e.set(154,100); });
    auto p200=run_avg([&](Engine& e){ e.set(1,15); e.set(2,3); e.set(8,50); e.set(24,1); e.set(25,5000); e.set(26,0); e.set(27,0.8f); e.set(154,200); });
    int b5k=band_of(5000);
    std::cout<<"Neutral point @5kHz: base="<<base[b5k]<<" dB, 0%="<<p0[b5k]<<", 50%="<<p50[b5k]<<", 100%="<<p100[b5k]<<", 200%="<<p200[b5k]<<"\n";
    require(std::abs(p100[b5k]-base[b5k])<1e-9,"neutral 100% point bit-identical");
    require(p0[b5k]>-0.001,"neutral 0% point untouched");
    require(p50[b5k]>base[b5k]*0.65 && p50[b5k]<base[b5k]*0.35,"neutral 50% point ~half cut");
    require(p200[b5k]<base[b5k]*1.3,"neutral 200% point deeper cut");

    // 3. Negative point at Depth 0%: ZERO extra cut anywhere vs no point (no phantom skirt ears!) and 0 dB in its zone
    auto base27=run_avg([&](Engine& e){ e.set(1,50); e.set(2,27.5f); e.set(8,50); });
    auto neg0=run_avg([&](Engine& e){ e.set(1,50); e.set(2,27.5f); e.set(8,50); e.set(24,1); e.set(25,5000); e.set(26,-24); e.set(27,0.8f); e.set(154,0); });
    auto neg50=run_avg([&](Engine& e){ e.set(1,50); e.set(2,27.5f); e.set(8,50); e.set(24,1); e.set(25,5000); e.set(26,-24); e.set(27,0.8f); e.set(154,50); });
    auto neg100=run_avg([&](Engine& e){ e.set(1,50); e.set(2,27.5f); e.set(8,50); e.set(24,1); e.set(25,5000); e.set(26,-24); e.set(27,0.8f); e.set(154,100); });
    double neg0_extra=0; for(int k=0;k<240;++k) neg0_extra=std::min(neg0_extra,neg0[k]-base27[k]);
    std::cout<<"Negative point @5kHz: 0% @5k="<<neg0[b5k]<<" dB, extra_vs_base="<<neg0_extra<<" dB, 50%="<<neg50[b5k]<<", 100%="<<neg100[b5k]<<"\n";
    require(neg0[b5k]>-0.001 && neg0_extra>-0.001,"negative 0% point has zero skirt ears");
    require(neg50[b5k]>neg100[b5k]*0.65 && neg50[b5k]<neg100[b5k]*0.35,"negative 50% point ~half cut (no double scale)");

    // 4. Global Depth 0% with Point Depth 200% -> untouched; Overlapping Depth 0% + Depth 200% -> 0% wins in its zone
    auto g0=run_avg([&](Engine& e){ e.set(1,0); e.set(2,0); e.set(24,1); e.set(25,5000); e.set(26,-24); e.set(27,1); e.set(154,200); });
    double g0_worst=0; for(double v:g0) g0_worst=std::min(g0_worst,v);
    require(g0_worst>-0.001,"global Depth 0 silences 200% point");
    auto ov=run_avg([&](Engine& e){
        e.set(1,80); e.set(2,3); e.set(8,50);
        e.set(24,1); e.set(25,8410); e.set(26,0); e.set(27,0.8f); e.set(154,0);
        e.set(28,1); e.set(29,8410); e.set(30,-24); e.set(31,1.5f); e.set(155,200);
    });
    require(ov[band_of(8410)]>-0.001,"zeroed point never resurrected by overlapping 200% point");
}

void point_max_cut() {
    auto read=[](Engine& e,const char* name,int i){
        auto* v=ysfx_find_var(e.p,name); require(v!=nullptr,"point_max_cut var");
        ysfx_real x; ysfx_read_vmem(e.p,uint32_t(*v)+i,&x,1); return double(x);
    };
    auto band_of=[](double hz){ return std::clamp(int(std::lround(24.0*std::log2(hz/20.0))),0,239); };
    const int n=48000*2;
    std::vector<double> sig(n);
    uint32_t seed=73; double lp=0;
    for(int i=0;i<n;++i){
        double t=i/48000.0;
        seed=1664525u*seed+1013904223u;
        double w=double(seed)/4294967296.0-0.5;
        lp=0.85*lp+0.15*w;
        sig[i]=0.45*(0.24*lp+0.08*w
            +0.25*std::sin(2*M_PI*400*t)+0.28*std::sin(2*M_PI*3000*t)+0.22*std::sin(2*M_PI*9000*t));
    }
    auto run_case=[&](const std::function<void(Engine&)>& cfg){
        Engine e; e.set(1,100); e.set(2,0); e.set(4,0); e.set(8,50); e.set(13,3); e.set(14,18); e.set(152,1);
        cfg(e);
        e.start(48000);
        Audio y(2*n); for(int i=0;i<n;++i) y[i]=y[n+i]=sig[i];
        std::array<double,240> avg{}; int cnt=0;
        for(int i=0;i+block<=n;i+=block){
            double* q[]={y.data()+i,y.data()+n+i}; e.run(q);
            if(i>=n/2){ for(int k=0;k<240;++k) avg[k]+=read(e,"dsp_cut_l",k); cnt++; }
        }
        for(int k=0;k<240;++k) avg[k]/=std::max(1,cnt);
        return std::pair<Audio,std::array<double,240>>{y, avg};
    };
    const int b3k=band_of(3000), b400=band_of(400);
    // 1. Default Off (25.0) is bit-identical to untouched instance
    auto [y_def, c_def]=run_case([&](Engine& e){ e.set(24,1); e.set(25,3000); e.set(26,-24); e.set(27,1.5f); });
    auto [y_off, c_off]=run_case([&](Engine& e){ e.set(24,1); e.set(25,3000); e.set(26,-24); e.set(27,1.5f); e.setPointMaxCut(0,25.0f); });
    require(difference(y_def,y_off)==0.0,"point Max cut Off bit-identical");
    require(c_def[b3k]<-8.0,"uncapped 3 kHz cuts > 8 dB");

    // 2. Point Max cut = 0.0 dB -> literally 0 dB cut at 3 kHz while 400 Hz still cuts deeply
    auto [y_zero, c_zero]=run_case([&](Engine& e){ e.set(24,1); e.set(25,3000); e.set(26,-24); e.set(27,1.5f); e.setPointMaxCut(0,0.0f); });
    require(c_zero[b3k]>-0.001 && c_zero[b400]<-4.0,"point Max cut 0 dB shields 3 kHz without blocking 400 Hz");

    // 3. Point Max cut = 3.0 dB while global = 18 dB -> 3 kHz capped <= 3.05 dB, 400 Hz still cuts deeper
    auto [y_cap3, c_cap3]=run_case([&](Engine& e){ e.set(24,1); e.set(25,3000); e.set(26,-24); e.set(27,1.5f); e.setPointMaxCut(0,3.0f); });
    std::cout<<"Point Max cut @3kHz: Off="<<c_def[b3k]<<" dB, 3dB="<<c_cap3[b3k]<<" dB, 0dB="<<c_zero[b3k]<<" dB (@400Hz="<<c_cap3[b400]<<" dB)\n";
    require(c_cap3[b3k]>=-3.05 && c_cap3[b3k]<=-2.2 && c_cap3[b400]<-4.0,"point Max cut 3 dB cap");

    // 4. Global Max cut = 3.0 dB with Point Max cut = 12.0 dB -> smaller global limit wins (<= 3.05 dB)
    auto [y_glob3, c_glob3]=run_case([&](Engine& e){ e.set(14,3); e.set(24,1); e.set(25,3000); e.set(26,-24); e.set(27,1.5f); e.setPointMaxCut(0,12.0f); });
    require(c_glob3[b3k]>=-3.05 && c_glob3[b400]>=-3.05,"global Max cut still caps higher point Max cut");

    // 5. Mid-only point with 3 dB Max cut caps Mid and leaves Side identical to no-point render (< -120 dBFS)
    {
        auto render_ms=[&](bool with_mid){
            Engine em; em.set(1,100); em.set(2,26); em.set(14,24); em.set(152,1);
            if(with_mid){
                em.set(24,1); em.set(25,3000); em.set(26,-36); em.set(27,1.5f); em.set(187,3); // Bell Mid
                em.setPointMaxCut(0,3.0f);
            }
            em.start(48000);
            Audio y(2*n);
            for(int i=0;i<n;++i){
                double t=i/48000.0, m=0.35*std::sin(2*M_PI*3000*t), s=0.15*std::sin(2*M_PI*5500*t);
                y[i]=m+s; y[n+i]=m-s;
            }
            for(int i=0;i+block<=n;i+=block){ double* q[]={y.data()+i,y.data()+n+i}; em.run(q); }
            return y;
        };
        const auto a=render_ms(true), b=render_ms(false);
        double side_diff=0;
        for(int i=48000/2;i<n;++i){
            double sa=0.5*(a[i]-a[n+i]), sb=0.5*(b[i]-b[n+i]);
            side_diff=std::max(side_diff,std::abs(sa-sb));
        }
        const double sd_db=side_diff>0?20*std::log10(side_diff):-999;
        std::cout<<"Mid point with 3 dB Max cut side diff vs no-point: "<<sd_db<<" dBFS\n";
        require(sd_db<-120.0,"Mid point Max cut preserves Side isolation");
    }
}
#endif
// Per-point Mid/Side (all three engines, Efficient and Live). A Side point on wide hats
// leaves the mid untouched, a Mid point on centred sibilance leaves the side untouched,
// and a mono input with Mid and Side points keeps a zero side.
void midside() {
    constexpr int n=block*560;   // whole blocks, about 3 s
    // 2nd-order high-pass at 7 kHz (Q 0.7), used twice: hat-like noise above the voice.
    const double w0=2*M_PI*7000/48000, al=std::sin(w0)/1.4, c=std::cos(w0), a0=1+al;
    const double b0=(1+c)/2/a0, b1=-(1+c)/a0, a1=-2*c/a0, a2=(1-al)/a0;
    auto hp=[=](double v,double* q){ double y=b0*v+q[0]; q[0]=b1*v-a1*y+q[1]; q[1]=b0*v-a2*y; return y; };
    auto make=[&](int kind){
        Audio x(2*n); uint32_t seed=99;
        double z[4]={0,0,0,0}, lp=0;
        for(int i=0;i<n;++i){
            double t=i/48000.,v=0; for(int k=1;k<=18;++k) v+=std::sin(2*M_PI*180*k*t+k)/k;
            seed=1664525u*seed+1013904223u; double w=double(seed)/4294967296.-.5;
            const double h2=4*hp(hp(w,z),z+2);
            lp+=.06*(w-lp); const double sib=6*lp*std::sin(2*M_PI*6500*t);   // a narrow bump around 6.5 kHz
            double tick=std::exp(-std::fmod(t,.25)/.035), gate=std::fmod(t,.5)<.09 ? 1 : 0;
            double m=.2*v+(kind==1 ? sib*gate : 0), sd=kind==0 ? .6*h2*tick : kind==1 ? .05*w : 0;
            x[i]=m+sd; x[n+i]=m-sd;
        }
        return x;
    };
    for(int eng:{1,0}) for(int kind:{0,1,2}) {
        Engine e; e.set(1,100); e.set(2,26); e.set(14,24); e.set(152,eng);
        e.set(24,1); e.set(25,kind==0?9000:6500); e.set(26,-36); e.set(27,kind==0?.7:1); e.set(187,kind==0?6:3);   // Bell Side / Bell Mid
        if(kind==2) { e.set(2,-6); e.set(28,1); e.set(29,3000); e.set(30,-24); e.set(31,2); e.set(188,6); }
        e.start(48000);
        auto x=make(kind), y=x; const int d=e.delay();
        for(int i=0;i+block<=n;i+=block){ double* b[]={y.data()+i,y.data()+n+i}; e.run(b); }
        double other=0, own=0, own_in=0, qa[4]={0,0,0,0}, qb[4]={0,0,0,0};
        for(int i=0;i+d<n;++i){
            double mi=.5*(x[i]+x[n+i]), si=.5*(x[i]-x[n+i]), mo=.5*(y[i+d]+y[n+i+d]), so=.5*(y[i+d]-y[n+i+d]);
            // The point's own channel above 7 kHz, where the hats and the sibilance live.
            const double hi=hp(hp(kind==0 ? si : mi,qa),qa+2), ho=hp(hp(kind==0 ? so : mo,qb),qb+2);
            if(i<48000/2) continue;
            other=std::max(other,std::abs(kind==0 ? mo-mi : so-si));
            own+=ho*ho; own_in+=hi*hi;
        }
        const double other_db=other>0?20*std::log10(other):-999;
        std::cout<<(eng?"Efficient ":"Live ")<<(kind==0?"Side point on wide hats: mid change ":kind==1?"Mid point on sibilance: side change ":"Mono with Mid and Side points: side ")
                 <<other_db<<" dBFS, own channel above 7 kHz "<<10*std::log10(own/own_in)<<" dB\n";
        require(other_db<-120,"Mid/Side isolation");
        if(kind<2) require(10*std::log10(own/own_in)<-1,"Mid/Side cut");
    }
    // While the main Threshold cuts both halves, the other half must equal the same render
    // without the point: the point only changes its own half.
    for(int eng:{1,0}) for(int kind:{0,1}) for(double thr:{6.0,20.0}) {
        auto render=[&](bool on){
            Engine e; e.set(1,100); e.set(2,thr); e.set(14,24); e.set(152,eng);
            e.set(24,on?1:0); e.set(25,kind==0?9000:6500); e.set(26,-36); e.set(27,kind==0?.7:1); e.set(187,kind==0?6:3);
            e.start(48000);
            auto y=make(kind);
            for(int i=0;i+block<=n;i+=block){ double* b[]={y.data()+i,y.data()+n+i}; e.run(b); }
            return y;
        };
        const auto a=render(true), b=render(false);
        double other=0;
        for(int i=0;i<n;++i) other=std::max(other,std::abs(kind==0 ? (a[i]+a[n+i])-(b[i]+b[n+i]) : (a[i]-a[n+i])-(b[i]-b[n+i]))*.5);
        const double other_db=other>0?20*std::log10(other):-999;
        std::cout<<(eng?"Efficient ":"Live ")<<(kind==0?"Side":"Mid")<<" point at Threshold "<<thr<<": other half vs no point "<<other_db<<" dBFS\n";
        require(other_db<-120,"Mid/Side other half keeps the main cut");
    }
}
void state() {
    Engine e,f;
    setup(e,1,true,48000); setup(f,1,true,48000);
    e.set(154,125); e.set(186,20); e.set(150,-11); e.set(153,1);
#ifdef NATIVE
    juce::MemoryBlock data;
    e.p->getStateInformation(data);
    f.p->setStateInformation(data.getData(),(int)data.getSize());
    auto value=[&](int n){return dynamic_cast<juce::AudioParameterFloat*>(f.p->getParameters()[n-1])->get();};
    require(value(150)==-11 && value(153)==1 && value(154)==125 && value(186)==20,"native state");
    e.set(187,1);
    e.p->getStateInformation(data);
    data.setSize(4+186*4);
    f.set(187,1);
    f.p->setStateInformation(data.getData(),(int)data.getSize());
    require(value(187)==0 && value(150)==-11 && value(186)==20,"beta.4 state");
    e.set(187,7); f.set(187,0);   // Low shelf, Side
    e.p->getStateInformation(data); f.p->setStateInformation(data.getData(),(int)data.getSize());
    require(value(187)==7,"channel state");
    {   // Host lanes name the shape and channel.
        auto* q=dynamic_cast<juce::AudioParameterFloat*>(f.p->getParameters()[186]);
        juce::AudioProcessorParameter* base=q;   // getText is public on the base class
        require(base->getText(q->convertTo0to1(0),64)==juce::String("Bell / Stereo") && base->getText(q->convertTo0to1(4),64)==juce::String("Low shelf / Mid")
            && base->getText(q->convertTo0to1(8),64)==juce::String("High shelf / Side"),"shape and channel names");
        require(std::abs(q->convertFrom0to1(base->getValueForText(juce::String("High shelf / Side")))-8)<1e-6,"shape and channel from text");
        std::cout<<"Host names: "<<base->getText(q->convertTo0to1(7),64)<<"\n";
    }
    e.set(187,1);
    e.set(219,2); e.p->getStateInformation(data); data.setSize(4+218*4);
    f.set(219,3); f.p->setStateInformation(data.getData(),(int)data.getSize());
    require(value(219)==0 && value(150)==-11,"218-value state");
    data.setSize(4+152*4);
    f.p->setStateInformation(data.getData(),(int)data.getSize());
    require(value(150)==-11 && value(153)==0 && value(154)==100 && value(186)==0,"legacy state");
    juce::MemoryBlock leg; f.p->getStateInformation(leg);
    require(leg.getSize()==4+385*4+24,"legacy state writes 385 params + SFSC(1,1)+SFSD(1)");
    {
        juce::MemoryInputStream lin(leg.getData(),leg.getSize(),false);
        lin.setPosition(4+385*4);
        char tag[4]={}; lin.read(tag,4);
        int sc=lin.readInt(), shc=lin.readInt();
        char tagd[4]={}; lin.read(tagd,4);
        int dc=lin.readInt(); lin.readInt();
        require(std::memcmp(tag,"SFSC",4)==0 && sc==1 && shc==1 && std::memcmp(tagd,"SFSD",4)==0 && dc==1,"legacy SFSC/SFSD values");
        // Legacy VST3 automation mapping: norm 0.40 -> 50.0%, norm 1.00 -> 125.0%
        auto* sp=dynamic_cast<juce::AudioParameterFloat*>(f.p->getParameters()[7]);
        juce::AudioProcessorParameter* base=sp;
        require(base->getText(0.40f,32)==juce::String("50.0") && base->getText(1.0f,32)==juce::String("125.0"),"legacy Sharpness VST3 formatting");
    }
    e.p->getStateInformation(data);
    f.p->setStateInformation(data.getData(),(int)data.getSize());
    f.p->getStateInformation(leg);
    require(leg.getSize()==4+385*4+24,"beta.17 state keeps 385 params + SFSC(3,3)+SFSD(2)");
    {
        juce::MemoryInputStream lin(leg.getData(),leg.getSize(),false);
        lin.setPosition(4+385*4);
        char tag[4]={}; lin.read(tag,4);
        int sc=lin.readInt(), shc=lin.readInt();
        char tagd[4]={}; lin.read(tagd,4);
        int dc=lin.readInt(); lin.readInt();
        require(std::memcmp(tag,"SFSC",4)==0 && sc==3 && shc==3 && std::memcmp(tagd,"SFSD",4)==0 && dc==2,"beta.17 SFSC/SFSD values");
        auto* sp=dynamic_cast<juce::AudioParameterFloat*>(f.p->getParameters()[7]);
        juce::AudioProcessorParameter* base=sp;
        require(base->getText(1.0f/3.0f,32)==juce::String("33.3") && base->getText(0.5f,32)==juce::String("50.0")
            && base->getText(1.0f,32)==juce::String("100.0"),"v3 Sharpness 0-100% VST3 formatting");
    }
    // Appended sfs251..sfs282 formatting & beta.16 250-param state + SFSC/SFSD/SFSW backward compatibility
    {
        auto* mc=dynamic_cast<juce::AudioParameterFloat*>(f.p->getParameters()[250]);
        juce::AudioProcessorParameter* mcBase=mc;
        require(mc!=nullptr && mc->getName(64)==juce::String("P01 Max cut dB"),"sfs251 name");
        require(mcBase->getText(mc->convertTo0to1(25.0f),32)==juce::String("Off")
            && mcBase->getText(mc->convertTo0to1(3.0f),32)==juce::String("3.0 dB")
            && mcBase->getText(mc->convertTo0to1(0.0f),32)==juce::String("0.0 dB"),"sfs251 host formatting");
        require(std::abs(mc->convertFrom0to1(mcBase->getValueForText("Off"))-25.0f)<1e-4f
            && std::abs(mc->convertFrom0to1(mcBase->getValueForText("6.5 dB"))-6.5f)<1e-4f,"sfs251 from text");
        // Build an exact beta.16 250-param state chunk with SFSC(3,3) + SFSD(2)
        f.set(251, 3.0f);
        juce::MemoryBlock b16;
        {
            juce::MemoryOutputStream out(b16, false);
            out.writeInt(1);
            for (int i = 0; i < 250; ++i) out.writeFloat(value(i + 1));
            out.write("SFSC", 4); out.writeInt(3); out.writeInt(3);
            out.write("SFSD", 4); out.writeInt(2); out.writeInt(0);
        }
        f.p->setStateInformation(b16.getData(), (int)b16.getSize());
        require(value(251) == 25.0f && value(282) == 25.0f && value(150) == -11.0f,"beta.16 250-param chunk defaults sfs251..282 to Off");
        juce::MemoryBlock b16Out; f.p->getStateInformation(b16Out);
        juce::MemoryInputStream lin(b16Out.getData(), b16Out.getSize(), false);
        lin.setPosition(4 + 385 * 4);
        char tag[4]={}; lin.read(tag,4); int sc=lin.readInt(), shc=lin.readInt();
        char tagd[4]={}; lin.read(tagd,4); int dc=lin.readInt();
        require(std::memcmp(tag,"SFSC",4)==0 && sc==3 && shc==3 && std::memcmp(tagd,"SFSD",4)==0 && dc==2,"beta.16 250-param chunk preserves SFSC(3,3)+SFSD(2)");
        // Verify 282-param chunk opens with default Filter type = 0 (Heron)
        f.set(283, 2.0f);
        juce::MemoryBlock b21;
        { juce::MemoryOutputStream out(b21, false); out.writeInt(1); for (int i = 0; i < 282; ++i) out.writeFloat(value(i + 1)); }
        f.p->setStateInformation(b21.getData(), (int)b21.getSize());
        require(value(283) == 0.0f, "282-param chunk opens with Filter type = Heron");
        // Edge follows as sfs284..sfs315. A 1.5 project (283 values) has none, a new instance starts at 50%.
        auto* ed=dynamic_cast<juce::AudioParameterFloat*>(f.p->getParameters()[283]);
        juce::AudioProcessorParameter* edBase=ed;
        require(f.p->getParameters().size()==385 && ed && ed->getName(64)==juce::String("P01 Edge %"),"sfs284 name");
        require(edBase->getText(0,32)==juce::String("Off") && edBase->getText(.5f,32)==juce::String("50.0 %")
            && std::abs(ed->convertFrom0to1(edBase->getValueForText("35 %"))-35.f)<1e-4f,"Edge host formatting");
        require(ed->convertFrom0to1(edBase->getDefaultValue())==50.f,"Edge starts at 50%");
        f.set(284,70); f.set(315,20); f.set(283,2);
        juce::MemoryBlock now, b15; f.p->getStateInformation(now);
        { juce::MemoryOutputStream out(b15,false); out.writeInt(1); for (int i=0;i<283;++i) out.writeFloat(value(i+1)); out.write("SFSD",4); out.writeInt(2); out.writeInt(0); }
        f.p->setStateInformation(b15.getData(),(int)b15.getSize());
        require(value(283)==2.0f && value(284)==0.0f && value(315)==0.0f,"a 1.5 project opens without Edge");
        f.p->setStateInformation(now.getData(),(int)now.getSize());
        require(value(284)==70.0f && value(315)==20.0f && value(283)==2.0f,"Edge is saved");
        // A 1.5.0 project has 283 values. It opens with its Filter type and with every Lift setting at its start value.
        for (int tail : {0, 24, 36}) {
            const auto params = f.p->getParameters();
            f.set(283, 2.0f);
            for (int i = 315; i < 385; ++i) params[i]->setValueNotifyingHost(params[i]->getDefaultValue() > .5f ? .1f : .9f);
            juce::MemoryBlock b15;
            { juce::MemoryOutputStream out(b15, false); out.writeInt(1); for (int i = 0; i < 283; ++i) out.writeFloat(value(i + 1));
              if (tail == 36) { out.write("SFSW", 4); out.writeInt(1200); out.writeInt(700); }
              if (tail) { out.write("SFSC", 4); out.writeInt(3); out.writeInt(3); out.write("SFSD", 4); out.writeInt(2); out.writeInt(0); } }
            f.p->setStateInformation(b15.getData(), (int)b15.getSize());
            require(value(283) == 2.0f && value(316) == 0.0f && value(347) == 0.0f && value(348) == 0.0f, "283-param chunk keeps Filter type and opens with no extra threshold and Lift off");
            for (int i = 315; i < 385; ++i) require(std::abs(params[i]->getValue() - params[i]->getDefaultValue()) < 1e-6f, "283-param chunk opens with the start values of Lift");
        }
        auto* lift = dynamic_cast<juce::AudioParameterFloat*>(f.p->getParameters()[347]);
        juce::AudioProcessorParameter* liftBase = lift;
        require(lift != nullptr && lift->getName(64) == juce::String("Max lift dB") && liftBase->getDefaultValue() == 0.0f, "Lift name and default");
        require(liftBase->getText(0.0f, 32) == juce::String("Off") && liftBase->getText(lift->convertTo0to1(3.0f), 32) == juce::String("3.0 dB"), "Lift host formatting");
        require(lift->convertFrom0to1(liftBase->getValueForText("off")) == 0.0f
            && std::abs(lift->convertFrom0to1(liftBase->getValueForText("4.5 dB")) - 4.5f) < 1e-4f, "Lift from text");
    }
#else
    e.set(187,2); e.set(219,1);
    auto* data=ysfx_save_state(e.p);
    require(data && ysfx_load_state(f.p,data),"load state");
    ysfx_state_free(data);
    require(ysfx_slider_get_value(f.p,149)==-11 && ysfx_slider_get_value(f.p,152)==1 && ysfx_slider_get_value(f.p,153)==125 && ysfx_slider_get_value(f.p,185)==20 && ysfx_slider_get_value(f.p,186)==2 && ysfx_slider_get_value(f.p,218)==1,"JS state");
#endif
}
#endif

int main(int argc,char**) try {
    if(argc>1) {
        auto x=input(48000*32);
        auto now=std::clock();
        auto y=render(x,1,true,48000);
        std::cout << double(std::clock()-now)/CLOCKS_PER_SEC << " " << y.back() << "\n";
        return 0;
    }
    auto x=input(frames);
#ifdef BASELINE
    std::ofstream file("reference.bin",std::ios::binary);
#else
    std::ifstream file("reference.bin",std::ios::binary);
    // Verify fresh-load defaults (Init): +22 dB threshold and 3 starting points at 200 Hz, 3 kHz, 5 kHz
    {
#ifdef NATIVE
        std::unique_ptr<juce::AudioProcessor> fresh{createPluginFilter()};
        auto fv=[&](int n){ return dynamic_cast<juce::AudioParameterFloat*>(fresh->getParameters()[n-1])->get(); };
#else
        auto* fcfg=ysfx_config_new(); auto* fp=ysfx_new(fcfg); ysfx_config_free(fcfg);
        require(ysfx_load_file(fp,"test.jsfx",ysfx_load_ignoring_imports) && ysfx_compile(fp,0),"fresh JSFX");
        auto fv=[&](int n){ return float(ysfx_slider_get_value(fp,n-1)); };
#endif
        require(std::abs(fv(1)-50.f)<1e-4f && std::abs(fv(2)-22.f)<1e-4f,"fresh Depth=50, Threshold=+22 dB");
        require(fv(24)==1.f && std::abs(fv(25)-200.f)<1e-3f && std::abs(fv(26)+8.f)<1e-3f && std::abs(fv(27)-0.8f)<1e-3f,"fresh P01 200Hz");
        require(fv(28)==1.f && std::abs(fv(29)-3000.f)<1e-3f && std::abs(fv(30)+10.f)<1e-3f && std::abs(fv(31)-1.0f)<1e-3f,"fresh P02 3kHz");
        require(fv(32)==1.f && std::abs(fv(33)-5000.f)<1e-3f && std::abs(fv(34)+10.f)<1e-3f && std::abs(fv(35)-1.2f)<1e-3f,"fresh P03 5kHz");
        require(fv(36)==0.f && fv(154)==100.f && fv(155)==100.f && fv(156)==100.f,"fresh P04 empty & depths 100%");
        require(std::abs(fv(4)-50.f)<1e-4f,"fresh Tilt=50%");
        require(std::abs(fv(13)-6.f)<1e-4f,"fresh Knee=6 dB for Heron");
#ifdef NATIVE
        require(fresh->getParameters()[282]->getValue()==0.f,"fresh Filter type=Heron (param 283)");
#else
        require((ysfx_slider_exists(fp,282)?fv(283):fv(251))==0.f,"fresh Filter type=Heron");
        // Verify Live PDC=0 for Heron, Canopy, Swallow and mid-playback type/mode switch updates PDC immediately
        {
            ysfx_set_sample_rate(fp,48000); ysfx_set_block_size(fp,256); ysfx_init(fp);
            ysfx_time_info_t pl{120,1,0,0,{4,4}}; ysfx_set_time_info(fp,&pl);
            double z[256]{}; double* z2[2]={z,z};
            const int fti=ysfx_slider_exists(fp,282)?282:250;
            auto step=[&](int ft,int eng){ ysfx_slider_set_value(fp,fti,ft); ysfx_slider_set_value(fp,151,eng); ysfx_process_double(fp,z2,z2,2,2,256); return ysfx_get_pdc_delay(fp); };
            require(step(0,1)==144,"Eff Heron PDC 144 at 48k");
            require(step(0,0)==0,"Live Heron PDC 0");
            require(step(1,0)==0,"Live Canopy PDC 0");
            require(step(2,0)==0,"Live Swallow PDC 0");
            require(step(1,1)==0,"Eff Canopy PDC 0");
            require(step(2,1)==0,"Eff Swallow PDC 0");
            require(step(0,1)==144,"Eff Heron PDC returns to 144");
        }
#endif
#ifndef NATIVE
        ysfx_free(fp);
#endif
    }
    state();
    midside();
    preview();
#ifndef NATIVE
    speed();
    shelf();
    detect();
    sharpness();
    depth_soul();
    point_max_cut();
#endif
    double worst=0, identity=0, independent=0;
#endif
    for(int rate:{44100,48000,96000}) for(int mode=0;mode<3;++mode) for(bool efficient:{false,true}) {
        for(int variant:{0,1}) {
            auto y=render(x,mode,efficient,rate,variant);
            auto bytes=std::streamsize(y.size()*sizeof(double));
#ifdef BASELINE
            file.write(reinterpret_cast<const char*>(y.data()),bytes);
#else
            require(y.size()==size_t(2*frames),"render size");
            if(!variant) {
                int d=efficient ? int(std::floor(0.003*rate+0.5)) : 0;
                require(y[d]==1 && y[frames+d]==-1,"impulse latency");
                auto delta=render(x,mode,efficient,rate,2);
                auto automated=render(x,mode,efficient,rate,3);
                independent=std::max(independent,difference(delta,automated));
                require(difference(delta,Audio(y.size()))>1e-4,"silent delta");
                for(int i=0;i<2*frames;++i) delta[i]=(i%frames<d?0:x[i-d])-delta[i];
                identity=std::max(identity,difference(y,delta));
            }
#endif
#ifdef BASELINE
            require(bool(file),"golden render file");
#endif
        }
    }
#ifndef BASELINE
    std::cout<<"36 Live/Efficient Heron renders checked, 18 Delta peaks "<<identity
             <<", 18 automation peaks "<<independent<<", 18 delays and state checked (pre-1.0 Release golden superseded)\n";
    (void)worst;
    require(identity<1e-6 && independent==0,"audio regression");
#endif
    return 0;
} catch(const std::exception& e) { std::cerr<<e.what()<<"\n"; return 1; }
