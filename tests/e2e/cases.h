// SPDX-License-Identifier: GPL-3.0-or-later
// The engine wrapper, the synthetic signals and the audio case matrix shared by the end-to-end checks.
#pragma once
#include <ysfx.h>
#include <ysfx.hpp>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <functional>
#include <map>
#include <memory>
#include <random>
#include <stdexcept>
#include <string>
#include <vector>

extern "C" double* sfs_ram(ysfx_t* fx,unsigned a);
extern std::string sfs_script;   // the script the next Fx compiles (see engine.py)

using Params=std::map<int,double>;
using Events=std::map<long,Params>;   // source-sample time -> slider id (1-based) -> value

inline void require(bool ok,const std::string& m){ if(!ok) throw std::runtime_error(m); }

// Scripts stay in memory under their path, so a check can also run an edited copy.
inline std::map<std::string,std::string>& scripts(){ static std::map<std::string,std::string> all; return all; }
inline const std::string& script(const std::string& path){
  auto& s=scripts()[path];
  if(s.empty()){ std::ifstream in(path,std::ios::binary); s.assign(std::istreambuf_iterator<char>(in),{}); require(!s.empty(),"cannot read "+path); }
  return s; }

struct Fx {
  ysfx_t* p;
  explicit Fx(const std::string& path){
    sfs_script=script(path);
    auto* cfg=ysfx_config_new(); p=ysfx_new(cfg); ysfx_config_free(cfg);
    require(ysfx_load_file(p,path.c_str(),ysfx_load_ignoring_imports) && ysfx_compile(p,0),"JSFX compile "+path);
  }
  ~Fx(){ ysfx_free(p); }
  Fx(const Fx&)=delete; Fx& operator=(const Fx&)=delete;
  // Keys 2001-2032 set a point's Edge in percent: a parameter in the plug-in, saved state in the JSFX.
  // Keys 3001-3032 lower a point's Threshold by up to 24 dB more, the same way.
  // Keys 1001-1032 set a point channel (0 Stereo, 1 Mid, 2 Side), packed into its Shape slider.
  // Keys 1100-1137 are the 38 Lift settings in the order of lift_v: parameters 348-385 of the VST3 and CLAP.
  // The JSFX has the first five as sliders 252-256 and the rest in its memory.
  std::map<int,double> later,later_points;
  void point_state(int id,int slider,const char* name,double scale,double v){
    const int j=(id-1)%1000;
    if(ysfx_slider_exists(p,slider+j)) ysfx_slider_set_value(p,slider+j,v);
    else if(auto* a=var(name); a && *a>0) write(name,j,v*scale);
    else later_points[id]=v;   // before @init
  }
  void lift(int k,double v){
    if(ysfx_slider_exists(p,347)) ysfx_slider_set_value(p,347+k,v);
    else if(k<5) ysfx_slider_set_value(p,251+k,v);
    else if(auto* a=var("lift_v"); a && *a>0) *sfs_ram(p,(unsigned)*a+k)=v;
    else later[k]=v;   // before @init
  }
  void set(int id,double v){
    if(id>3000){ point_state(id,315,"pt_thr_ext",1,v); return; }
    if(id>2000){ point_state(id,283,"pt_edge",.01,v); return; }
    if(id>=1100 && id<=1137){ lift(id-1100,v); return; }
    if(id>1000){ int j=id-1001; double sh=std::fmod(std::floor(ysfx_slider_get_value(p,186+j)+.5),3.0); ysfx_slider_set_value(p,186+j,sh+3*v); return; }
    ysfx_slider_set_value(p,id-1,v); }
  void start(int rate,int block){ ysfx_set_sample_rate(p,rate); ysfx_set_block_size(p,block); ysfx_init(p); auto l=std::move(later); later.clear(); for(auto [k,v]:l) lift(k,v); auto m=std::move(later_points); later_points.clear(); for(auto [k,v]:m) set(k,v); }
  void run(double** b,int nch,int n){ ysfx_process_double(p,b,b,nch,nch,n); }
  int delay(){ return (int)ysfx_get_pdc_delay(p); }
  double* var(const char* name){ return ysfx_find_var(p,name); }
  double* mem(const char* name,int i=0){ auto* a=var(name); require(a,name); int n=0; auto* q=NSEEL_VM_getramptr(p->vm.get(),(unsigned)*a+i,&n); require(q && n>0,name); return q; }
  void write(const char* name,int i,double v){ *mem(name,i)=v; }
  void read(const char* name,double* dst,int n){ auto* v=var(name); require(v,name); ysfx_read_vmem(p,(uint32_t)*v,dst,n); }
};

struct Signal { int ch; long n; std::vector<double> x; };   // planar
inline Signal golden_input(long n){   // tests/render.cpp input()
  Signal s{2,n,std::vector<double>(2*n)}; uint32_t seed=1234567;
  for(long i=0;i<n;++i){ seed=1664525u*seed+1013904223u; double noise=double(seed)/4294967296.-.5;
    double tone=std::sin(i*.39269908169872414)*(i%19000<9000?.46:.09);
    s.x[i]=tone+.08*noise+.11*std::sin(i*.043); s.x[n+i]=.7*tone-.04*noise+.15*std::cos(i*.071); }
  s.x[0]=1; s.x[n]=-1; return s;
}
inline Signal with_sidechain(const Signal& a,const Signal& sc){
  Signal s{4,a.n,std::vector<double>(4*a.n)};
  std::copy_n(a.x.data(),2*a.n,s.x.data()); std::copy_n(sc.x.data(),2*a.n,s.x.data()+2*a.n); return s;
}

struct Case {
  std::string name; int rate; int block; const Signal* sig; Events ev;
  std::function<void(Fx&,long)> hook;   // optional per-block hook (render.cpp scenario 3)
};

inline int hop_of(int res,int rate){ return (res==1?1024:256)*(rate>=88200?2:1); }

struct Render { std::vector<double> out, gr; int pdc=0; };

// Render one case. The output is time-aligned (PDC removed, tail flushed with zeros).
// GR: dsp_cut_l/r and dsp_last_cut_l/r read at every hop boundary that ends a block.
inline Render render(const std::string& jsfx,const Case& c,bool gr=true){
  Fx e(jsfx);
  int res=1; auto it0=c.ev.find(0);
  if(it0!=c.ev.end()){ for(auto& [id,v]:it0->second){ e.set(id,v); if(id==18) res=(int)v; } }
  e.start(c.rate,c.block);
  int pdc=e.delay(); int h=hop_of(res,c.rate);
  long n=c.sig->n, len=n+pdc; len=(len+c.block-1)/c.block*c.block;
  // beta.6: Low/High Efficient add pad_n samples after the engine. GR is read for the engine's own length.
  int pad=e.var("pad_n") ? (int)*e.var("pad_n") : 0;
  long glen=((n+pdc-pad)+c.block-1)/c.block*c.block;
  int ch=c.sig->ch;
  std::vector<double> y(ch*len,0.0);
  for(int k=0;k<ch;k++) std::copy_n(c.sig->x.data()+k*n,n,y.data()+k*len);
  Render r; r.pdc=pdc;
  std::vector<double> buf(240);
  for(long i=0;i<len;i+=c.block){
    for(auto it=c.ev.upper_bound(0);it!=c.ev.end();++it)
      if(it->first>=i && it->first<i+c.block && it->first>0) for(auto& [id,v]:it->second) e.set(id,v);
    if(c.hook) c.hook(e,i);
    double* b[4]; for(int k=0;k<ch;k++) b[k]=y.data()+k*len+i;
    e.run(b,ch,c.block);
    if(gr && i<glen && (i+c.block)%h==0) for(auto f:{"dsp_cut_l","dsp_cut_r","dsp_last_cut_l","dsp_last_cut_r"}){
      e.read(f,buf.data(),240); r.gr.insert(r.gr.end(),buf.begin(),buf.end()); }
  }
  require(e.delay()==pdc,"PDC changed during render "+c.name);
  r.out.resize(2*n);
  for(int k=0;k<2;k++) std::copy_n(y.data()+k*len+pdc,n,r.out.data()+k*n);
  return r;
}

struct Signals { Signal dense,drum,two,tone,mono,golden,dense_sc,monobreak,mono_sc,nearmono,hum50,hum60,rumble,hiss; };
// Every signal is made here, from fixed seeds. The repository holds no recordings.
inline const Signals& signals(){
  static const Signals all=[]{
    Signals s;
    const long n=147456; const double r=48000;
    std::mt19937 g(12878); std::normal_distribution<double> N(0,1); std::uniform_real_distribution<double> phase(0,6);
    auto stereo=[&](auto&& f){ Signal x{2,n,std::vector<double>(2*n)}; double peak=0;
      for(int c=0;c<2;c++) for(long i=0;i<n;i++){ const double v=f(c,i/r,i); x.x[c*n+i]=v; peak=std::max(peak,std::abs(v)); }
      for(double& v:x.x) v*=.8/peak;
      return x; };
    auto sine=[](double t,double f,double p=0){ return std::sin(2*M_PI*f*t+p); };
    std::vector<double> ph(64); for(double& v:ph) v=phase(g);
    s.dense=stereo([&](int c,double t,long){ double v=.15*N(g);
      for(int j=0;j<32;j++) v+=sine(t,120*std::pow(130.,j/31.)*(1+c*.0003),ph[c*32+j])*(.55+.45*sine(t,.5+j/15.)); return v; });
    s.drum=stereo([&](int c,double t,long i){ const double u=std::fmod(t,.25);
      return (sine(t,189+c)+.53*sine(t,371)+.36*sine(t,3000+c*2))*std::exp(-u*21)+.38*N(g)*std::exp(-u*29)+.85*(i%12000==0); });
    s.two=stereo([&](int c,double t,long){ return .05*sine(t,3000,.23*c)+sine(t,750,.1*c)+.6*N(g); });
    s.tone=stereo([&](int c,double t,long){ return sine(t,3000,c*.1)+.001*N(g); });
    s.mono=s.dense; std::copy_n(s.dense.x.data(),n,s.mono.x.data()+n);
    s.golden=golden_input(49152);
    s.dense_sc=with_sidechain(s.dense,s.drum);
    s.monobreak=s.dense;   // mono, then stereo from a mid-hop sample, then mono again
    for(long i=0;i<n;i++) if(i<70001 || i>=100003) s.monobreak.x[n+i]=s.dense.x[i];
    s.mono_sc=with_sidechain(s.mono,s.mono);
    s.nearmono=s.mono;     // right = left + 1e-7 (-140 dBFS): must not count as mono
    for(long i=0;i<n;i++) s.nearmono.x[n+i]+=1e-7*std::sin(i*.01);
    // Hum, sub rumble and hiss under a voice-like comb. The problem stops half way.
    auto problem=[&](auto&& f){ const long m=288000; Signal x{2,m,std::vector<double>(2*m)};
      for(long i=0;i<m;i++){ const double t=i/r; double v=0; for(int k=1;k<=24;k++) v+=std::sin(2*M_PI*140*k*t+k)/k;
        const double fade=t<3 ? std::min(1.,std::min(t,3-t)/.02) : 0; x.x[i]=x.x[m+i]=.1*v+fade*f(t); }
      return x; };
    auto hum=[&](double f){ return problem([&,f](double t){ const double a[]={1,.6,.45,.25,.15}; double v=0; for(int k=1;k<=5;k++) v+=a[k-1]*std::sin(2*M_PI*f*k*t+k); return .12*v; }); };
    s.hum50=hum(50); s.hum60=hum(60);
    double l1=0,l2=0,l3=0; s.rumble=problem([&](double){ l1+=.0045*(N(g)-l1); l2+=.0045*(l1-l2); l3+=.0045*(l2-l3); return 8*l3; });
    double p1=0,p2=0; s.hiss=problem([&](double){ const double w=N(g),d=w-p1,e=d-p2; p1=w; p2=d; return .015*e; });
    return s;
  }();
  return all;
}

// The hard-GR preset family cap 10 or 18.
inline Params fast_preset(double cap){ return {{1,100},{2,-9},{3,20},{4,0},{7,85},{8,100},{9,.5},{10,95},{11,0},{12,0},{13,0},{14,cap},{24,1},{25,3000},{26,-27},{27,12}}; }
inline Params bank_preset(double cap){
  Params b=fast_preset(cap);
  for(int j=0;j<32;j++){ double f=120*std::pow(15600.0/120,j/31.0); int k=24+4*j; b[k]=1;b[k+1]=f;b[k+2]=-12;b[k+3]=j%2?8:18; }
  return b;
}
inline Params merge(Params a,const Params& b){ for(auto& [k,v]:b) a[k]=v; return a; }

inline const std::vector<Case>& all_cases(){
  static const std::vector<Case> all=[]{
  auto& S=signals();
  std::vector<Case> cs;
  // 1. Repository golden matrix (tests/render.cpp): 3 rates x 3 resolutions x 2 engines x 4 scenarios, block 256.
  for(int rate:{44100,48000,96000}) for(int res=0;res<3;res++) for(int eng:{0,1}) for(int sc=0;sc<4;sc++){
    Params p{{18,(double)res},{152,(double)eng},{24,1},{25,3000},{26,-9},{27,12},{148,1},{149,600},{150,4},{151,2}};
    if(sc>=2) p[153]=1;
    Events ev{{0,p}};
    if(sc==1){ ev[8192]={{7,22},{8,95},{16,-40},{15,35}}; ev[16384]={{25,1900},{26,3},{27,2},{4,0}};
               ev[24576]={{2,-4},{9,5},{10,200},{23,1}}; ev[32768]={{23,0},{16,0},{15,100},{4,50}}; }
    Case c{"golden r"+std::to_string(rate)+" res"+std::to_string(res)+" eng"+std::to_string(eng)+" sc"+std::to_string(sc),rate,256,&S.golden,ev,{}};
    if(sc==3) c.hook=[](Fx& e,long i){ e.set(5,(i/256%5)*25); e.set(6,(i/256%7)*4-12); };
    cs.push_back(c);
  }
  // 2. Hard-GR synthetic set: 13 cases x 2 caps x 2 engines x Delta off/on, 48 kHz, block 128.
  for(double cap:{10.0,18.0}) for(int eng:{0,1}) for(int delta:{0,1}){
    Params base{{152,(double)eng},{153,(double)delta}};
    auto add=[&](std::string label,int res,Events ev,const Signal* s){
      ev[0]=merge(merge(ev[0],base),{{18,(double)res}});
      cs.push_back({"hard "+label+" cap"+std::to_string((int)cap)+" eng"+std::to_string(eng)+" d"+std::to_string(delta),48000,128,s,ev,{}});
    };
    Params fast=fast_preset(cap), slow=merge(fast,{{3,65},{9,25},{10,350}});
    add("tone narrow",1,{{0,fast}},&S.tone); add("tone wide",1,{{0,merge(slow,{{27,.6}})}},&S.tone);
    add("snare narrow",1,{{0,fast}},&S.drum); add("snare wide",1,{{0,merge(slow,{{27,.6}})}},&S.drum);
    Params bank=bank_preset(cap);
    add("dense 32",1,{{0,bank}},&S.dense);
    for(int level:{0,100,200}) add("P1 "+std::to_string(level),1,{{0,merge(fast,{{2,16},{26,-16},{27,4},{28,1},{29,750},{30,-36},{31,2},{154,(double)level}})}},&S.two);
    Events ev{{0,bank}}; int k=1;
    for(auto [th,depth]:std::vector<std::pair<double,double>>{{16,5},{2,50},{-12,100},{17,0},{-8,100},{8,40},{-7,100},{13,20},{-10,95},{7,30},{-12,100}}) ev[12288L*k++]={{1,depth},{2,th}};
    add("zero aligned",1,ev,&S.dense);
    Events pos=ev; pos[4*12288L]={{1,1},{2,17}}; add("positive sweep",1,pos,&S.dense);
    Events autom=ev; autom[4*12288L+256]=autom[4*12288L]; autom.erase(4*12288L);
    for(int res:{0,1,2}) add("automation res"+std::to_string(res),res,autom,&S.dense);
  }
  // 3. History set: 6 variants x 3 resolutions x 3 rates x 2 engines x Delta.
  const char* vn[]={"default","events","Delta","","no shelf","M/S","","clock"};
  for(int v:{0,1,2,4,5,7}) for(int res=0;res<3;res++) for(int rate:{44100,48000,96000}) for(int eng:{0,1}) for(int delta:{0,1}){
    Params p{{24,1},{25,3000},{26,-9},{27,12},{148,1},{149,600},{150,4},{151,2},{18,(double)res},{152,(double)eng},{153,(double)(delta||v==2)}};
    if(v==4) p[4]=0;
    if(v==5){ p[15]=35;p[16]=-40;p[154]=125; }
    Events ev{{0,p}};
    if(v==1||v==7){ ev[8192]={{7,22},{8,95},{16,-40},{15,35}}; ev[16384]={{25,1900},{26,3},{27,2},{4,0}};
                    ev[24576]={{2,-4},{9,5},{10,200},{23,1}}; ev[32768]={{23,0},{16,0},{15,100},{4,50}}; }
    cs.push_back({std::string("history ")+vn[v]+" res"+std::to_string(res)+" r"+std::to_string(rate)+" eng"+std::to_string(eng)+" d"+std::to_string(delta),rate,128,&S.golden,ev,{}});
  }
  // 4. Extras: options the sets above leave out, on the dense 32-point bank at cap 18.
  std::vector<std::pair<std::string,Params>> extra={
    {"lookahead20",{{186,20}}},{"lookahead5",{{186,5}}},{"unlinked50",{{15,50}}},{"unlinked0",{{15,0}}},
    {"ms-40",{{16,-40}}},{"ms+70 link0",{{16,70},{15,0}}},{"retilt100",{{4,100},{19,800},{20,60}}},
    {"mix50 out-6",{{5,50},{6,-6}}},{"knee6 sel30",{{13,6},{7,30}}},{"tilt50 trans80",{{11,50},{12,80}}},
    {"limits200-8000",{{21,200},{22,8000}}},{"depth0",{{154,0},{160,0}}},{"depth200",{{154,200},{170,200}}},
    {"sharp20",{{8,20}}},{"bypass points",{{23,1}}},{"threshold off",{{2,28}}},
  };
  for(auto& [label,p]:extra) for(int res:{0,1,2}) for(int eng:{0,1}) for(int delta:{0,1}){
    Events ev{{0,merge(merge(bank_preset(18),p),{{18,(double)res},{152,(double)eng},{153,(double)delta}})}};
    cs.push_back({"extra "+label+" res"+std::to_string(res)+" eng"+std::to_string(eng)+" d"+std::to_string(delta),48000,128,&S.dense,ev,{}});
  }
  for(int mode:{1,2}) for(int res:{0,1,2}) for(int eng:{0,1}) for(int delta:{0,1}){
    Events ev{{0,merge(bank_preset(18),{{17,(double)mode},{18,(double)res},{152,(double)eng},{153,(double)delta}})}};
    cs.push_back({"extra sidechain"+std::to_string(mode)+" res"+std::to_string(res)+" eng"+std::to_string(eng)+" d"+std::to_string(delta),48000,128,&S.dense_sc,ev,{}});
  }
  for(int link:{100,50}) for(int res:{0,1,2}) for(int eng:{0,1}) for(int delta:{0,1}){
    Events ev{{0,merge(bank_preset(18),{{15,(double)link},{18,(double)res},{152,(double)eng},{153,(double)delta}})}};
    cs.push_back({"extra dualmono link"+std::to_string(link)+" res"+std::to_string(res)+" eng"+std::to_string(eng)+" d"+std::to_string(delta),48000,128,&S.mono,ev,{}});
  }
  for(int link:{100,50}) for(int res:{0,1,2}) for(int eng:{0,1}) for(int delta:{0,1}){
    Events ev{{0,merge(bank_preset(18),{{15,(double)link},{18,(double)res},{152,(double)eng},{153,(double)delta}})}};
    cs.push_back({"extra monobreak link"+std::to_string(link)+" res"+std::to_string(res)+" eng"+std::to_string(eng)+" d"+std::to_string(delta),48000,128,&S.monobreak,ev,{}});
  }
  for(int mode:{1,2}) for(int res:{1,2}) for(int eng:{0,1}){
    Events ev{{0,merge(bank_preset(18),{{17,(double)mode},{18,(double)res},{152,(double)eng}})}};
    cs.push_back({"extra mono sidechain"+std::to_string(mode)+" res"+std::to_string(res)+" eng"+std::to_string(eng),48000,128,&S.mono_sc,ev,{}});
  }
  for(int eng:{0,1}){
    Events ev{{0,merge(bank_preset(18),{{18,1},{152,(double)eng},{186,20}})}};
    ev[60000]={{16,40}}; ev[90000]={{16,0}}; ev[110000]={{15,50}}; ev[130000]={{15,100}};
    cs.push_back({"extra mono automation eng"+std::to_string(eng),48000,128,&S.monobreak,ev,{}});
  }
  for(int res:{1,2}) for(int eng:{0,1}){
    Events ev{{0,merge(bank_preset(18),{{18,(double)res},{152,(double)eng}})}};
    cs.push_back({"extra nearmono res"+std::to_string(res)+" eng"+std::to_string(eng),48000,128,&S.nearmono,ev,{}});
  }
  // Mid-hop automation of the engine-independent controls at 44.1 and 96 kHz with lookahead.
  for(int rate:{44100,96000}) for(int eng:{0,1}){
    Events ev{{0,merge(bank_preset(18),{{18,1},{152,(double)eng},{186,10}})}};
    ev[5000]={{1,40},{2,-3}}; ev[20000]={{15,60},{16,30}}; ev[40000]={{4,80},{14,6}}; ev[70000]={{1,0}}; ev[90000]={{1,100},{15,100},{16,0}};
    cs.push_back({"extra automation r"+std::to_string(rate)+" eng"+std::to_string(eng),rate,128,&S.dense,ev,{}});
  }
  // 5. beta.5 point shapes (cases 674+): hum, sub rumble and hiss under a synthetic voice,
  //    problem present 0-3 s and absent 3-6 s. Includes a
  //    shape switch mid-render and a moving shelf.
  struct Shelf { const char* name; const Signal* sig; Params p; };
  std::vector<Shelf> shelves={
    {"hum50 low shelf",&S.hum50,{{24,1},{25,120},{26,-18},{27,2},{187,1}}},
    {"hum60 low shelf",&S.hum60,{{24,1},{25,120},{26,-18},{27,2},{187,1}}},
    {"rumble low shelf",&S.rumble,{{24,1},{25,120},{26,-24},{27,2},{187,1}}},
    {"hiss high shelf",&S.hiss,{{7,50},{24,1},{25,6000},{26,-14},{27,2},{187,2}}},
    {"hum50 bell",&S.hum50,{{24,1},{25,120},{26,-18},{27,2},{187,0}}},
    {"hum50 low shelf depth150 + bell",&S.hum50,{{24,1},{25,120},{26,-18},{27,2},{187,1},{154,150},{28,1},{29,2500},{30,-6},{31,6}}},
  };
  for(double cap:{10.0,18.0}) for(auto& sh:shelves) for(int res:{0,1,2}) for(int eng:{0,1}) for(int delta:{0,1}){
    Events ev{{0,merge(merge({{1,60},{2,12},{14,cap}},sh.p),{{18,(double)res},{152,(double)eng},{153,(double)delta}})}};
    cs.push_back({std::string("shelf ")+sh.name+" cap"+std::to_string((int)cap)+" res"+std::to_string(res)+" eng"+std::to_string(eng)+" d"+std::to_string(delta),48000,128,sh.sig,ev,{}});
  }
  for(int eng:{0,1}){
    Events ev{{0,{{1,60},{2,12},{24,1},{25,120},{26,-18},{27,2},{187,0},{18,1},{152,(double)eng}}}};
    ev[48000]={{187,1}}; ev[96000]={{25,200}}; ev[144000]={{187,2},{25,4000}}; ev[200000]={{187,0}};
    cs.push_back({"shelf automation eng"+std::to_string(eng),48000,128,&S.hum50,ev,{}});
  }
  // 5b. beta.5 Detect width and Sharpness above 100 % (all points Stereo).
  for(int res:{0,1,2}) for(int eng:{0,1}){
    Events ev{{0,merge(bank_preset(18),{{18,(double)res},{152,(double)eng},{219,2.3},{223,1},{230,4},{8,115}})}};
    ev[60011]={{219,0},{224,3}}; ev[110003]={{8,125}};
    cs.push_back({"detect res"+std::to_string(res)+" eng"+std::to_string(eng),48000,128,&S.dense,ev,{}});
  }
  // 6. beta.5 per-point Mid/Side. Bank with every third point Mid and every third Side.
  auto ms_bank=[](double cap){ Params b=bank_preset(cap); for(int j=0;j<32;j++) b[1001+j]=j%3; return b; };
  std::vector<std::pair<std::string,Params>> msx={
    {"bank",{}},{"bank lookahead20",{{186,20}}},{"bank unlinked50",{{15,50}}},{"bank global ms-40",{{16,-40}}},
    {"bank shelves",{{187,1},{191,2},{1001,1},{1005,2}}},{"bank depth mix",{{154,0},{155,150},{156,40}}},{"bank retilt",{{4,80}}},
    {"bank detect",{{219,2},{223,1.5},{227,3},{228,1},{8,120}}},
  };
  for(double cap:{10.0,18.0}) for(auto& [label,p]:msx) for(int res:{0,1,2}) for(int eng:{0,1}) for(int delta:{0,1}){
    if(cap==10.0 && label!="bank") continue;
    Events ev{{0,merge(merge(ms_bank(cap),p),{{18,(double)res},{152,(double)eng},{153,(double)delta}})}};
    cs.push_back({"ms "+label+" cap"+std::to_string((int)cap)+" res"+std::to_string(res)+" eng"+std::to_string(eng)+" d"+std::to_string(delta),48000,128,&S.dense,ev,{}});
  }
  for(int mode:{1,2}) for(int eng:{0,1}){
    Events ev{{0,merge(ms_bank(18),{{17,(double)mode},{18,1},{152,(double)eng}})}};
    cs.push_back({"ms sidechain"+std::to_string(mode)+" eng"+std::to_string(eng),48000,128,&S.dense_sc,ev,{}});
  }
  for(int rate:{44100,96000}) for(int eng:{0,1}) for(const Signal* sg:{&S.mono,&S.drum}){
    Events ev{{0,merge(ms_bank(18),{{18,1},{152,(double)eng}})}};
    cs.push_back({std::string("ms ")+(sg==&S.mono?"mono":"drum")+" r"+std::to_string(rate)+" eng"+std::to_string(eng),rate,128,sg,ev,{}});
  }
  for(int res:{0,1,2}) for(int eng:{0,1}) for(const Signal* sg:{&S.monobreak,&S.nearmono}){   // mono shortcut on and off mid-hop
    Events ev{{0,merge(ms_bank(18),{{18,(double)res},{152,(double)eng}})}};
    cs.push_back({std::string("ms ")+(sg==&S.monobreak?"monobreak":"nearmono")+" res"+std::to_string(res)+" eng"+std::to_string(eng),48000,128,sg,ev,{}});
  }
  for(int res:{0,1,2}) for(int eng:{0,1}){   // channel switching mid-hop, on and off again, one point and all
    Events ev{{0,merge(bank_preset(18),{{18,(double)res},{152,(double)eng}})}};
    ev[30037]={{1001,2}}; ev[50011]={{1002,1},{1003,2}}; ev[70003]={{1001,0}}; ev[90001]={}; for(int j=0;j<32;j++) ev[90001][1001+j]=1+(j%2);
    ev[120007]={}; for(int j=0;j<32;j++) ev[120007][1001+j]=0; ev[140003]={{23,1}}; ev[150001]={{23,0},{1007,2}};
    cs.push_back({"ms automation res"+std::to_string(res)+" eng"+std::to_string(eng),48000,128,&S.dense,ev,{}});
  }
  return cs;
  }();
  return all;
}
