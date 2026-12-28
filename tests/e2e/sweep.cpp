// SPDX-License-Identifier: GPL-3.0-or-later
// Audio sweeps on synthetic signals. Every command prints one line per case, "PASS name | numbers" or
// "FAIL name | numbers", and takes a shard so tools/gate can spread the work over the processor cores.
//   sfs_sweep identity  <baseline.jsfx> <candidate.jsfx> <shard/shards>   audio and cut bit-identical to the baseline
//   sfs_sweep steepness <script.jsfx> <native.jsfx> <shard/shards>      point falloff and channel encoding
//   sfs_sweep lift      <script.jsfx> <native.jsfx> <shard/shards>        quiet parts come up, loud parts and noise stay
//   sfs_sweep edge      <script.jsfx> <native.jsfx> <shard/shards>        shelf movement and channel encoding
//   sfs_sweep shelf     <script.jsfx> <native.jsfx> <shard/shards>        a shelf point: level, Max cut, Sharp, Edge, drawn = heard
//   sfs_sweep several   <script.jsfx> <native.jsfx> <shard/shards>        many shelves, Low to High while playing, curve = sound
//   sfs_sweep null      <script.jsfx> <native.jsfx> <shard/shards>        native kernels equal the JSFX
//   sfs_sweep isolation <fx> <shard/shards>    a Mid point leaves the side alone, a Side point the mid
//   sfs_sweep other     <fx> <shard/shards>    removing a Mid or Side point never changes the other half
//   sfs_sweep clicks    <fx> <shard/shards>    live channel, point and frequency switching on extreme settings
//   sfs_sweep switch    <script.jsfx> <native.jsfx> <shard/shards>        Resolution and engine changes while playing
//   sfs_sweep upgrade   <old.jsfx> <new.jsfx>  a project saved by an earlier release loads with the same sound
#include "cases.h"
#include <array>
#include <cstdio>

namespace {
struct Shard { int index,count; long seen=0; bool mine(){ return seen++%count==index; } };
int failures=0;
template<class... A> void report(bool ok,const std::string& name,const char* format,A... a){
  std::printf("%s %s | ",ok?"PASS":"FAIL",name.c_str()); std::printf(format,a...); std::printf("\n"); std::fflush(stdout); failures+=!ok; }
double db(double x){ return x>0?20*std::log10(x):-999; }
using Audio=std::vector<double>;
double maxstep(const Audio& x,long n,long a,long b){ double m=0; for(int c=0;c<2;c++) for(long i=std::max(a,1L);i<b;i++) m=std::max(m,std::abs(x[c*n+i]-x[c*n+i-1])); return m; }
// Largest 2.7 ms window of fourth-difference energy: a click detector that steady high notes do not trip.
double hfburst(const Audio& x,long n,long a,long b,int rate){ double m=0; const int w=rate/370; Audio d(n);
  for(int c=0;c<2;c++){ double e=0; std::fill(d.begin(),d.end(),0); for(long i=a+4;i<b;i++){ const double* p=&x[c*n+i]; const double v=p[0]-4*p[-1]+6*p[-2]-4*p[-3]+p[-4]; d[i]=v*v;
    e+=d[i]; if(i-w>=a+4) e-=d[i-w]; m=std::max(m,e); } }
  return m; }
double peakdiff(const Audio& a,const Audio& b,long n,long from){ double m=0; for(int c=0;c<2;c++) for(long i=from;i<n;i++) m=std::max(m,std::abs(a[c*n+i]-b[c*n+i])); return m; }
bool finite(const Audio& x){ for(double v:x) if(!std::isfinite(v)) return false; return true; }

void identity(const std::string& a,const std::string& b,Shard s){
  // Settings a case leaves alone keep the reference's defaults, so a new default is not a change of sound.
  Fx old(a); Params defaults; for(int i=0;i<250;i++) if(ysfx_slider_exists(old.p,i)) defaults[i+1]=ysfx_slider_get_value(old.p,i);
  for(const auto& one:all_cases()) if(s.mine()){
    Case c=one; for(auto& [k,v]:defaults) c.ev[0].emplace(k,v);
    const auto x=render(a,c),y=render(b,c);
    double peak=0,gr=0; for(size_t k=0;k<x.out.size();k++) peak=std::max(peak,std::abs(x.out[k]-y.out[k]));
    const bool same=x.gr.size()==y.gr.size(); if(same) for(size_t k=0;k<x.gr.size();k++) gr=std::max(gr,std::abs(x.gr[k]-y.gr[k]));
    const bool ok=finite(y.out) && x.out==y.out && same && x.gr==y.gr;
    report(ok,c.name,"peak difference %.1f dBFS, cut difference %.3g dB, delay %d -> %d",db(peak),same?gr:-1.,x.pdc,y.pdc); } }
void null(const std::string& a,const std::string& b,Shard s){
  for(auto& c:all_cases()) if(s.mine()){
    const auto x=render(a,c),y=render(b,c); double gr=0; const bool timing=x.gr.size()==y.gr.size() && x.pdc==y.pdc;
    if(timing) for(size_t k=0;k<x.gr.size();k++) gr=std::max(gr,std::abs(x.gr[k]-y.gr[k]));
    const double peak=db(peakdiff(x.out,y.out,c.sig->n,0));
    report(finite(y.out) && timing && peak<-140 && gr<1e-3,c.name,"%.1f dBFS, cut difference %.3g dB",peak,gr); } }

// Compare the saved Off shape with the two bends on a coherent pair of tones.
// Leave point Max cut at its implicit 3 dB in both parameter layouts.
void edge(const std::string& js,const std::string& native,Shard shard){
  for(int rate:{44100,48000,96000}) for(int high:{0,1}) for(int route:{0,1,2}) {
    if(!shard.mine()) continue;
    const int n=rate, tip=high?20000:20, body=high?6000:50;
    const double sign=route==2 ? -1.0 : 1.0;
    Signal input{2,n,std::vector<double>(2*n)};
    for(int i=0;i<n;++i) {
      input.x[i]=.4*std::sin(2*M_PI*body*i/rate)+.05*std::cos(2*M_PI*tip*i/rate);
      input.x[n+i]=sign*input.x[i];
    }
    const auto level=[&](const Audio& out,int f){
      double a=0,b=0;
      for(int i=n/2;i<n;++i){
        a+=out[i]*std::sin(2*M_PI*f*i/rate);
        b+=out[i]*std::cos(2*M_PI*f*i/rate);
      }
      return db(std::hypot(a,b)*4/n);
    };
    double flat=0,previous=0;
    for(int step=0;step<3;++step){
      int shape=1+high+3*route;
      Params p{{1,100},{2,-12},{4,0},{5,100},{8,50},{14,6},
               {24,1},{25,high?6000.:80.},{26,-24},{27,4},{28,0},{32,0},
               {152,0},{187,shape+(shape==8?-1:1)*(.46+.001*step)}};
      Case c{"Edge "+std::to_string(rate)+(high?" high ":" low ")+std::to_string(route)+"/"+std::to_string(step),
             rate,128,&input,{{0,p}},{}};
      const auto a=render(js,c),b=render(native,c);
      const double peak=db(peakdiff(a.out,b.out,n,0));
      const double end=level(input.x,tip)-level(a.out,tip);
      const double centre=level(input.x,body)-level(a.out,body);
      if(!step) flat=centre;
      const bool ok=finite(a.out) && finite(b.out) && a.pdc==0 && b.pdc==0 && peak<-280
        && end>previous+.20 && end<3.01+step*1.5 && flat>1 && std::abs(centre-flat)<.03;
      report(ok,c.name,"end %.4f, body %.4f dB, null %.1f dBFS, delay %d/%d",end,centre,peak,a.pdc,b.pdc);
      if(step==0){
        // Returning to Off must retire both pole ramps. A tiny residual
        // increment can otherwise drift for the rest of the session.
        c.ev[n/8]={{187,p.at(187)+(shape==8?-.002:.002)}};
        c.ev[n/4]={{187,p.at(187)}};
        auto x=render(js,c),y=render(native,c);
        const double change=peakdiff(a.out,x.out,n,n/8);
        const double back=peakdiff(a.out,x.out,n,3*n/4);
        const double diff=db(peakdiff(x.out,y.out,n,0));
        report(finite(x.out) && finite(y.out) && change>1e-4 && back==0 && diff<-280,
               c.name+" back to Off","change %.1f, settled %.1f, null %.1f dBFS",db(change),db(back),diff);
      }
      previous=end;
    }
  }
}

double shelf_code(int shape,double sharp,double slope){
  const double tag=.463+1e-6*(181*std::lround(sharp*2)+std::lround((slope-6)*2));
  return double(float(shape+(shape==8?-1:1)*tag)); }
// Threshold below -36 dB: the saved part is a setting of its own. At 0 it changes nothing. Each step down cuts a quiet
// tone deeper, never past Max cut, in the script and the plug-in alike, and a jump while playing leaves no click.
void lower(const std::string& js,const std::string& native,Shard shard){
  const int rate=48000,n=2*rate,f=3000; Signal in{2,n,std::vector<double>(2*n)}; std::mt19937 g(4); std::normal_distribution<double> N(0,1);
  for(int i=0;i<n;i++) in.x[i]=in.x[n+i]=.01*std::sin(2*M_PI*f*i/rate)+.012*N(g);
  const auto cut=[&](const Audio& out,int a,int b){ double p=0,q=0,P=0,Q=0; for(int i=a;i<b;i++){ const double t=2*M_PI*f*i/rate; p+=out[i]*std::sin(t); q+=out[i]*std::cos(t); P+=in.x[i]*std::sin(t); Q+=in.x[i]*std::cos(t); }
    return db(std::hypot(P,Q)/std::hypot(p,q)); };
  for(int filter:{0,1,2}) for(int shape:{0,1,2}) if(shard.mine()){
    const auto trial=[&](const std::string& fx,double ext,double jump){ const int id=&fx==&js?252:284;
      Params p{{1,10},{2,22},{4,0},{8,50},{13,6},{14,18},{152,0},{id-1,(double)filter},{24,1},{25,shape==1?6000.:shape==2?1500.:3000.},{26,-36},{27,1},{28,0},{32,0},{187,shape?shelf_code(shape,50,12):0},{2001,0}};
      if(ext>=0) p[3001]=ext; Case c{"",rate,128,&in,{{0,p}},{}}; if(jump>=0) c.ev[n/2]={{3001,jump}}; return render(fx,c).out; };
    std::array<double,3> deep{}; double null=0; for(int k=0;k<3;k++){ const auto a=trial(js,12*k,-1),b=trial(native,12*k,-1); deep[k]=cut(a,rate,n); null=std::max(null,peakdiff(a,b,n,0)); }
    const bool same=trial(js,-1,-1)==trial(js,0,-1); const auto jump=trial(js,0,24);
    const double click=hfburst(jump,n,rate/2,n,rate),calm=std::max(hfburst(trial(js,0,-1),n,rate/2,n,rate),hfburst(trial(js,24,-1),n,rate/2,n,rate));
    const double end=cut(jump,3*n/4,n),want=cut(trial(js,24,-1),3*n/4,n);
    report(same && deep[1]>deep[0]+1 && deep[2]>deep[1]+1 && deep[2]<18.3 && db(null)<-280 && std::abs(end-want)<.3 && click<calm*4,
           std::string("Threshold -36, -48, -60 dB filter ")+std::to_string(filter)+(shape==0?" bell":shape==1?" low shelf":" high shelf"),
           "cut %.2f, %.2f, %.2f dB, null %.1f dBFS, after a jump %.2f, click %.1f dB over the steady tone",deep[0],deep[1],deep[2],db(null),end,10*std::log10(click/calm)); } }

// A shelf point holds back every peak on its side. Two ringing tones over a quiet floor, in every filter:
// each tone comes down by about the same amount from Sharp 0 to 100, never past Max cut, and the drawn curve
// says so. The shelf filters stand six to an octave: a note between two of them may lose up to 2.5 dB less at high
// Sharp. With a Mid or Side shelf the main threshold still cuts the other half, and the curve draws the deeper one.
// The curve the window shows. Reading it starts the next look.
double drawn(const double* line,double f){
  const double u=std::clamp(24*std::log2(f/20),0.,239.); const int i=std::min(238,(int)u);
  return -(line[i]*(i+1-u)+line[i+1]*(u-i)); }
void shelf(const std::string& js,const std::string& native,Shard shard){
  for(int rate:{44100,48000,96000}) for(int filter:{0,1,2}) for(int eng:{0,1}) for(int high:{0,1}) for(int route:{0,1,2}) for(double most:{18.,8.}) {
    if(!shard.mine()) continue;
    const long n=rate*2, from=rate; const double sign=route==2?-1:1;
    const double tone[2]={high?6500.:55.,high?11000.:95.}, end=high?16500:24;
    Signal in{2,n,std::vector<double>(2*n)};
    std::mt19937 g(9); std::normal_distribution<double> N(0,1);
    for(long i=0;i<n;++i){ const double t=2*M_PI*i/rate;
      in.x[i]=.26*std::sin(t*tone[0])+.2*std::sin(t*tone[1])+.004*std::sin(t*end)+.0005*N(g); in.x[n+i]=sign*in.x[i]; }
    const auto level=[&](const Audio& x,double f,long lag){ double a=0,b=0;
      for(long i=from;i<n;++i){ const double w=1-std::cos(2*M_PI*(i-from)/(n-from)); a+=w*x[i+lag]*std::sin(2*M_PI*f*i/rate); b+=w*x[i+lag]*std::cos(2*M_PI*f*i/rate); }
      return db(std::hypot(a,b)*2/(n-from)); };
    struct Result { double cut[3],line[3]; Audio out; };
    const auto run=[&](const std::string& fx,double sharp,double edge,int on=1){
      Fx e(fx); e.start(rate,128);
      for(auto [k,v]:Params{{1,100},{2,22},{3,25},{4,0},{13,6},{14,most},{152,(double)eng},{ysfx_slider_exists(e.p,282)?283:251,(double)filter},
          {24,(double)on},{25,high?5000.:150.},{26,-28},{27,.8},{28,0},{32,0},{187,shelf_code(1+high+3*route,sharp,12)},{2001,edge}}) e.set(k,v);
      *e.var("paint_time")=1e30;   // as with the window open
      const int lag=e.delay(); Result r{}; r.out=Audio(2*(n+4096)); for(int c=0;c<2;++c) std::copy_n(in.x.data()+c*n,n,r.out.data()+c*(n+4096));
      double sum=0, *line=e.mem("meter_hop_gr");
      for(long i=0;i+128<=n+4096;i+=128){ double* q[2]={r.out.data()+i,r.out.data()+n+4096+i}; e.run(q,2,128);
        if(i>=from && i<n && i/128%16==15){ const double w=1-std::cos(2*M_PI*(i-from)/(n-from)); sum+=w;
          for(int k=0;k<3;++k) r.line[k]+=w*std::pow(10,-drawn(line,k<2?tone[k]:end)/20); }
        std::fill_n(line,240,0.); }
      for(int k=0;k<3;++k){ const double f=k<2?tone[k]:end; r.cut[k]=level(in.x,f,0)-level(r.out,f,lag); r.line[k]=-db(r.line[k]/sum); }
      return r; };
    const Result none=run(native,0,0,0);
    double first[2]={},level_off=0,line_off=0,deepest=0,null=-999,open=0,ends[2]={};
    for(double sharp:{0.,50.,100.}) for(double edge:{0.,100.}){
      const auto a=run(js,sharp,edge),b=run(native,sharp,edge);
      open+=!finite(a.out)||!finite(b.out);
      null=std::max(null,db(peakdiff(a.out,b.out,n+4096,0)));
      for(int k=0;k<3;++k){ if(k<2 && sharp==0 && edge==0) first[k]=a.cut[k];
        if(k<2) level_off=std::max(level_off,std::abs(a.cut[k]-first[k]));
        line_off=std::max(line_off,std::abs((route ? std::max(a.cut[k],none.line[k]) : a.cut[k])-a.line[k])); deepest=std::max(deepest,a.cut[k]); }
      if(sharp==100) ends[edge>0]=a.cut[2];
    }
    const double least=std::min(first[0],first[1]);
    char nm[96]; std::snprintf(nm,sizeof nm,"shelf %s %s %s r%d %s max %.0f",high?"high":"low",filter==0?"Heron":filter==1?"Canopy":"Swallow",eng?"Eff":"Live",rate,route==0?"Stereo":route==1?"Mid":"Side",most);
    report(!open && least>.7*most && level_off<2.6 && line_off<1.5 && deepest<most+.3 && ends[1]>ends[0]+1 && null<-250,nm,
      "peaks -%.1f and -%.1f dB, over Sharp and Edge within %.2f dB, drawn within %.2f dB, deepest %.2f dB, far end %.1f to %.1f dB with Edge, null %.1f dBFS",
      first[0],first[1],level_off,line_off,deepest,ends[0],ends[1],null);
  }
}


// Sharp and Edge as they feel under the hand. Beside the peaks every quarter of Sharp takes its own part of the
// way from wide to narrow. At high Sharp, Edge still cuts more and more at the end and leaves the gap between
// the peaks alone. The upper peak stands close to where Edge starts, so the two compete for Max cut.
void shelf_feel(const std::string& js,const std::string& native,Shard shard){
  for(int rate:{44100,48000,96000}) for(int filter:{0,1,2}) for(int eng:{0,1}) for(int high:{0,1}) {
    if(!shard.mine()) continue;
    const long n=rate*2, from=rate; const double f[4]={high?7000.5:95.3,high?11200.4:52.3,high?8850.:71.,high?18000.:22.}, a[4]={.26,.24,.004,.004};
    Signal in{2,n,std::vector<double>(2*n)};
    std::mt19937 g(9); std::normal_distribution<double> N(0,1);
    for(long i=0;i<n;++i){ double x=.0005*N(g); for(int k=0;k<4;++k) x+=a[k]*std::sin(2*M_PI*f[k]*i/rate); in.x[i]=in.x[n+i]=x; }
    const auto level=[&](const Audio& x,double hz,long lag){ double p=0,q=0;
      for(long i=from;i<n;++i){ const double w=1-std::cos(2*M_PI*(i-from)/(n-from)); p+=w*x[i+lag]*std::sin(2*M_PI*hz*i/rate); q+=w*x[i+lag]*std::cos(2*M_PI*hz*i/rate); }
      return db(std::hypot(p,q)*2/(n-from)); };
    double cut[4]; bool ok=true;
    const auto run=[&](const std::string& fx,double sharp,double edge){
      Fx e(fx); e.start(rate,128);
      for(auto [k,v]:Params{{1,100},{2,22},{3,25},{4,0},{13,6},{14,18},{152,(double)eng},{ysfx_slider_exists(e.p,282)?283:251,(double)filter},
          {24,1},{25,high?5000.:150.},{26,-28},{27,.8},{28,0},{32,0},{187,shelf_code(1+high,sharp,12)},{2001,edge}}) e.set(k,v);
      const int lag=e.delay(); Audio out(2*(n+4096)); for(int c=0;c<2;++c) std::copy_n(in.x.data()+c*n,n,out.data()+c*(n+4096));
      for(long i=0;i+128<=n+4096;i+=128){ double* q[2]={out.data()+i,out.data()+n+4096+i}; e.run(q,2,128); }
      ok&=finite(out); for(int k=0;k<4;++k) cut[k]=level(in.x,f[k],0)-level(out,f[k],lag); };
    double gap[5]; for(int s=0;s<5;++s){ run(native,25*s,0); gap[s]=cut[2]; }
    double part[4]; for(int s=0;s<4;++s) part[s]=(gap[s]-gap[s+1])/(gap[0]-gap[4]);
    double end[2][3],drift=0; for(int s:{0,1}) for(int e:{0,1,2}){ run(js,s?100:70,50*e); if(!e) gap[4]=cut[2]; end[s][e]=cut[3]; drift=std::max(drift,std::abs(cut[2]-gap[4])); }
    const auto [least,most]=std::minmax({part[0],part[1],part[2],part[3]});
    bool grows=true; for(auto& e:end) grows&=e[1]>e[0]+2 && e[2]>e[1]+2;
    char nm[96]; std::snprintf(nm,sizeof nm,"shelf feel %s %s %s %d",high?"high":"low",filter==0?"Heron":filter==1?"Canopy":"Swallow",eng?"Eff":"Live",rate);
    report(ok && least>.08 && most<.4 && grows && drift<1,nm,
      "quarters of Sharp %.0f %.0f %.0f %.0f %%, Edge 0/50/100 at the far end %.1f %.1f %.1f dB at Sharp 70 and %.1f %.1f %.1f dB at Sharp 100, between the peaks within %.2f dB",
      100*part[0],100*part[1],100*part[2],100*part[3],end[0][0],end[0][1],end[0][2],end[1][0],end[1][1],end[1][2],drift);
  }
}

// Several shelves at once, and a shelf that is changed while sound plays.
struct Play { Audio in,out; long n,len; int lag,rate; double line[240]={};
  // Cut in dB of one tone over the second half. half: 0 middle, 1 side.
  double cut(double f,int half=0) const { double v[2]; for(int s:{0,1}){ const Audio& x=s?out:in; double a=0,b=0; const long from=n/2;
      for(long i=from;i<n;++i){ const long k=i+(s?lag:0); const double w=1-std::cos(2*M_PI*(i-from)/(n-from)), y=.5*(x[k]+(half?-1:1)*x[len+k]); a+=w*y*std::sin(2*M_PI*f*i/rate); b+=w*y*std::cos(2*M_PI*f*i/rate); }
      v[s]=db(std::hypot(a,b)*2/(n-from)+1e-15); } return v[0]-v[1]; } };
using Tones=std::vector<std::array<double,3>>;   // Hz, left, right
Play play(const std::string& fx,const Params& set,const Tones& tones,double seconds,const std::function<void(Fx&,long)>& step={}){
  Fx e(fx); e.start(48000,128); for(auto [k,v]:set) e.set(k==251 && ysfx_slider_exists(e.p,282)?283:k,v);
  *e.var("paint_time")=1e30;   // as with the window open
  Play r; r.rate=48000; r.lag=e.delay(); r.n=long(48000*seconds)/128*128; r.len=r.n+32768; r.in.assign(2*r.len,0);
  for(long i=0;i<r.len;++i) for(auto [f,a,b]:tones){ const double s=std::sin(2*M_PI*f*i/48000); r.in[i]+=a*s; r.in[r.len+i]+=b*s; }
  r.out=r.in; double* line=e.mem("meter_hop_gr"); int looks=0;
  for(long i=0;i+128<=r.len;i+=128){ if(step) step(e,i); double* q[2]={r.out.data()+i,r.out.data()+r.len+i}; e.run(q,2,128);
    if(i>=r.n*3/4 && i<r.n && i/128%16==15){ looks++; for(int k=0;k<240;++k) r.line[k]+=line[k]; } }
  for(double& v:r.line) v/=looks;
  return r; }
void several(const std::string& js,const std::string& native,Shard shard){
  const Params base{{1,100},{2,22},{3,25},{4,0},{14,18},{28,0},{32,0}};
  const char* filters[]={"Heron","Canopy","Swallow"};
  // One tone 17.6 kHz under one or two high shelves. Four low shelves with peaks of their own must not change its cut.
  for(int filter:{0,1,2}) for(int eng:{0,1}) for(int highs:{1,2}) for(double most:{10.,24.}){
    if(!shard.mine()) continue;
    Params p=merge(base,{{14,most},{152,(double)eng},{251,(double)filter}});
    for(int j=0;j<4+highs;++j) p=merge(p,{{24+4*j,1},{25+4*j,j<4?500:8000},{26+4*j,-30},{27+4*j,.8},{187+j,shelf_code(j<4?1:2,100,12)},{2001+j,j<4?0:50*(3-highs)}});
    Tones t; for(double f:{55,82,120,175,250,350}) t.push_back({f,.12,.12}); t.push_back({17600,.2,.2});
    const auto a=play(js,p,t,2),b=play(native,p,t,2),alone=play(native,merge(p,{{24,0},{28,0},{32,0},{36,0}}),t,2); const double cut=a.cut(17600),own=alone.cut(17600),null=db(peakdiff(a.out,b.out,a.len,0));
    char nm[96]; std::snprintf(nm,sizeof nm,"several 4 low %d high %s %s max %.0f",highs,filters[filter],eng?"Eff":"Live",most);
    report(finite(a.out) && finite(b.out) && cut>.7*most && std::abs(cut-own)<.3 && cut<most+.3 && null<-250,nm,"deepest %.2f dB, %.2f without the low shelves, null %.1f dBFS",cut,own,null);
  }
  // Low to High and back while tones play: it must end like a shelf that was always there, without a click.
  for(int filter:{0,1,2}) for(int eng:{0,1}) for(double sharp:{0.,100.}) for(double edge:{0.,50.}) for(int back:{0,1}){
    if(!shard.mine()) continue;
    const auto run=[&](const std::string& fx,int first,const Tones& t){ return play(fx,merge(base,{{152,(double)eng},{251,(double)filter},{24,1},{25,1000},{26,-30},{27,.8},{187,shelf_code(first,sharp,12)},{2001,edge}}),t,3,
      [&](Fx& e,long i){ if(i==48000) e.set(187,shelf_code(2-back,sharp,12)); }); };
    const Tones two{{250,.25,.25},{4000,.25,.25}};
    const auto a=run(js,1+back,two),b=run(native,1+back,two),fresh=run(js,2-back,two); const double off=std::max(std::abs(a.cut(250)-fresh.cut(250)),std::abs(a.cut(4000)-fresh.cut(4000)));
    // A slow tone has almost no bend, so a jump in the sound stands out in its second difference.
    const auto one=run(js,1+back,{{200,.25,.25}}); double kink=0; for(long i=48000;i<62400;++i) kink=std::max(kink,std::abs(one.out[i]-2*one.out[i-1]+one.out[i-2]));
    char nm[96]; std::snprintf(nm,sizeof nm,"shelf %s while playing %s %s Sharp %.0f Edge %.0f",back?"High to Low":"Low to High",filters[filter],eng?"Eff":"Live",sharp,edge);
    const double null=db(peakdiff(a.out,b.out,a.len,0));
    report(finite(a.out) && finite(b.out) && off<.05 && kink<.005 && null<-240,nm,"ends within %.2f dB of a new one, bend %.5f, null %.1f dBFS",off,kink,null);
  }
  // The red curve shows the cut that is heard, also with a Mid or Side bell in the unlinked and the global Mid/Side mode.
  // The curve draws the deeper half. Global Mid/Side takes up to 1.8 dB off the other one.
  for(int filter:{0,1,2}) for(int mode:{0,1,2}) for(int with:{0,1}) for(int ch:{0,1,2}){
    if(!shard.mine()) continue;
    const auto a=play(native,merge(base,{{251,(double)filter},{15,mode==1?0.:100.},{16,mode==2?10.:0.},{24,1},{25,1000},{26,-30},{27,2},{28,(double)with},{29,8000},{30,-30},{31,.8},{188,shelf_code(2,50,12)},{187,3.*ch}}),
      {{1000,.3,.1},{9000,.1,.1},{300,.02,.02}},2);
    const double heard=std::max(a.cut(1000,0),a.cut(1000,1)),shown=drawn(a.line,1000);
    char nm[96]; std::snprintf(nm,sizeof nm,"curve %s %s %s bell%s",filters[filter],mode==0?"linked":mode==1?"unlinked":"global M/S",ch==0?"Stereo":ch==1?"Mid":"Side",with?" and shelf":"");
    report(std::abs(heard-shown)<2,nm,"heard %.2f dB, drawn %.2f dB",heard,shown);
  }
  // A new shelf over a bell: the curve follows at the same speed in every Resolution.
  for(int filter:{0,2}) for(int res:{0,1,2}){
    if(!shard.mine()) continue;
    std::vector<std::pair<double,Audio>> looks; long at=48000/128*128;
    play(js,merge(base,{{2,-5},{152,1},{18,(double)res},{251,(double)filter},{24,1},{25,200},{26,-20},{27,2}}),{{200,.2,.2},{5000,.2,.2}},2,[&](Fx& e,long i){
      if(i==at) for(auto [k,v]:Params{{28,1},{29,3000},{30,-10},{31,.8},{188,shelf_code(2,50,12)}}) e.set(k,v);
      const double* w=e.mem("sf_shown"); if(i>=at) looks.push_back({(i-at)/48000.,Audio(w,w+240)}); });
    double settled=0; for(auto& [t,w]:looks) for(int k=0;k<240;++k) if(std::abs(w[k]-looks.back().second[k])>.05) settled=t;
    char nm[96]; std::snprintf(nm,sizeof nm,"curve follows a new shelf %s Resolution %d",filters[filter],res);
    const double deep=*std::max_element(looks.back().second.begin(),looks.back().second.end());
    report(deep>3 && settled<.25,nm,"%.1f dB deep after %.3f s",deep,settled);
  }
  // A Mid or Side point far from the sound changes nothing. A bell under the shelf must not repeat the shelf's cut.
  for(int filter:{0,1,2}) for(int high:{0,1}) for(double sharp:{0.,100.}) for(int ch:{1,2}) for(int which:{0,1}){
    if(!shard.mine()) continue;
    const double hz=high?6000:120; const auto& fx=which?native:js;
    const Params p=merge(base,{{251,(double)filter},{24,1},{25,high?3000.:300.},{26,-20},{27,.8},{187,shelf_code(1+high,sharp,12)},{2001,0},{28,1},{29,hz},{30,-8},{31,2}});
    const auto a=play(fx,p,{{hz,.1,.07}},2),b=play(fx,merge(p,{{32,1},{33,high?100.:12000.},{34,-6},{35,2},{189,3.*ch}}),{{hz,.1,.07}},2);
    char nm[96]; std::snprintf(nm,sizeof nm,"a far %s point leaves a %s shelf and its bell alone %s Sharp %.0f %s",ch==1?"Mid":"Side",high?"high":"low",filters[filter],sharp,which?"native":"JSFX");
    report(finite(b.out) && std::abs(a.cut(hz)-b.cut(hz))<.3,nm,"cut %.2f dB, with that point %.2f dB",a.cut(hz),b.cut(hz));
  }
  // A quiet point goes to Mid and back to Stereo while a deep shelf works on low tones. A jump in the sound stands out in its bend.
  for(int filter:{0,1,2}) for(int eng:{0,1}) for(int which:{0,1}){
    if(!shard.mine()) continue;
    const auto a=play(which?native:js,merge(base,{{152,(double)eng},{251,(double)filter},{24,1},{25,150},{26,-30},{27,.8},{187,shelf_code(1,70,12)},{2001,100},{28,1},{29,9000},{30,-6},{31,1}}),{{61,.3,.1},{97,.2,-.1},{113,0,.2}},3,
      [&](Fx& e,long i){ if(i==48000) e.set(188,3); if(i==76800) e.set(188,0); });
    double kink=0; for(int c:{0,1}) for(long i=40000;i<100000;++i) kink=std::max(kink,std::abs(a.out[c*a.len+i]-2*a.out[c*a.len+i-1]+a.out[c*a.len+i-2]));
    char nm[96]; std::snprintf(nm,sizeof nm,"a point to Mid and back beside a shelf %s %s %s",filters[filter],eng?"Eff":"Live",which?"native":"JSFX");
    report(finite(a.out) && kink<.0005,nm,"bend %.6f",kink);
  }
  // Edge at its top with a loud note near the end of the range: neither that note nor a quiet one beside it goes past Max cut.
  for(double corner:{8000.,10000.,12000.,14000.}) for(double tone:{17000.,19000.,19700.}){
    if(!shard.mine()) continue;
    const auto a=play(native,merge(base,{{24,1},{25,corner},{26,-30},{27,.8},{187,shelf_code(2,100,12)},{2001,100}}),{{tone,.2,.2},{18200,.02,.02}},2);
    const double loud=a.cut(tone),quiet=a.cut(18200); char nm[96]; std::snprintf(nm,sizeof nm,"Edge limit corner %.0f tone %.0f",corner,tone);
    report(finite(a.out) && loud>9 && loud<18.3 && quiet<18.3,nm,"the note loses %.2f dB, the quiet one %.2f dB",loud,quiet);
  }
}

// The same point with shallow, intermediate and steep skirts. Include the
// negative tag on shape 8, fractional Sharpness and a moving slope.
void steepness(const std::string& js,const std::string& native,Shard shard){
  for(int rate:{44100,48000,96000}) for(int kind=0;kind<9;++kind) for(bool loud:{false,true}) {
    if(!shard.mine()) continue;
    // Place a tone on the falling side at every rate. The generic
    // golden_input moves its tones with sample rate and can miss the point.
    const int n=rate/2;
    Signal input{2,n,std::vector<double>(2*n)};
    for(int i=0;i<n;++i){
      double tone=(loud?.09:.008)*std::sin(2*M_PI*2400*i/rate);
      input.x[i]=tone;
      input.x[n+i]=kind>=6 ? -tone : tone;
    }
    auto code=[&](int halfSteps){
      return double(float(kind+(kind==8?-1:1)*(.422+.000001*(181*113+halfSteps))));
    };
    Params p{{1,100},{2,loud?16.:4.},{4,0},{5,100},{8,50},{14,24},{154,20},
             {24,1},{25,kind%3==2 ? 5200. : 1200.},{26,-24},{27,.8},{28,0},{32,0},
             {152,0},{187,code(0)},{251,1}};
    Case c{"Steepness "+std::to_string(rate)+"/"+std::to_string(kind)+(loud?" loud":" quiet"),
           rate,128,&input,{{0,p}},{}};
    const auto shallow=render(js,c);
    c.ev[n/4]={{187,code(85)}};
    c.ev[n/2]={{187,code(180)}};
    const auto a=render(js,c);
    // Native inserts its 32 Max cut parameters before Filter type.
    c.ev[0].erase(251);
    c.ev[0][283]=1;
    const auto b=render(native,c);
    const double peak=db(peakdiff(a.out,b.out,n,0));
    const double change=peakdiff(a.out,shallow.out,n,n/2);
    double gr=0;
    for(size_t j=0;j<std::min(a.gr.size(),b.gr.size());++j) gr=std::max(gr,std::abs(a.gr[j]-b.gr[j]));
    // The full-level Canopy kernel has a measurable floating-point
    // residual. Check those renders well below the project's -140 dBFS
    // null limit, and also exercise the -280 dBFS target with a quiet tone.
    report(finite(a.out) && finite(b.out) && a.pdc==0 && b.pdc==0 && peak<(loud?-250:-280) &&
           a.gr.size()==b.gr.size() && gr<1e-9 && change>1e-7,c.name,
           "movement %.2f, null %.2f dBFS, cut difference %.3g dB",db(change),peak,gr);
  }
}


struct Bq { double b0,b1,b2,a1,a2,z1=0,z2=0; double f(double x){ double y=b0*x+z1; z1=b1*x-a1*y+z2; z2=b2*x-a2*y; return y; } };
Bq bandpass(double fc,double q,double fs){ double w=2*M_PI*fc/fs,al=std::sin(w)/(2*q),a0=1+al;
  return {al/a0,0,-al/a0,-2*std::cos(w)/a0,(1-al)/a0}; }
Bq highpass(double fc,double q,double fs){ double w=2*M_PI*fc/fs,al=std::sin(w)/(2*q),c=std::cos(w),a0=1+al;
  return {(1+c)/2/a0,-(1+c)/a0,(1+c)/2/a0,-2*c/a0,(1-al)/a0}; }
// Centre "voice": 180 Hz harmonics with vibrato and a soft vowel envelope; optional sibilance bursts.
std::vector<double> voice(long n,double fs,bool sib,uint32_t seed){
  std::vector<double> v(n); std::mt19937 g(seed); std::normal_distribution<double> N(0,1);
  Bq b1=bandpass(6500,1.2,fs),b2=bandpass(6500,1.2,fs); double ph=0;
  for(long i=0;i<n;i++){ double t=i/fs, f0=180*(1+.012*std::sin(2*M_PI*5.5*t)); ph+=2*M_PI*f0/fs;
    double x=0; for(int k=1;k<=22;k++){ double fk=k*f0; double form=1/(1+std::pow((fk-700)/350,2))+.5/(1+std::pow((fk-2600)/600,2))+.15; x+=form/k*std::sin(k*ph); }
    double env=.5-.5*std::cos(2*M_PI*std::fmod(t,1.0)); v[i]=.25*x*(.3+.7*env);
    if(sib){ double s=b2.f(b1.f(N(g))); double ph2=std::fmod(t,.5); double gate=ph2<.09?std::sin(M_PI*ph2/.09):0; v[i]+=.9*s*gate; } }
  return v; }
// Wide hats: noise above 7 kHz with 35 ms decays on eighth notes, opposite polarity in L and R (side only).
std::vector<double> hats(long n,double fs,uint32_t seed){
  std::vector<double> v(n); std::mt19937 g(seed); std::normal_distribution<double> N(0,1);
  Bq h1=highpass(7000,.7,fs),h2=highpass(7000,.7,fs);
  for(long i=0;i<n;i++){ double t=std::fmod(i/fs,.25); v[i]=.55*h2.f(h1.f(N(g)))*std::exp(-t/.035); } return v; }
// Room: decorrelated low-level noise in both channels (gives the side something below the harsh band).
std::vector<double> room(long n,double fs,uint32_t seed){
  std::vector<double> v(n); std::mt19937 g(seed); std::normal_distribution<double> N(0,1); Bq b=bandpass(1500,.5,fs);
  for(long i=0;i<n;i++) v[i]=.04*b.f(N(g)); return v; }
Signal ms_signal(const std::vector<double>& m,const std::vector<double>& s){
  long n=m.size(); Signal x{2,n,std::vector<double>(2*n)}; for(long i=0;i<n;i++){ x.x[i]=m[i]+s[i]; x.x[n+i]=m[i]-s[i]; } return x; }
struct MS { double mid_null, side_null, mid_red, side_red; };
// Peak of the mid (side) change against the aligned input, and RMS change of mid (side) in 5-16 kHz.
double band_rms(const std::vector<double>& x,double fs){ Bq a=bandpass(9000,.45,fs),b=bandpass(9000,.45,fs); double e=0; for(double v:x){ double y=b.f(a.f(v)); e+=y*y; } return std::sqrt(e/x.size()); }
MS measure(const Signal& in,const Render& r,double fs){
  long n=in.n; std::vector<double> mi(n),si(n),mo(n),so(n); double pm=0,ps=0;
  for(long i=0;i<n;i++){ mi[i]=.5*(in.x[i]+in.x[n+i]); si[i]=.5*(in.x[i]-in.x[n+i]); mo[i]=.5*(r.out[i]+r.out[n+i]); so[i]=.5*(r.out[i]-r.out[n+i]);
    pm=std::max(pm,std::abs(mo[i]-mi[i])); ps=std::max(ps,std::abs(so[i]-si[i])); }
  return {db(pm),db(ps),db(band_rms(mo,fs)/band_rms(mi,fs)),db(band_rms(so,fs)/band_rms(si,fs))}; }
void isolation(const std::string& fx,Shard s){
  for(int rate:{44100,48000,96000}){
    long n=(long)(3.0*rate);
    Signal side_case=ms_signal(voice(n,rate,false,11),hats(n,rate,12));
    Signal mid_case=ms_signal(voice(n,rate,true,13),[&]{ auto h=hats(n,rate,14),r=room(n,rate,15); for(long i=0;i<n;i++) h[i]=.25*h[i]+r[i]; return h; }());
    Signal mono=ms_signal(voice(n,rate,true,16),std::vector<double>(n,0.0));
    for(int res=0;res<3;res++) for(int eng:{1,0}) if(s.mine()){
      std::string tag=" r"+std::to_string(rate)+" res"+std::to_string(res)+(eng?" Eff":" Live");
      Params base{{1,100},{2,26},{14,24},{18,(double)res},{152,(double)eng},{28,0},{32,0}};
      // 1. Side point on wide hats: the mid must stay untouched.
      { Params p=merge(base,{{24,1},{25,9000},{26,-36},{27,.7},{1001,2}});
        Case c{"side",rate,128,&side_case,{{0,p}},{}};
        auto r=render(fx,c); auto m=measure(side_case,r,rate);
        Params q=merge(p,{{1001,0}}); Case c0{"side as stereo",rate,128,&side_case,{{0,q}},{}}; auto r0=render(fx,c0); auto m0=measure(side_case,r0,rate);
        report(m.mid_null<-120 && m.side_red<-2.8 && m.side_red<=m0.side_red+.05,"side point, wide hats"+tag,"mid null %.1f dB, side 5-16k %.1f dB | same point on Stereo: mid %.1f dB, side %.1f dB",m.mid_null,m.side_red,m0.mid_red,m0.side_red); }
      // 2. Mid point on centred sibilance: the side must stay untouched.
      { Params p=merge(base,{{24,1},{25,6500},{26,-36},{27,1},{1001,1}});
        Case c{"mid",rate,128,&mid_case,{{0,p}},{}}; auto r=render(fx,c); auto m=measure(mid_case,r,rate);
        Params q=merge(p,{{1001,0}}); Case c0{"mid as stereo",rate,128,&mid_case,{{0,q}},{}}; auto r0=render(fx,c0); auto m0=measure(mid_case,r0,rate);
        report(m.side_null<-120 && m.mid_red<-3,"mid point, centre sibilance"+tag,"side null %.1f dB, mid 5-16k %.1f dB | same point on Stereo: side %.1f dB, mid %.1f dB",m.side_null,m.mid_red,m0.side_red,m0.mid_red); }
      // 3. Mono input with Mid and Side points, hard settings: no side at the output.
      { Params p=merge(base,{{2,-6},{3,0},{24,1},{25,6500},{26,-24},{27,1},{1001,1},{28,1},{29,3000},{30,-24},{31,2},{1002,2},{32,1},{33,800},{34,-12},{35,4},{1003,2}});
        Case c{"mono",rate,128,&mono,{{0,p}},{}}; auto r=render(fx,c); double side=0,cut=0; for(double v:r.gr) cut=std::min(cut,v);
        for(long i=0;i<n;i++) side=std::max(side,std::abs(r.out[i]-r.out[n+i]));
        report(side==0 || db(side)<-120,"mono in, Mid+Side points"+tag,"output side peak %.1f dBFS (L-R), cut reached %.1f dB",db(side),cut); }
    }
  }
}

struct Job { std::string name; Case with, without; int other; };   // other: 0 mid, 1 side
// Cases: every "ms ..." case twice (remove P02, a Mid point, and compare the side; remove P03, a Side point,
// and compare the mid), plus single points under a Threshold that cuts everywhere.
// Swallow is only here with shelves: a Mid or Side point there still moves the other half where Threshold cuts (1.5.0 does the same).
void other(const std::string& fx,Shard s){
  std::vector<Job> jobs;
  const int filter=[&]{ Fx probe(fx); return ysfx_slider_exists(probe.p,282) ? 283 : 251; }();
  for(auto& c:all_cases()){
    if(c.name.rfind("ms ",0)!=0 || c.name.rfind("ms automation",0)==0) continue;
    for(int j:{1,2}){   // P02 is Mid, P03 is Side in the Mid/Side bank
      Case w=c; w.ev[0][24+4*j]=0;
      jobs.push_back({c.name+(j==1?" -P02(Mid) side":" -P03(Side) mid"),c,w,j==1?1:0});
      Case x=c; x.ev[0][filter]=w.ev[0][filter]=1;
      jobs.push_back({c.name+" Canopy"+(j==1?" -P02(Mid) side":" -P03(Side) mid"),x,w,j==1?1:0});
    }
  }
  // A centred voice and wide hats, full scale: the main Threshold cuts both halves.
  const long m=144000; static const Signal syn=[&]{ auto v=voice(m,48000,true,21),h=hats(m,48000,22),r=room(m,48000,23); for(long i=0;i<m;i++) h[i]+=r[i]; return ms_signal(v,h); }();
  for(double thr:{6.0,20.0,26.0}) for(int res:{0,1,2}) for(int eng:{0,1}) for(int ch:{2,1}){
    Params p{{1,100},{2,thr},{14,24},{18,(double)res},{152,(double)eng},{24,1},{25,ch==2?9000.0:7000.0},{26,-36},{27,.7},{28,0},{32,0},{1001,(double)ch}};
    Params q=merge(p,{{24,0}});
    char nm[96]; std::snprintf(nm,sizeof nm,"synth %s point thr%+.0f res%d eng%d",ch==2?"Side":"Mid",thr,res,eng);
    jobs.push_back({nm,Case{nm,48000,128,&syn,{{0,p}},{}},Case{nm,48000,128,&syn,{{0,q}},{}},ch==2?0:1});
  }
  for(int ft:{0,1,2}) for(int eng:{0,1}) for(int ch:{2,1}) for(int high:{0,1}) for(int bell:{0,1}){
    Params p{{1,100},{2,22},{14,24},{18,1},{152,(double)eng},{filter,(double)ft},{24,1},{25,high?4000.0:300.0},{26,-30},{27,.8},{187,shelf_code(1+high+3*ch,60,12)},{2001,60},
             {28,(double)bell},{29,2500},{30,-24},{31,2},{32,0}};
    Params q=merge(p,{{24,0}});
    char nm[96]; std::snprintf(nm,sizeof nm,"%s shelf %s filter%d eng%d%s",high?"high":"low",ch==2?"Side":"Mid",ft,eng,bell?" with a bell":"");
    jobs.push_back({nm,Case{nm,48000,128,&syn,{{0,p}},{}},Case{nm,48000,128,&syn,{{0,q}},{}},ch==2?0:1});
  }
  for(auto& J:jobs) if(s.mine()){
    auto a=render(fx,J.with,false),b=render(fx,J.without,false); long n=J.with.sig->n; double pk=0;
    require(a.out.size()==b.out.size(),"size");
    for(long k=0;k<n;k++){
      double x=J.other==0 ? .5*(a.out[k]+a.out[n+k]) : .5*(a.out[k]-a.out[n+k]);
      double y=J.other==0 ? .5*(b.out[k]+b.out[n+k]) : .5*(b.out[k]-b.out[n+k]);
      pk=std::max(pk,std::abs(x-y));
    }
    // In Canopy any Mid or Side point, a bell too, moves the solver of the other half by a rounding step.
    const double limit=J.name.find("filter1")!=std::string::npos && J.name.find("with a bell")!=std::string::npos ? -110 : -120;
    report(finite(a.out) && db(pk)<limit,J.name,"other half changed by %.1f dBFS",db(pk));
  }
}

void clicks(const std::string& fx,Shard s){
    auto& S=signals();
    for(int rate:{48000,96000}) for(int res=0;res<3;res++) for(int eng:{1,0}) for(int sig=0;sig<3;sig++) if(s.mine()){
      const Signal* x=sig==2?&S.monobreak:sig?&S.drum:&S.dense; long n=x->n;
      // Extreme: Depth 100, Threshold -12, fastest Speed, no knee, 24 dB cap, shield off, 8 points of -36 dB.
      Params p{{1,100},{2,-12},{3,0},{12,0},{13,0},{14,24},{18,(double)res},{152,(double)eng}};
      for(int j=0;j<8;j++){ int k=24+4*j; p[k]=1; p[k+1]=150*std::pow(2.0,j*0.95); p[k+2]=-36; p[k+3]=j%3==0?40:j%3==1?.3:4; }
      Events ms{{0,p}}, st{{0,p}};
      long step=rate/5; int cyc=0;
      for(long t=step;t<n;t+=step,cyc++){   // every 200 ms: rotate channels, toggle one point, jump one frequency
        Params e,f;
        for(int j=0;j<8;j++) e[1001+j]=(j+cyc)%3;
        e[24+4*(cyc%8)]=(cyc/8)%2?2:1; f[24+4*(cyc%8)]=e[24+4*(cyc%8)];
        e[25+4*((cyc+3)%8)]=f[25+4*((cyc+3)%8)]=cyc%2?400.0:9000.0;
        ms[t+37]=e; st[t+37]=f;   // mid-hop
      }
      Case a{"ms",rate,128,x,ms,{}}, b{"st",rate,128,x,st,{}};
      auto ra=render(fx,a,false), rb=render(fx,b,false);
      long start=rate/2;
      const double sx=maxstep(x->x,n,start,n), sa=maxstep(ra.out,n,start,n), sb=maxstep(rb.out,n,start,n);
      // Static Mid/Side (same channels, no switching): the filter's own phase on transients, not a switch.
      Events stat{{0,p}}; for(int j=0;j<8;j++) stat[0][1001+j]=j%3;
      Case c3{"static",rate,128,x,stat,{}}; auto rc=render(fx,c3,false); const double ss=maxstep(rc.out,n,start,n);
      double hx=hfburst(x->x,n,start,n,rate), ha=hfburst(ra.out,n,start,n,rate), hb=hfburst(rb.out,n,start,n,rate);
      // Pass: no non-finite output, no sample step above the input's largest, no HF burst more than 3 dB above
      // the input's or the same automation with every point on Stereo.
      bool ok=finite(ra.out) && sa<=std::max(sx,ss)*1.0593 && 10*std::log10(ha/std::max(hx,hb))<3;
      char nm[64]; std::snprintf(nm,sizeof nm,"clicks %s r%d res%d %s",sig==2?"monobreak":sig?"drum":"dense",rate,res,eng?"Eff":"Live");
      report(ok,nm,"largest step: input %.1f, switching %.1f, no switching %.1f, all Stereo %.1f dBFS; burst %+.2f dB",db(sx),db(sa),db(ss),db(sb),10*std::log10(ha/std::max(hx,hb)));
    }
}

// Clicks around the switch, the steady state against a fresh start in the new setting, native against JSFX.
void switching(const std::string& js,const std::string& emb,Shard s){
  auto& S=signals();
  // 9.2 s at 48 kHz: dense, drum, dense.
  Signal longsig{2,3*S.dense.n,std::vector<double>(6*S.dense.n)};
  Signal longdrum=longsig;
  for(int c=0;c<2;c++) for(int k=0;k<3;k++){
    const Signal& a=k==1?S.drum:S.dense; const Signal& b=k==1?S.dense:S.drum;
    std::copy_n(a.x.data()+c*a.n,a.n,longsig.x.data()+c*longsig.n+k*a.n);
    std::copy_n(b.x.data()+c*b.n,b.n,longdrum.x.data()+c*longdrum.n+k*b.n);
  }
  for(int rate:{44100,48000,96000}) for(int eng:{1,0}) for(int a=0;a<3;a++) for(int b=0;b<3;b++) if(a!=b) for(int sig=0;sig<2;sig++) if(s.mine()){
    const Signal* x=sig?&longdrum:&longsig; long n=x->n;
    // Hard settings: Depth 100, Threshold -6, fast, 18 dB cap, three points.
    Params p{{1,100},{2,-6},{3,20},{12,0},{13,0},{14,18},{152,(double)eng},{18,(double)a},
             {24,1},{25,180},{26,-24},{27,2},{28,1},{29,3000},{30,-18},{31,8},{32,1},{33,9000},{34,-12},{35,1}};
    long t1=rate+37;   // 1 s, mid-hop
    Events sw{{0,p}}; sw[t1]={{18,(double)b}};
    Params pa=p, pb=p; pb[18]=b;
    auto ra=render(js,Case{"switch",rate,128,x,sw,{}},false);
    auto rn=render(emb,Case{"switch",rate,128,x,sw,{}},false);
    auto fa=render(js,Case{"static a",rate,128,x,Events{{0,pa}},{}},false);
    auto fb=render(js,Case{"fresh b",rate,128,x,Events{{0,pb}},{}},false);
    long st=rate/2;
    double sx=maxstep(x->x,n,st,n), ss=std::max(maxstep(fa.out,n,st,n),maxstep(fb.out,n,st,n)), sa=maxstep(ra.out,n,st,n);
    double hx=hfburst(x->x,n,st,n,rate), hs=std::max(hfburst(fa.out,n,st,n,rate),hfburst(fb.out,n,st,n,rate)), ha=hfburst(ra.out,n,st,n,rate);
    // Around the switch only: 50 ms before to 300 ms after.
    long w0=t1-rate/20, w1=t1+rate*3/10;
    double sw_step=maxstep(ra.out,n,w0,w1), ref_step=std::max({maxstep(fa.out,n,w0,w1),maxstep(fb.out,n,w0,w1),maxstep(x->x,n,w0,w1)});
    double hsw=hfburst(ra.out,n,w0,w1,rate), href=std::max({hfburst(fa.out,n,w0,w1,rate),hfburst(fb.out,n,w0,w1,rate),hfburst(x->x,n,w0,w1,rate)});
    double null=db(peakdiff(ra.out,fb.out,n,n-rate/2)), native=db(peakdiff(ra.out,rn.out,n,0));
    bool ok=sa<=std::max(sx,ss)*1.0593 && 10*std::log10(ha/std::max(hx,hs))<3 && sw_step<=ref_step*1.0593 && 10*std::log10(hsw/href)<3
      && null<-120 && native<-140;
    char nm[96]; std::snprintf(nm,sizeof nm,"Resolution %d->%d while playing r%d %s %s",a,b,rate,eng?"Eff":"Live",sig?"drum":"dense");
    report(ok && finite(ra.out),nm,"step %.1f vs %.1f dBFS, burst %+.2f dB, settles to a fresh start within %.1f dBFS, native vs JSFX %.1f dBFS, delay %d",db(sw_step),db(ref_step),10*std::log10(hsw/href),null,native,ra.pdc);
  }
  // Heron deliberately tapers out below 150 Hz and needs an active point.
  // Keep the 110 Hz dry click probe and also require deep compression on
  // an in-band tone. Exercise both implementations with transport running.
  const ysfx_time_info_t play{120,1,0,0,{4,4}};
  for(int rate:{44100,48000,96000}) for(int eng:{1,0}) for(int a=0;a<3;a++) for(int b=0;b<4;b++) if(a!=b && (b<3 || eng==1)) if(s.mine()){
    const long n=2*rate/128*128,t1=rate+37;
    const int delay=(int)std::lround(.003*rate), expected=b==3?0:eng*delay;
    const auto level=[&](const Audio& x){ return 10*std::log10(hfburst(x,n,t1-rate/20,t1+rate*3/10,rate)+1e-30); };
    double burst=-999,dry=-999,cut=0,parity=-999,dry_error=0;
    bool ok=true;
    for(int active:{0,1}){
      const int hz=active?440:110;
      Audio tone(2*n);
      for(long i=0;i<n;i++) tone[i]=tone[n+i]=.5*std::sin(2*M_PI*hz*i/rate);
      auto render_tone=[&](const std::string& path){
        Fx e(path);
        for(auto [k,v]:Params{{1,100},{2,-12},{3,20},{4,0},{12,0},{13,0},{14,24},{152,(double)eng},{18,(double)a},
                              {24,(double)active},{25,(double)hz},{26,-24},{27,4},{28,0},{32,0}}) e.set(k,v);
        ysfx_set_time_info(e.p,&play); e.start(rate,128);
        Audio y=tone;
        for(long i=0;i<n;i+=128){
          if(t1>=i && t1<i+128) e.set(b==3?152:18,b==3?0:b);
          double* q[2]={y.data()+i,y.data()+n+i}; e.run(q,2,128);
          ok &= e.delay()==(i+128>t1?expected:eng*delay);
        }
        ok &= finite(y);
        for(int ch=0;ch<2;ch++) for(long i=n-rate/4;i<n;i++){
          if(active) cut=std::max(cut,std::abs(y[ch*n+i]));
          else dry_error=std::max(dry_error,std::abs(y[ch*n+i]-tone[ch*n+i-expected]));
        }
        double& high=active?burst:dry;
        high=std::max(high,level(y));
        return y;
      };
      auto ys=render_tone(js),yn=render_tone(emb);
      parity=std::max(parity,db(peakdiff(ys,yn,n,0)));
    }
    const std::string nm="tone "+(b<3?"Resolution "+std::to_string(a)+"->"+std::to_string(b)+(eng?" Eff":" Live"):"Efficient->Live res"+std::to_string(a))+" while playing r"+std::to_string(rate);
    report(ok && cut<.25 && burst<-40 && dry<-40 && dry_error==0 && parity<-140,nm,
           "440 Hz burst %+.1f dB, cut to %.1f dBFS, 110 Hz burst %+.1f dB, dry error %.1f dBFS, native vs JSFX %.1f dBFS, PDC %s",
           burst,db(cut),dry,db(dry_error),parity,ok?"ok":"check");
  }
  // With the transport running, both directions must change delay on the requested block.
  for(int rate:{44100,48000,96000}) for(int from:{1,0}) for(int a=0;a<3;a++) for(int b:{a,(a+1)%3}) for(int sig=0;sig<2;sig++) if(s.mine()){
    const Signal* x=sig?&longdrum:&longsig; long n=x->n; int to=1-from;
    Params p{{1,100},{2,-6},{3,20},{12,0},{13,0},{14,18},{152,(double)from},{18,(double)a},
             {24,1},{25,180},{26,-24},{27,2},{28,1},{29,3000},{30,-18},{31,8},{32,1},{33,9000},{34,-12},{35,1}};
    Params pb=p; pb[152]=to; pb[18]=b;
    long t1=rate+37;
    int stopped=-1;
    auto raw=[&](const std::string& fx,const Params& start,bool sw,std::vector<int>& pdcs){
      Fx e(fx); for(auto& [k,v]:start) e.set(k,v); ysfx_set_time_info(e.p,&play); e.start(rate,128);
      std::vector<double> y(x->x); pdcs.assign(n/128,0);
      for(long i=0;i+128<=n;i+=128){ if(sw && t1>=i && t1<i+128){ e.set(152,to); e.set(18,b); }
        double* q[2]={y.data()+i,y.data()+n+i}; e.run(q,2,128); pdcs[i/128]=e.delay(); }
      ysfx_time_info_t stop{120,0,0,0,{4,4}}; ysfx_set_time_info(e.p,&stop);
      Audio z(256,0.0); double* q[2]={z.data(),z.data()+128}; e.run(q,2,128); stopped=e.delay();
      return y; };
    std::vector<int> pd, pf, pn;
    auto ys=raw(js,p,true,pd); const int after=stopped; auto yn=raw(emb,p,true,pn); const int after_native=stopped; auto yf=raw(js,pb,false,pf);
    Params pa=p; std::vector<int> pq; auto ya=raw(js,pa,false,pq);
    const int d0=pq[0], d1=pf[0];
    // v1 Heron updates reported PDC immediately on Eff (0.003*sr) <-> Live (0).
    const int dend=pd.back();
    bool delay_ok=dend==d1 && after==d1 && after_native==d1 && pd==pn;
    for(size_t i=0;i<pd.size();++i) delay_ok &= pd[i]==(i<size_t(t1/128)?d0:d1);
    // Steady state against a fresh start in the new settings, aligned by each render's final delay.
    double nul=0; for(int c=0;c<2;c++) for(long i=n-rate/2-std::max(dend,d1);i+std::max(dend,d1)<n;i++) nul=std::max(nul,std::abs(ys[c*n+i+dend]-yf[c*n+i+d1]));
    long st=rate/2, w0=t1-rate/20, w1=t1+rate*3/10;
    double sw_step=maxstep(ys,n,w0,w1), ref_step=std::max({maxstep(ya,n,w0,w1),maxstep(yf,n,w0,w1),maxstep(x->x,n,w0,w1)});
    double hsw=hfburst(ys,n,w0,w1,rate), href=std::max({hfburst(ya,n,w0,w1,rate),hfburst(yf,n,w0,w1,rate),hfburst(x->x,n,w0,w1,rate)});
    // Length of the dip: samples around the switch quieter than -60 dB below the input's level there.
    long quiet=0; for(long i=w0;i<w1;i++) quiet+=std::abs(ys[i])<1e-3*std::abs(x->x[i>dend?i-dend:0])+1e-9;
    const double native=db(peakdiff(ys,yn,n,0)), null=db(nul);
    // Eff<->Live switches between dual-window (0.003*sr) and causal (0) Heron paths; verify immediate PDC, no clicks/burst, and strict JSFX==native parity.
    // Switching partway through a hop must not permanently move the
    // analysis grid. Compare the last half-second after detector settling.
    bool ok=delay_ok && sw_step<=ref_step*1.0593 && 10*std::log10(hsw/href)<3 && native<-140 && null<-140;
    char nm[96]; std::snprintf(nm,sizeof nm,"engine %s->%s res%d->%d while playing r%d %s",from?"Eff":"Live",to?"Eff":"Live",a,b,rate,sig?"drum":"dense");
    report(ok && finite(ys),nm,"delay %d -> %d, stopped %d (fresh %d), step %.1f vs %.1f dBFS, burst %+.2f dB, quiet samples %ld, %s within %.1f dBFS, native vs JSFX %.1f dBFS",d0,dend,after,d1,db(sw_step),db(ref_step),10*std::log10(hsw/href),quiet,"settles to a fresh start",null,native);
  }
  // Stress: Resolution changes every 150-450 ms (some back before the switch completes), extreme settings, mid-hop.
  for(int rate:{48000,96000}) for(int eng:{1,0}) for(int sig=0;sig<2;sig++) if(s.mine()){
    const Signal* x=sig?&longdrum:&longsig; long n=x->n;
    Params p{{1,100},{2,-12},{3,0},{12,0},{13,0},{14,24},{152,(double)eng},{18,1}};
    for(int j=0;j<8;j++){ int k=24+4*j; p[k]=1; p[k+1]=150*std::pow(2.0,j*0.95); p[k+2]=-36; p[k+3]=j%3==0?40:j%3==1?.3:4; }
    Events ev{{0,p}}; uint32_t seed=5; long t=rate/2; int r=1;
    while(t<n-rate/2){ seed=1664525u*seed+1013904223u; t+=rate*(150+seed%300)/1000; r=(r+1+(seed>>9)%2)%3; ev[t+37]={{18,(double)r}}; }
    auto ra=render(js,Case{"stress",rate,128,x,ev,{}},false), rn=render(emb,Case{"stress",rate,128,x,ev,{}},false);
    double sx=maxstep(x->x,n,rate/2,n), ss=0, hs=0;
    for(int k=0;k<3;k++){ Params q=p; q[18]=k; auto f=render(js,Case{"static",rate,128,x,Events{{0,q}},{}},false); ss=std::max(ss,maxstep(f.out,n,rate/2,n)); hs=std::max(hs,hfburst(f.out,n,rate/2,n,rate)); }
    double sa=maxstep(ra.out,n,rate/2,n), ha=hfburst(ra.out,n,rate/2,n,rate), hx=hfburst(x->x,n,rate/2,n,rate);
    double native=db(peakdiff(ra.out,rn.out,n,0));
    bool ok=finite(ra.out) && sa<=std::max(sx,ss)*1.0593 && 10*std::log10(ha/std::max(hx,hs))<3 && native<-140;
    char nm[96]; std::snprintf(nm,sizeof nm,"Resolution stress r%d %s %s",rate,eng?"Eff":"Live",sig?"drum":"dense");
    report(ok,nm,"%zu changes, step %.1f vs %.1f dBFS, burst %+.2f dB, native vs JSFX %.1f dBFS",ev.size()-1,db(sa),db(std::max(sx,ss)),10*std::log10(ha/std::max(hx,hs)),native);
  }
}

// Lift. Off is covered by the identity sweep. Here: on, both engines agree, no delay, quiet parts come up by at most
// the set amount, loud parts and noise stay, and switching it neither clicks nor leaves anything behind.
void lift(const std::string& js,const std::string& native,Shard s){
  auto& S=signals();
  constexpr int key=1100;
  // 1. Script and native, with and without cuts, on every signal, while Lift moves.
  const std::vector<std::pair<const char*,const Signal*>> sets{{"dense",&S.dense},{"drum",&S.drum},{"golden",&S.golden},{"mono to stereo",&S.monobreak},{"hiss",&S.hiss}};
  for(int rate:{44100,48000,96000}) for(int eng:{0,1}) for(auto& [name,sig]:sets) for(int cut:{0,1}) if(s.mine()){
    Params p=cut ? bank_preset(18) : Params{{2,28},{4,0}}; p[152]=eng; p[key]=6;
    const long n=sig->n; Case c{"Lift "+std::string(name)+" r"+std::to_string(rate)+(eng?" Eff":" Live")+(cut?" with cuts":" alone"),rate,128,sig,{{0,p}},{}};
    c.ev[n/3+5]={{key,2.5}}; c.ev[n/2+17]={{key,9}}; c.ev[2*n/3+3]={{key,0}};
    const auto a=render(js,c),b=render(native,c); Case off=c; off.ev={{0,p}}; off.ev[0][key]=0; const auto o=render(js,off);
    const double null=db(peakdiff(a.out,b.out,n,0));
    // No quiet part to lift. The golden signal is too short at 96 kHz: half a second to learn the voice.
    const bool steady=sig==&S.dense || sig==&S.monobreak || sig==&S.hiss || (sig==&S.golden && rate==96000);
    double most=0; for(size_t i=0;i<a.out.size();i++) most=std::max(most,std::abs(a.out[i]-o.out[i]));
    report(finite(a.out) && finite(b.out) && a.pdc==o.pdc && b.pdc==o.pdc && null<(cut ? -140 : -250) && (most>0 || steady),c.name,"null %.1f dBFS, delay %d as without Lift, changes the sound by up to %.1f dBFS",null,a.pdc,db(most)); }
  // 2. A loud note, then the same note quieter: how far it comes up, for each amount.
  for(int rate:{44100,48000,96000}) for(double hz:{150.,450.,1000.,3000.}) for(double amount:{3.,9.}) if(s.mine()){
    const long n=6L*rate/128*128; Signal x{2,n,std::vector<double>(2*n)}; std::string shown; bool ok=true; double top=0;
    for(double down:{0.,2.,20.,45.}){
      for(long i=0;i<n;i++){ const double t=double(i)/rate; const double a=t<1 ? 1 : t<1.5 ? 0 : t<3 ? 1 : std::pow(10.,-down/20);
        x.x[i]=x.x[n+i]=.2*a*(std::sin(2*M_PI*hz*t)+(hz>1100 ? std::sin(2*M_PI*220*t) : 0)); }   // a high tone alone counts as an s sound
      const auto y=render(js,Case{"level",rate,128,&x,{{0,{{2,28},{4,0},{152,0},{key,amount}}}},{}},false);
      double in=0,out=0; for(long i=(long)(3.6*rate);i<(long)(3.9*rate);i++){ in+=x.x[i]*x.x[i]; out+=y.out[i]*y.out[i]; }
      const double up=10*std::log10(out/in); shown+=(shown.empty()?"":", ")+std::to_string((int)down)+" dB down "+std::to_string(up).substr(0,5);
      ok&=up<=amount+.001 && (down<=2 || down>=45 ? up<.05 && up>-.3 : up>.5*amount); top=std::max(top,up); }
    report(ok,"Lift level "+std::to_string((int)hz)+" Hz, at most "+std::to_string((int)amount)+" dB r"+std::to_string(rate),"%s",shown.c_str()); }
  // 3. Noise alone, and noise in the gaps of a voice, stays where it is.
  for(int rate:{44100,48000,96000}) for(double floor_db:{-75.,-60.,-48.,-40.}) if(s.mine()){
    const long n=12L*rate/128*128; const auto v=voice(n,rate,false,7); Signal x{2,n,std::vector<double>(2*n)}; std::mt19937 g(3); std::normal_distribution<double> N(0,1);
    const auto gap=[&](double t){ const double u=std::fmod(t,2.); return u<1.2 ? std::min(1.,std::min(u,1.2-u)/.03) : 0.; };
    for(long i=0;i<n;i++){ const double q=v[i]*gap(double(i)/rate), k=std::pow(10.,floor_db/20); x.x[i]=q+k*N(g); x.x[n+i]=q+k*N(g); }
    const auto y=render(js,Case{"noise",rate,128,&x,{{0,{{2,28},{4,0},{152,0},{key,9.}}}},{}},false);
    double worst=0; for(int w=0;w<6;w++){ double in=0,out=0; for(long i=(long)((2*w+1.5)*rate);i<(long)((2*w+1.95)*rate);i++){ in+=x.x[i]*x.x[i]; out+=y.out[i]*y.out[i]; } worst=std::max(worst,10*std::log10(out/in)); }
    report(worst<.05,"Lift leaves noise at "+std::to_string((int)floor_db)+" dBFS alone r"+std::to_string(rate),"largest rise in six pauses %.4f dB",worst); }
  // 4. On, moved and off again on a held quiet note: no click, and afterwards exactly the sound of never having used it.
  for(int rate:{44100,48000,96000}) for(int eng:{0,1}) if(s.mine()){
    const long n=8L*rate/128*128; Signal x{2,n,std::vector<double>(2*n)};
    for(long i=0;i<n;i++){ const double t=double(i)/rate; const double e=t<1.5 ? .3 : .3*std::pow(10.,-18*std::min(1.,(t-1.5)/.05)/20); x.x[i]=x.x[n+i]=e*std::sin(2*M_PI*330*t); }
    const long a0=2*rate,b0=6*rate; Events ev{{0,{{2,28},{4,0},{152,(double)eng}}}};
    for(int k=0;k<12;k++) ev[a0+k*rate/4+11]={{key,k%2 ? 0. : k%3 ? 9. : 4.}};
    const auto never=render(js,Case{"never",rate,128,&x,{{0,ev[0]}},{}},false);
    const Case c{"switched",rate,128,&x,ev,{}}; const auto y=render(js,c),z=render(native,c);
    const double burst=10*std::log10(hfburst(y.out,n,a0,b0,rate)+1e-30), held=10*std::log10(hfburst(x.x,n,rate/2,rate,rate)+1e-30);
    bool same=true; for(int c=0;c<2;c++) for(long i=7*rate;i<n-rate/10;i++) same&=y.out[c*n+i]==never.out[c*n+i];
    report(same && burst<=std::max(held,-80.) && peakdiff(y.out,z.out,n,0)<1e-12,"Lift switched on a held note r"+std::to_string(rate)+(eng?" Eff":" Live"),
      "burst %.1f dB (the loud part of the note itself %.1f), afterwards %s",burst,held,same?"bit for bit as before":"DIFFERENT"); }
  // 5. A loud hit out of a quiet lifted stretch is not pushed up.
  for(int rate:{44100,48000,96000}) for(double hz:{110.,220.,1000.,4000.}) if(s.mine()){
    const long n=5L*rate/128*128; Signal x{2,n,std::vector<double>(2*n)};
    for(long i=0;i<n;i++){ const double t=double(i)/rate, a=t<1.5 ? 1 : t<2 ? 0 : t<3 ? .1 : 1; x.x[i]=x.x[n+i]=.25*a*(std::sin(2*M_PI*hz*t)+(hz>1100 ? .5*std::sin(2*M_PI*220*t) : 0)); }
    const auto y=render(js,Case{"hit",rate,128,&x,{{0,{{2,28},{4,0},{152,0},{key,9.}}}},{}},false);
    double in=0,out=0; for(long i=3L*rate;i<(long)(3.02*rate);i++){ in=std::max(in,std::abs(x.x[i])); out=std::max(out,std::abs(y.out[i])); }
    report(db(out/in)<.75,"Lift lets go of a sudden hit "+std::to_string((int)hz)+" Hz r"+std::to_string(rate),"peak %+.2f dB",db(out/in)); }
  // 6. One long sung line, loud and quiet by turns, without a breath: it keeps coming up. One broken sample is forgotten.
  for(int rate:{44100,48000,96000}) for(double broken:{0.,1e6}) if(s.mine()){
    const long n=20L*rate/128*128; Signal x{2,n,std::vector<double>(2*n)};
    for(long i=0;i<n;i++){ const double t=double(i)/rate, u=std::fmod(t,1.), a=std::pow(10.,-12*std::clamp(std::min((u-.6)/.02,(1-u)/.02),0.,1.)/20); x.x[i]=x.x[n+i]=.2*a*std::sin(2*M_PI*330*t); }
    if(broken>0) x.x[2L*rate+rate/3]=x.x[n+2L*rate+rate/3]=broken;
    const auto y=render(js,Case{"line",rate,128,&x,{{0,{{2,28},{4,0},{152,0},{key,6.}}}},{}},false);
    double least=99,most=-99; for(int k=broken>0 ? 16 : 2;k<20;k++){ double in=0,out=0; for(long i=(long)((k+.75)*rate);i<(long)((k+.95)*rate);i++){ in+=x.x[i]*x.x[i]; out+=y.out[i]*y.out[i]; }
      const double up=10*std::log10(out/in); least=std::min(least,up); most=std::max(most,up); }
    report(least>4 && most<6,std::string(broken>0 ? "Lift forgets one broken sample" : "Lift holds through a long line")+" r"+std::to_string(rate),"a part 12 dB down comes up by %.2f to %.2f dB",least,most); }
  // 7. Playback starts afresh: a loud passage played before the stop does not decide how a quiet one comes up after it.
  for(int rate:{44100,48000,96000}) for(int which:{0,1}) if(s.mine()){
    const long part=2L*rate/128*128, rest=(long)(.5*rate)/128*128, n=2*part+rest; Audio out[2];
    for(int loud:{0,1}){
      Fx e(which ? native : js); for(auto [k,v]:Params{{2,28},{4,0},{152,0},{key,9.},{key+31,100}}) e.set(k,v);
      Audio& y=out[loud]; y.assign(2*n,0); e.start(rate,128);
      for(long i=0;i<n;i++){ const double a=i<part ? .4*loud : i<part+rest ? 0 : .05; y[i]=y[n+i]=a*std::sin(2*M_PI*330*double(i)/rate); }
      for(long i=0;i<n;i+=128){ const ysfx_time_info_t t{120,i<part || i>=part+rest ? 1u : 0u,0,0,{4,4}}; ysfx_set_time_info(e.p,&t); double* q[2]={y.data()+i,y.data()+n+i}; e.run(q,2,128); } }
    double worst=0; for(int c=0;c<2;c++) for(long i=part+rest;i<n;i++) worst=std::max(worst,std::abs(out[0][c*n+i]-out[1][c*n+i]));
    report(db(worst)<-200,std::string("Lift starts afresh with playback r")+std::to_string(rate)+(which ? " native" : " JSFX"),"a loud passage before the stop changes the next one by %.1f dBFS",db(worst)); }
  // 8. Saturation: both engines agree while everything moves, and its harmonics stay out of a peak that is held down.
  const auto sat=[](Params p,double v){ for(int i=0;i<6;i++) p[key+30+i]=v; return p; };
  for(int rate:{44100,48000,96000}) for(int eng:{0,1}) if(s.mine()){
    const long n=8L*rate/128*128; Signal x{2,n,std::vector<double>(2*n)};
    for(long i=0;i<n;i++){ const double t=double(i)/rate, a=t<1.5 ? .2 : .03, held=.05*std::sin(2*M_PI*1300*t);
      x.x[i]=a*std::sin(2*M_PI*650*t)+held; x.x[n+i]=a*std::sin(2*M_PI*430*t)+held; }
    const Params p{{1,100},{2,20},{4,0},{152,(double)eng},{24,1},{25,1300},{26,-30},{27,3},{key,6}};
    const auto line=[&](const Audio& y,int c,double hz){ double re=0,im=0;
      for(long i=n-rate;i<n;i++){ const double w=(1-std::cos(2*M_PI*double(i-n+rate)/rate))*2/rate, q=2*M_PI*hz*double(i)/rate; re+=w*y[c*n+i]*std::cos(q); im+=w*y[c*n+i]*std::sin(q); }
      return db(std::hypot(re,im)); };
    const auto clean=render(js,Case{"clean",rate,128,&x,{{0,p}},{}},false), full=render(js,Case{"full",rate,128,&x,{{0,sat(p,100)}},{}},false);
    const double held=line(full.out,0,1300)-line(clean.out,0,1300), third=line(full.out,0,1950), other=line(full.out,1,860);
    // 860 Hz sits inside the ±7-bin sat_held window of the 1300 Hz cut skirt (and at 44.1 kHz also within ±7 bins
    // of the 710.6 Hz ridge from the stereo-linked 650 Hz cut), so Draw's held-peak cap intentionally keeps it down.
    Case m{"moves",rate,128,&x,{{0,sat(p,100)}},{}}; m.ev[n/4+5]={{key+31,20},{key+36,100},{key+4,6}}; m.ev[n/2+17]={{key+10,900},{key+36,0},{key+4,-6}}; m.ev[5*n/8+3]=sat({},0); m.ev[3*n/4+9]=sat({{key,9},{key+4,0}},70);
    const auto a=render(js,m),b=render(native,m); const double null=db(peakdiff(a.out,b.out,n,0));
    report(finite(a.out) && finite(b.out) && null<-140 && std::abs(held)<.25 && third>line(clean.out,0,1950)+20 && other<-100,"Lift Saturation r"+std::to_string(rate)+(eng?" Eff":" Live"),
      "script against native %.1f dBFS while it moves. The peak held at 1300 Hz changes by %+.3f dB, free harmonic at 1950 Hz comes up to %.1f dBFS, capped 860 Hz stays at %.1f dBFS",null,held,third,other);
    // Held-peak cap directly: 2*480 = 960 Hz lands where sat_allow is open (no tone/ridge nearby) but sat_held > 12 dB
    // from the Q=2 cut at 1300 Hz at every sample rate. Cap must admit the floor-bounded signal yet keep it below -95 dBFS.
    Signal hx{2,n,std::vector<double>(2*n)};
    for(long i=0;i<n;i++){ const double t=double(i)/rate, amp=t<1.5 ? .2 : .03, peak=.05*std::sin(2*M_PI*1300*t);
      hx.x[i]=hx.x[n+i]=amp*std::sin(2*M_PI*480*t)+peak; }
    const Params hp{{1,100},{2,20},{4,0},{152,(double)eng},{24,1},{25,1300},{26,-30},{27,2},{key,6}};
    const auto hclean=render(js,Case{"cap_clean",rate,128,&hx,{{0,hp}},{}},false), hfull=render(js,Case{"cap_full",rate,128,&hx,{{0,sat(hp,100)}},{}},false);
    const double hheld=line(hfull.out,0,1300)-line(hclean.out,0,1300), cap960=line(hfull.out,0,960), clean960=line(hclean.out,0,960);
    report(finite(hfull.out) && std::abs(hheld)<.25 && cap960>clean960+20 && cap960<-95,"Lift Saturation held-peak cap r"+std::to_string(rate)+(eng?" Eff":" Live"),
      "960 Hz capped at %.1f dBFS (clean %.1f dBFS), peak held at 1300 Hz changes by %+.3f dB",cap960,clean960,hheld); }
}

// The old script saves, the new one loads: every setting kept, new settings at their defaults, the same audio.
void upgrade(const std::string& before,const std::string& now){
  const int old_count=[&]{ Fx a(before); int n=0; while(n<385 && ysfx_slider_exists(a.p,n)) n++; return n; }();
  std::mt19937 g(4); auto pick=[&](double lo,double hi){ return std::uniform_real_distribution<double>(lo,hi)(g); };
  for(int project=0;project<6;project++){
    Fx a(before),b(now);
    // A busy project: every control moved, 8 points, both engines and all Resolutions over the six projects.
    for(int i=0;i<old_count;i++){ ysfx_slider_range_t r; ysfx_slider_get_range(a.p,i,&r);
      double v=pick(r.min,r.max); if(ysfx_slider_is_enum(a.p,i)) v=std::floor(v+.5); else v=(float)v;
      ysfx_slider_set_value(a.p,i,i>=23 && i<151 && (i-23)%4==0 ? (i-23)/4<8 : i==22||i==152 ? 0 : i==17 ? project%3 : i==151 ? project%2 : i==1 ? -3 : i==4 ? 100 : v); }
    // Load the project stopped, then start playback. ysfx defaults to playing.
    // A running instance deliberately defers a Lookahead edit until restart.
    const ysfx_time_info_t stopped{120,0,0,0,{4,4}}, playing{120,1,0,0,{4,4}};
    ysfx_set_time_info(a.p,&stopped); ysfx_set_time_info(b.p,&stopped);
    a.start(48000,128); b.start(48000,128);
    auto* st=ysfx_save_state(a.p); require(st,"save the old state");
    // Our source fixture is always JSFX. Starting at 1.2 its Filter type
    // follows the shared controls. Native inserts 32 Max cut slots there.
    const bool native=old_count==251 && ysfx_slider_exists(b.p,282);
    if(native){
      require(std::string(ysfx_slider_get_name(a.p,250))=="Filter type" &&
              std::string(ysfx_slider_get_name(b.p,282))=="Filter type","Filter type layout");
      for(uint32_t j=0;j<st->slider_count;++j)
        if(st->sliders[j].index==250) st->sliders[j].index=282;
    }
    require(ysfx_load_state(b.p,st),"load the old state"); ysfx_state_free(st);
    int wrong=0; for(int i=0;i<385;i++) if(ysfx_slider_exists(b.p,i)){ ysfx_slider_range_t r; ysfx_slider_get_range(b.p,i,&r);
      const int from=native && i==282 ? 250 : i;
      const bool saved=from<old_count && !(native && i==250);
      wrong+=ysfx_slider_get_value(b.p,i)!=(saved ? ysfx_slider_get_value(a.p,from) : r.def); }
    ysfx_set_time_info(a.p,&playing); ysfx_set_time_info(b.p,&playing);
    const Signal& x=signals().dense; const long n=x.n; Audio y(x.x),z(x.x); int da=0,db_=0;
    for(long i=0;i+128<=n;i+=128){ double* p[2]={y.data()+i,y.data()+n+i}; double* q[2]={z.data()+i,z.data()+n+i}; a.run(p,2,128); b.run(q,2,128); da=a.delay(); db_=b.delay(); }
    double peak=0; const long shift=std::max(da,db_); for(int c=0;c<2;c++) for(long i=0;i+shift<n-128;i++) peak=std::max(peak,std::abs(y[c*n+i+da]-z[c*n+i+db_]));
    report(wrong==0 && da==db_ && finite(y) && finite(z) && db(peak)<-120,"project "+std::to_string(project+1)+" from a "+std::to_string(old_count)+"-parameter version","%d settings differ, audio differs by %.1f dBFS, delay %d -> %d",wrong,db(peak),da,db_); } }
}

int main(int argc,char** argv) try {
  const std::string cmd=argc>2 ? argv[1] : "";
  const bool two=cmd=="lift" || cmd=="steepness" || cmd=="edge" || cmd=="shelf" || cmd=="identity" || cmd=="null" || cmd=="several" || cmd=="switch" || cmd=="upgrade";
  require(argc>(two?3:2),"usage: see the top of sweep.cpp");
  const std::string last=argc>(two?4:3) ? argv[two?4:3] : "0/1"; const auto slash=last.find('/');
  const Shard s{std::stoi(last),std::stoi(last.substr(slash+1))};
  if(cmd=="identity") identity(argv[2],argv[3],s);
  else if(cmd=="steepness") steepness(argv[2],argv[3],s);
  else if(cmd=="lift") lift(argv[2],argv[3],s);
  else if(cmd=="edge"){ edge(argv[2],argv[3],s); lower(argv[2],argv[3],s); }
  else if(cmd=="shelf") shelf(argv[2],argv[3],s),shelf_feel(argv[2],argv[3],s);
  else if(cmd=="several") several(argv[2],argv[3],s);
  else if(cmd=="null") null(argv[2],argv[3],s);
  else if(cmd=="isolation") isolation(argv[2],s);
  else if(cmd=="other") other(argv[2],s);
  else if(cmd=="clicks") clicks(argv[2],s);
  else if(cmd=="switch") switching(argv[2],argv[3],s);
  else if(cmd=="upgrade") upgrade(argv[2],argv[3]);
  else require(false,"unknown command "+cmd);
  return failures?1:0;
} catch(const std::exception& e){ std::printf("FAIL %s | stopped\n",e.what()); return 2; }
