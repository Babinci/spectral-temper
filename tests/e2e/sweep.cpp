// SPDX-License-Identifier: GPL-3.0-or-later
// Audio sweeps on synthetic signals. Every command prints one line per case, "PASS name | numbers" or
// "FAIL name | numbers", and takes a shard so tools/gate can spread the work over the processor cores.
//   sfs_sweep identity  <baseline.jsfx> <candidate.jsfx> <shard/shards>   Canopy and Swallow: audio and cut bit-identical to the baseline
//   sfs_sweep original  <original.jsfx> <candidate.jsfx> <shard/shards>   Heron: bit-identical to the filter it was made from
//   sfs_sweep bass      <original.jsfx> <candidate.jsfx> <shard/shards>   Heron in the bass: past Max cut by as much as that filter, not more
//   sfs_sweep fresh     <baseline.jsfx> <candidate.jsfx> <shard/shards>   the same for a new copy with its own start values
//   sfs_sweep steepness <script.jsfx> <native.jsfx> <shard/shards>      point falloff and channel encoding
//   sfs_sweep edge      <script.jsfx> <native.jsfx> <shard/shards>        shelf movement and channel encoding
//   sfs_sweep shelf     <script.jsfx> <native.jsfx> <shard/shards>        a shelf point: level, Max cut, Sharp, Edge, drawn = heard
//   sfs_sweep several   <script.jsfx> <native.jsfx> <shard/shards>        many shelves, Low to High while playing, curve = sound
//   sfs_sweep bells     <script.jsfx> <native.jsfx> <shard/shards>        Heron bells that overlap or move: Max cut, curve = sound, no click
//   sfs_sweep hand      <script.jsfx> <native.jsfx> <shard/shards>        Sharpness on two shelves, controls that move while sound plays, Link 0%
//   sfs_sweep null      <script.jsfx> <native.jsfx> <shard/shards>        native kernels equal the JSFX
//   sfs_sweep bits      <fx> <shard/shards>    a fingerprint of every sample, cut and delay, to compare two builds of the native engine
//   sfs_sweep isolation <fx> <shard/shards>    a Mid point leaves the side alone, a Side point the mid
//   sfs_sweep other     <fx> <shard/shards>    removing a Mid or Side point never changes the other half
//   sfs_sweep clicks    <fx> <shard/shards>    live channel, point and frequency switching on extreme settings
//   sfs_sweep switch    <script.jsfx> <native.jsfx> <shard/shards>        Resolution and engine changes while playing
//   sfs_sweep upgrade   <old.jsfx> <new.jsfx> <original.jsfx>  a project saved by an earlier release loads with the same sound, Heron with the original's
#include "cases.h"
#include <array>
#include <cstdio>
#include <tuple>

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

// Heron owes its sound to the filter it was made from, Canopy and Swallow to the last release.
void identity(const std::string& a,const std::string& b,const std::vector<int>& filters,Shard s){
  // Settings a case leaves alone keep the reference's defaults, so a new default is not a change of sound.
  Fx old(a); Params defaults; for(int i=0;i<250;i++) if(ysfx_slider_exists(old.p,i)) defaults[i+1]=ysfx_slider_get_value(old.p,i);
  old.start(48000,512); const double* saved=old.var("depth_curve"); const double behaviour=saved?*saved:0;
  const char* names[]={"Heron","Canopy","Swallow"};
  for(const auto& one:all_cases()) for(int filter:filters) if(s.mine()){
    Case c=one; c.name=names[filter]+(" "+one.name); c.ev[0][251]=filter; for(auto& [k,v]:defaults) c.ev[0].emplace(k,v);
    // A project of the reference keeps its Depth behaviour, so it also keeps its sound.
    Case was=c; if(!filter && !c.ev[0][152]) for(auto& [at,set]:was.ev) set[186]=0;   // since 1.6 Live has no delay, whatever Lookahead says
    const auto x=render(a,was),y=render(b,c,true,behaviour);
    double peak=0,gr=0; for(size_t k=0;k<x.out.size();k++) peak=std::max(peak,std::abs(x.out[k]-y.out[k]));
    const bool same=x.gr.size()==y.gr.size(); if(same) for(size_t k=0;k<x.gr.size();k++) gr=std::max(gr,std::abs(x.gr[k]-y.gr[k]));
    const bool ok=finite(y.out) && x.out==y.out && same && x.gr==y.gr;
    report(ok,c.name,"peak difference %.1f dBFS, cut difference %.3g dB, delay %d -> %d",db(peak),same?gr:-1.,x.pdc,y.pdc); } }
// In the bass Heron passes Max cut, because the filter it was made from does. The excess may not grow. One line per note, limit and Resolution.
void bass(const std::string& a,const std::string& b,Shard s){
  const int rate=48000,n=2*rate; Fx old(a); Params defaults; for(int i=0;i<250;i++) if(ysfx_slider_exists(old.p,i)) defaults[i+1]=ysfx_slider_get_value(old.p,i);
  old.start(rate,512); const double* saved=old.var("depth_curve"); const double behaviour=saved?*saved:0; const char* names[]={"Low","Balanced","High"};
  for(int cap:{3,18,24}) for(int hz:{35,50,76,105,150,215,290}) for(int res:{0,1,2}) if(s.mine()){
    Signal in{2,n,std::vector<double>(2*n)}; std::mt19937 g(5); std::normal_distribution<double> N(0,1); for(int i=0;i<n;i++) in.x[i]=in.x[n+i]=.12*std::sin(2*M_PI*hz*i/rate)+.002*N(g);
    const auto cut=[&](const Audio& y){ double p=0,q=0,P=0,Q=0; for(int i=rate;i<n;i++){ const double t=2*M_PI*hz*i/rate; p+=y[i]*std::sin(t); q+=y[i]*std::cos(t); P+=in.x[i]*std::sin(t); Q+=in.x[i]*std::cos(t); } return db(std::hypot(P,Q)/std::hypot(p,q)); };
    double was=-99,now=-99,grown=-99,peak=0; bool sane=true;
    for(int point:{0,1}) for(int sharp:{75,145}) for(int eff:{0,1}){
      Params p{{1,100},{2,point?20.:-20.},{4,0},{8,(double)sharp},{14,(double)cap},{18,(double)res},{152,(double)eff},{186,0},{24,(double)point},{25,(double)hz},{26,-36},{27,.8}}; for(int k=1;k<32;k++) p[24+4*k]=0;
      for(auto& [k,v]:defaults) p.emplace(k,v); const Case c{"",rate,512,&in,{{0,p}},{}}; const auto x=render(a,c,false).out,y=render(b,c,false,behaviour).out;
      const double u=cut(x)-cap,v=cut(y)-cap; was=std::max(was,u); now=std::max(now,v); grown=std::max(grown,v-u); peak=std::max(peak,peakdiff(x,y,n,0)); sane&=finite(y); }
    report(sane && grown<.01 && db(peak)<-140,"bass "+std::to_string(hz)+" Hz, Max cut "+std::to_string(cap)+", "+names[res],"%.2f dB past Max cut, the original %.2f, grown by %.3f, sound differs by %.1f dBFS",now,was,grown,db(peak)); } }
// Start values changed on purpose since the reference. The reference gets them by hand, a new copy must have them by itself.
const Params new_starts{{14,24}};
// What a new copy sounds like, against a new copy of the reference. "identity" gives the new build the old project's
// behaviour and start values, so it cannot see a change that only new copies get.
void fresh(const std::string& a,const std::string& b,Shard s){
  long k=0; for(const auto& one:all_cases()) if(k++%9==0 && s.mine()){
    Case c=one; c.ev[0][251]=1+k/9%2;
    Case was=c; for(auto& [i,v]:new_starts) was.ev[0].emplace(i,v);
    const auto x=render(a,was),y=render(b,c); double gr=0; const bool same=x.gr.size()==y.gr.size(); if(same) for(size_t i=0;i<x.gr.size();i++) gr=std::max(gr,std::abs(x.gr[i]-y.gr[i]));
    const double peak=peakdiff(x.out,y.out,c.sig->n,0);
    report(finite(y.out) && peak==0 && same && gr==0,"new copy, "+std::string(1+k/9%2==2?"Swallow ":"Canopy ")+c.name,"peak difference %.1f dBFS, cut difference %.3g dB, delay %d -> %d",db(peak),same?gr:999.,x.pdc,y.pdc); } }
void null(const std::string& a,const std::string& b,Shard s){
  for(auto& c:all_cases()) if(s.mine()){
    const auto x=render(a,c),y=render(b,c); double gr=0; const bool timing=x.gr.size()==y.gr.size() && x.pdc==y.pdc;
    if(timing) for(size_t k=0;k<x.gr.size();k++) gr=std::max(gr,std::abs(x.gr[k]-y.gr[k]));
    const double peak=db(peakdiff(x.out,y.out,c.sig->n,0));
    report(finite(y.out) && timing && peak<-140 && gr<1e-3,c.name,"%.1f dBFS, cut difference %.3g dB",peak,gr); } }

// One line per case: the same line from two builds means the same bits. Host blocks of several sizes, because the
// native engine takes other paths in long blocks. "still" cases never move a control.
void bits(const std::string& fx,Shard s){
  const char* names[]={"Heron","Canopy","Swallow"}; const int blocks[]={64,512,48,1024}; int k=0;
  const int choice=ysfx_slider_exists(Fx(fx).p,282)?283:251;  // the native layout keeps a point's Max cut at 251
  for(const auto& one:all_cases()) for(int filter:{0,1,2}){ const int block=blocks[k++/3%4]; if(!s.mine()) continue;
    Case c=one; c.block=block; c.ev[0][choice]=filter; c.ev[0].emplace(14,18); const auto x=render(fx,c);
    uint64_t h=14695981039346656037ull; bool sane=true;
    const auto add=[&](double v){ uint64_t u; std::memcpy(&u,&v,8); h=(h^u)*1099511628211ull; h^=h>>29; sane&=std::isfinite(v); };
    add(x.pdc); for(double v:x.out) add(v); for(double v:x.gr) add(v);
    std::printf("BITS %s %s %s, blocks of %d | %016llx%s\n",names[filter],c.ev.size()>1 || c.hook?"moving":"still",c.name.c_str(),block,(unsigned long long)h,sane?"":" not finite"); std::fflush(stdout); } }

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
    std::array<double,3> deep{}; double null=0; Audio js0,js24;
    for(int k=0;k<3;k++){ const auto a=trial(js,12*k,-1),b=trial(native,12*k,-1); if(k==0) js0=a; if(k==2) js24=a; deep[k]=cut(a,rate,n); null=std::max(null,peakdiff(a,b,n,0)); }
    const bool same=trial(js,-1,-1)==js0; const auto jump=trial(js,0,24);
    const double click=hfburst(jump,n,rate/2,n,rate),calm=std::max(hfburst(js0,n,rate/2,n,rate),hfburst(js24,n,rate/2,n,rate));
    const double end=cut(jump,3*n/4,n),want=cut(js24,3*n/4,n);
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
    const double quiet=filter||!high?.004:.0006;   // with -28, Heron takes the tone at the end for a peak of its own
    Signal in{2,n,std::vector<double>(2*n)};
    std::mt19937 g(9); std::normal_distribution<double> N(0,1);
    for(long i=0;i<n;++i){ const double t=2*M_PI*i/rate;
      in.x[i]=.26*std::sin(t*tone[0])+.2*std::sin(t*tone[1])+quiet*std::sin(t*end)+.0005*N(g); in.x[n+i]=sign*in.x[i]; }
    const auto level=[&](const Audio& x,double f,long lag){ double a=0,b=0;
      for(long i=from;i<n;++i){ const double w=1-std::cos(2*M_PI*(i-from)/(n-from)); a+=w*x[i+lag]*std::sin(2*M_PI*f*i/rate); b+=w*x[i+lag]*std::cos(2*M_PI*f*i/rate); }
      return db(std::hypot(a,b)*2/(n-from)); };
    struct Result { double cut[3],line[3]; Audio out; };
    const auto run=[&](const std::string& fx,double sharp,double edge,int on=1){
      Fx e(fx); e.start(rate,128);
      for(auto [k,v]:Params{{1,100},{2,22},{3,25},{4,0},{13,6},{14,most},{152,(double)eng},{ysfx_slider_exists(e.p,282)?283:251,(double)filter},
          {24,(double)on},{25,high?5000.:150.},{26,filter||!high?-28.:-14.},{27,.8},{28,0},{32,0},{187,shelf_code(1+high+3*route,sharp,12)},{2001,edge}}) e.set(k,v);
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
    // Heron's classic filter has steps of 12 Hz. At 55 Hz a narrow cut comes out shallower than drawn, and a wide one a little deeper.
    struct May { double level,line,over; } may=filter||high ? May{2.6,1.5,.3} : most>8 ? May{9.2,5,2.5} : May{4.3,3.1,2};
    report(!open && least>.7*most && level_off<may.level && line_off<may.line && deepest<most+may.over && ends[1]>ends[0]+1 && null<-250,nm,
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
    const long n=rate*2, from=rate; const double f[4]={high?7000.5:95.3,high?11200.4:52.3,high?8850.:71.,high?18000.:22.}, low=filter||!high?.004:.0006, a[4]={.26,.24,low,low};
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
          {24,1},{25,high?5000.:150.},{26,filter||!high?-28.:-14.},{27,.8},{28,0},{32,0},{187,shelf_code(1+high,sharp,12)},{2001,edge}}) e.set(k,v);
      const int lag=e.delay(); Audio out(2*(n+4096)); for(int c=0;c<2;++c) std::copy_n(in.x.data()+c*n,n,out.data()+c*(n+4096));
      for(long i=0;i+128<=n+4096;i+=128){ double* q[2]={out.data()+i,out.data()+n+4096+i}; e.run(q,2,128); }
      ok&=finite(out); for(int k=0;k<4;++k) cut[k]=level(in.x,f[k],0)-level(out,f[k],lag); };
    double gap[5]; for(int s=0;s<5;++s){ run(native,25*s,0); gap[s]=cut[2]; }
    double part[4]; for(int s=0;s<4;++s) part[s]=(gap[s]-gap[s+1])/(gap[0]-gap[4]);
    double end[2][3],drift=0; for(int s:{0,1}) for(int e:{0,1,2}){ run(js,s?100:70,50*e); if(!e) gap[4]=cut[2]; end[s][e]=cut[3]; drift=std::max(drift,std::abs(cut[2]-gap[4])); }
    const auto [least,most]=std::minmax({part[0],part[1],part[2],part[3]});
    bool grows=true; for(auto& e:end) grows&=e[1]>e[0]+2 && e[2]>e[1]+2;
    char nm[96]; std::snprintf(nm,sizeof nm,"shelf feel %s %s %s %d",high?"high":"low",filter==0?"Heron":filter==1?"Canopy":"Swallow",eng?"Eff":"Live",rate);
    // Heron is there at 50%, where Sharp follows the main Sharpness. The upper half makes the peak itself narrower.
    const bool even=filter ? least>.08 && most<.4 : part[0]>.2 && part[1]>.2 && most<.55 && least>-.02;
    report(ok && even && grows && drift<1,nm,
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
  // A steep shelf over wide bells: where it begins, both used to cut at once and went 3 dB past Max cut.
  // A Heron bell cuts wider than its centre says, so there up to 0.6 dB in the sound and 1.3 dB in the curve remain.
  for(int filter:{0,1,2}) for(int eng:{0,1}) for(int high:{0,1}) for(int side:{0,1}) for(double most:{2.5,11.1}){
    if(!shard.mine()) continue;
    const auto hz=[&](double f){ return high?f:20*20000/f; };
    Tones t; for(double f=60;f<16000;f*=std::pow(2,.25)) t.push_back({hz(f),.05,.035});
    Params p=merge(base,{{2,1.9},{3,30},{8,7},{13,3},{14,most},{152,(double)eng},{251,(double)filter}});
    for(int j=0;j<3;++j) p=merge(p,{{24+4*j,1},{25+4*j,hz(j==0?140:j==1?800:3200)},{26+4*j,-10},{27+4*j,.55}});
    if(side) p[189]=6;
    const Params q=merge(p,{{36,1},{37,hz(3890)},{38,-10},{39,.55},{190,shelf_code(1+high,50,96)},{2004,74}});
    const auto a=play(js,q,t,2),b=play(native,q,t,2),bells=play(native,p,t,2); double with=0,without=0,line=0;
    for(auto [f,l,r]:t) for(int half:{0,1}) with=std::max(with,a.cut(f,half)),without=std::max(without,bells.cut(f,half));
    for(double v:a.line) line=std::max(line,-v);
    const double null=db(peakdiff(a.out,b.out,a.len,0));
    char nm[96]; std::snprintf(nm,sizeof nm,"steep %s shelf over bells %s %s max %.1f%s",high?"high":"low",filters[filter],eng?"Eff":"Live",most,side?" one on Side":"");
    report(finite(a.out) && finite(b.out) && line<(filter==1 ? most+.1 : filter ? std::max(most,without)+.5 : most+1.5) && with<std::max(most,without)+.7 && null<-220,nm,"deepest %.2f dB, %.2f without the shelf, drawn %.2f dB, null %.1f dBFS",with,without,line,null);
  }
  // A new shelf over a bell: the curve follows at the same speed in every Resolution.
  for(int filter:{0,2}) for(int res:{0,1,2}){
    if(!shard.mine()) continue;
    std::vector<std::pair<double,Audio>> looks; long at=48000/128*128;
    play(js,merge(base,{{2,-5},{152,1},{18,(double)res},{251,(double)filter},{24,1},{25,200},{26,-20},{27,2}}),{{200,.2,.2},{5000,.2,.2}},2,[&](Fx& e,long i){
      if(i==at) for(auto [k,v]:Params{{28,1},{29,3000},{30,-10},{31,.8},{188,shelf_code(2,50,12)}}) e.set(k,v);
      const double* w=e.mem(filter?"sf_shown":"dsp_cut_l"); if(i>=at) { Audio v(w,w+240); if(!filter) for(double& x:v) x=-x; std::fill_n(v.begin(),120,0.); looks.push_back({(i-at)/48000.,v}); }; });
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

// Heron bells that overlap stay inside Max cut, also between their centres, and the curve draws what is heard.
// A bell that moves while sound plays does not click.
void bells(const std::string& js,const std::string& native,Shard shard){
  const Params base{{1,100},{2,22},{3,25},{4,0},{28,0},{32,0},{251,0}};
  const std::vector<std::vector<std::array<double,2>>> places{{{2800,2},{3700,2}},{{2500,2},{4500,2}},{{3000,2},{3000,2}},{{2500,.8},{3000,.8},{3600,.8}},{{6000,8},{7000,8}},{{500,1},{700,1}},{{3000,.4},{4000,12}}};
  for(size_t place=0;place<places.size();++place) for(int eng:{0,1}) for(double most:{9.,18.}){
    if(!shard.mine()) continue;
    Params p=merge(base,{{14,most},{152,(double)eng}}); double low=1e9,high=0;
    for(int j=0;j<int(places[place].size());++j){ const auto [f,q]=places[place][j]; low=std::min(low,f); high=std::max(high,f); p=merge(p,{{24+4*j,1},{25+4*j,f},{26+4*j,-40},{27+4*j,q}}); }
    // Tones from one centre to the other: the faults sat between them.
    Tones t; for(int k=0;k<5;++k) t.push_back({low*std::pow(high/low,k/4.)*(low==high?1+.1*(k-2):1),.05,.05});
    const auto a=play(js,p,t,2),b=play(native,p,t,2); double deepest=0,off=0;
    for(auto [f,l,r]:t){ const double heard=a.cut(f); deepest=std::max(deepest,heard); off=std::max(off,std::abs(heard-drawn(a.line,f))); }
    const double null=db(peakdiff(a.out,b.out,a.len,0));
    char nm[96]; std::snprintf(nm,sizeof nm,"bells place %zu %s max %.0f",place+1,eng?"Eff":"Live",most);
    report(finite(a.out) && finite(b.out) && deepest>.5*most && deepest<most+.3 && off<3 && null<-240,nm,"deepest %.2f dB, the curve is off by %.2f dB, null %.1f dBFS",deepest,off,null);
  }
  // The bell swings to both sides, moved 30 times a second like a hand on the graph. The tones stay low, so a click stands out above them.
  for(int eng:{0,1}) for(double hz:{500.,900.}) for(int with:{0,1}) for(int which:{0,1}){
    if(!shard.mine()) continue;
    const auto run=[&]{ return play(which?native:js,merge(base,{{14,18},{152,(double)eng},{24,1},{25,hz},{26,-40},{27,2},{28,(double)with},{29,hz*1.3},{30,-40},{31,2}}),{{hz*.8,.1,.1},{hz,.1,.1},{hz*1.2,.1,.1}},2,
      [&](Fx& e,long i){ if(i>=48000 && i%1536<128) e.set(25,hz*std::pow(1.5,std::sin(i/7000.))); }); };
    const auto moving=run(); char nm[96]; const double b=hfburst(moving.out,moving.len,52800,92000,48000);
    std::snprintf(nm,sizeof nm,"moving bell %.0f Hz %s%s %s",hz,with?"beside another ":"",eng?"Eff":"Live",which?"native":"JSFX");
    report(finite(moving.out) && db(b)<-120,nm,"high burst %.1f dB",db(b));
  }
}

// What a hand does with Sharpness. Wide at 0 and narrow at 100% on the sides of two shelves, no click from any
// control that shapes the width while sound plays, and Max cut with the channels unlinked.
void hand(const std::string& js,const std::string& native,Shard shard){
  const char* filters[]={"Heron","Canopy","Swallow"};
  // 22 Dec 2026: "with more sharpness ... work in like that sharp way", "With very low zero sharpness, it would ... work as like wider high shelves".
  const Params shelves{{1,50},{2,25.6},{3,50},{4,0},{9,12},{10,70},{11,60},{13,6},{14,24},{24,1},{25,6200},{26,-24},{27,.8},{28,1},{29,2200},{30,-24.6},{31,.8},{32,0},
    {187,shelf_code(2,50,12)},{188,shelf_code(1,50,12)},{2001,50},{2002,50}};
  for(int eng:{0,1}) for(int which:{0,1}){
    if(!shard.mine()) continue;
    const double notes[]={160,460,1000,3200,6200}; Tones t; for(double f:notes) for(double o:{-1/3.,0.,1/3.}) t.push_back({f*std::pow(2,o),o?.0004:.2,o?.0004:.2});
    double top[2]={1e9,1e9},side[2][2]={{1e9,-1e9},{1e9,-1e9}},gap=0;
    for(int sharp:{0,1}){ const auto a=play(which?native:js,merge(shelves,{{8,150.*sharp},{152,(double)eng},{251,0}}),t,3);
      for(double f:notes){ const double own=a.cut(f); top[sharp]=std::min(top[sharp],own);
        for(double o:{-1/3.,1/3.}){ const double v=a.cut(f*std::pow(2,o)); side[sharp][0]=std::min(side[sharp][0],v); side[sharp][1]=std::max(side[sharp][1],v); if(!sharp) gap=std::max(gap,std::abs(own-v)); } } }
    char nm[96]; std::snprintf(nm,sizeof nm,"two loud shelves Heron %s %s",eng?"Eff":"Live",which?"native":"JSFX");
    report(top[0]>2 && gap<1.5 && top[1]>10 && side[1][1]<1.5,nm,"Sharpness 0: notes at least %.1f dB, beside them %.1f to %.1f, apart by %.1f. Sharpness 100: notes at least %.1f dB, beside them %.1f to %.1f",top[0],side[0][0],side[0][1],gap,top[1],side[1][0],side[1][1]);
  }
  struct Move { const char* name; int id; double from,to; bool jump; };
  const Move moves[]={{"Sharpness",8,0,150,false},{"point Sharp",189,-1,1,false},{"shelf Sharp",187,0,100,false},{"shelf frequency",25,300,900,false},{"Threshold",2,0,25,false},{"Edge",2001,0,100,false},{"filter",251,0,2,true}};
  for(int filter:{0,1,2}) for(int eng:{0,1}) for(const Move& m:moves) for(int which:{0,1}){
    if(!shard.mine() || (m.jump && filter)) continue;
    const auto run=[&](bool moving){ return play(which?native:js,Params{{1,50},{2,15},{3,25},{4,0},{8,75},{14,40},{152,(double)eng},{251,(double)filter},{24,1},{25,600},{26,-24},{27,.8},{187,shelf_code(1,50,12)},{28,0},{32,1},{33,700},{34,-20},{35,2}},
      {{300,.1,.1},{500,.1,.1},{700,.1,.1}},2.5,[&](Fx& e,long i){
        if(!moving || i<48000) return;
        if(m.jump){ if(i%12288<128) e.set(which?283:251,double(i/12288%3)); return; }
        if(i%1536>=128) return;
        const double v=m.from+(m.to-m.from)*(.5+.5*std::sin(i/7000.)); e.set(m.id,m.id==187?shelf_code(1,v,12):v); }); };
    const auto a=run(true),b=run(false); const double moved=db(hfburst(a.out,a.len,52800,115000,48000)),still=db(hfburst(b.out,b.len,52800,115000,48000));
    char nm[96]; std::snprintf(nm,sizeof nm,"moving %s %s %s %s",m.name,m.jump?"":filters[filter],eng?"Eff":"Live",which?"native":"JSFX");
    report(finite(a.out) && moved<-120,nm,"high burst %.1f dB, %.1f with hands off",moved,still);
  }
  // Two stages in a row: the main threshold and a Mid or Side point. With Link at 0% each may spend Max cut.
  for(int filter:{0,1,2}) for(int link:{0,100}) for(int ch:{1,2}) for(double most:{3.,18.}){
    if(!shard.mine()) continue;
    const auto a=play(native,Params{{1,100},{2,0},{3,25},{4,0},{14,most},{15,(double)link},{152,1},{251,(double)filter},{24,1},{25,1000},{26,-30},{27,2},{1001,(double)ch},{28,0},{32,0}},{{1000,.3,.1}},2);
    const double heard=std::max(a.cut(1000,0),a.cut(1000,1)),shown=drawn(a.line,1000);
    char nm[96]; std::snprintf(nm,sizeof nm,"%s point %s Link %d max %.0f",ch==1?"Mid":"Side",filters[filter],link,most);
    report(heard<(link==0 && !filter ? 2 : 1)*most+.5 && std::abs(heard-shown)<2,nm,"heard %.2f dB, drawn %.2f dB",heard,shown);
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

struct Job { std::string name; Case without; int other; };   // other: 0 mid, 1 side
struct JobGroup { Case with; std::vector<Job> checks; };
// Cases: every "ms ..." case twice (remove P02, a Mid point, and compare the side; remove P03, a Side point,
// and compare the mid), plus single points under a Threshold that cuts everywhere.
// Swallow is only here with shelves: a Mid or Side point there still moves the other half where Threshold cuts (1.5.0 does the same).
void other(const std::string& fx,Shard s){
  std::vector<JobGroup> groups;
  const int filter=[&]{ Fx probe(fx); return ysfx_slider_exists(probe.p,282) ? 283 : 251; }();
  for(auto& c:all_cases()){
    if(c.name.rfind("ms ",0)!=0 || c.name.rfind("ms automation",0)==0) continue;
    // Share the reference render across -P02(Mid) and -P03(Side) for the same base case.
    Case w1=c,w2=c,x=c; w1.ev[0][28]=0; w2.ev[0][32]=0; x.ev[0][filter]=1;
    Case xw1=w1,xw2=w2; xw1.ev[0][filter]=xw2.ev[0][filter]=1;
    groups.push_back({c,{{c.name+" -P02(Mid) side",w1,1},{c.name+" -P03(Side) mid",w2,0}}});
    groups.push_back({x,{{c.name+" Canopy -P02(Mid) side",xw1,1},{c.name+" Canopy -P03(Side) mid",xw2,0}}});
  }
  // A centred voice and wide hats, full scale: the main Threshold cuts both halves.
  const long m=144000; static const Signal syn=[&]{ auto v=voice(m,48000,true,21),h=hats(m,48000,22),r=room(m,48000,23); for(long i=0;i<m;i++) h[i]+=r[i]; return ms_signal(v,h); }();
  for(double thr:{6.0,20.0,26.0}) for(int res:{0,1,2}) for(int eng:{0,1}) for(int ch:{2,1}){
    Params p{{1,100},{2,thr},{14,24},{18,(double)res},{152,(double)eng},{24,1},{25,ch==2?9000.0:7000.0},{26,-36},{27,.7},{28,0},{32,0},{1001,(double)ch}};
    Params q=merge(p,{{24,0}});
    char nm[96]; std::snprintf(nm,sizeof nm,"synth %s point thr%+.0f res%d eng%d",ch==2?"Side":"Mid",thr,res,eng);
    groups.push_back({Case{nm,48000,128,&syn,{{0,p}},{}},{{nm,Case{nm,48000,128,&syn,{{0,q}},{}},ch==2?0:1}}});
  }
  for(int ft:{0,1,2}) for(int eng:{0,1}) for(int ch:{2,1}) for(int high:{0,1}) for(int bell:{0,1}){
    Params p{{1,100},{2,22},{14,24},{18,1},{152,(double)eng},{filter,(double)ft},{24,1},{25,high?4000.0:300.0},{26,-30},{27,.8},{187,shelf_code(1+high+3*ch,60,12)},{2001,60},
             {28,(double)bell},{29,2500},{30,-24},{31,2},{32,0}};
    Params q=merge(p,{{24,0}});
    char nm[96]; std::snprintf(nm,sizeof nm,"%s shelf %s filter%d eng%d%s",high?"high":"low",ch==2?"Side":"Mid",ft,eng,bell?" with a bell":"");
    groups.push_back({Case{nm,48000,128,&syn,{{0,p}},{}},{{nm,Case{nm,48000,128,&syn,{{0,q}},{}},ch==2?0:1}}});
  }
  for(auto& G:groups) if(s.mine()){
    auto a=render(fx,G.with,false); long n=G.with.sig->n;
    for(auto& J:G.checks){
      auto b=render(fx,J.without,false); double pk=0;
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
void switching(const std::string& js,const std::string& emb,Shard s,bool grouped){
  auto& S=signals();
  // 9.2 s at 48 kHz: dense, drum, dense.
  Signal longsig{2,3*S.dense.n,std::vector<double>(6*S.dense.n)};
  Signal longdrum=longsig;
  for(int c=0;c<2;c++) for(int k=0;k<3;k++){
    const Signal& a=k==1?S.drum:S.dense; const Signal& b=k==1?S.dense:S.drum;
    std::copy_n(a.x.data()+c*a.n,a.n,longsig.x.data()+c*longsig.n+k*a.n);
    std::copy_n(b.x.data()+c*b.n,b.n,longdrum.x.data()+c*longdrum.n+k*b.n);
  }
  const auto in_group=[&](int rate,int sig){
    const int ri=rate==44100?0:rate==48000?1:2;
    return (ri*2+sig)%s.count==s.index;
  };
  // Static reference renders repeat across transitions within one (rate, sig) group.
  std::map<std::tuple<int,int,int,int>,Render> aligned_refs;
  std::map<std::tuple<int,int,int,int>,std::pair<Audio,int>> raw_refs;
  auto aligned_ref=[&](int rate,int eng,int res,int sig)->const Render&{
    const auto key=std::make_tuple(rate,eng,res,sig);
    auto it=aligned_refs.find(key);
    if(it==aligned_refs.end()){
      const Signal* x=sig?&longdrum:&longsig;
      Params p{{1,100},{2,-6},{3,20},{12,0},{13,0},{14,18},{152,(double)eng},{18,(double)res},
               {24,1},{25,180},{26,-24},{27,2},{28,1},{29,3000},{30,-18},{31,8},{32,1},{33,9000},{34,-12},{35,1}};
      it=aligned_refs.emplace(key,render(js,Case{"static",rate,128,x,Events{{0,p}},{}},false)).first;
    }
    return it->second;
  };
  for(int rate:{44100,48000,96000}) for(int eng:{1,0}) for(int a=0;a<3;a++) for(int b=0;b<3;b++) if(a!=b) for(int sig=0;sig<2;sig++) if(grouped?in_group(rate,sig):s.mine()){
    const Signal* x=sig?&longdrum:&longsig; long n=x->n;
    // Hard settings: Depth 100, Threshold -6, fast, 18 dB cap, three points.
    Params p{{1,100},{2,-6},{3,20},{12,0},{13,0},{14,18},{152,(double)eng},{18,(double)a},
             {24,1},{25,180},{26,-24},{27,2},{28,1},{29,3000},{30,-18},{31,8},{32,1},{33,9000},{34,-12},{35,1}};
    long t1=rate+37;   // 1 s, mid-hop
    Events sw{{0,p}}; sw[t1]={{18,(double)b}};
    auto ra=render(js,Case{"switch",rate,128,x,sw,{}},false);
    auto rn=render(emb,Case{"switch",rate,128,x,sw,{}},false);
    const auto& fa=aligned_ref(rate,eng,a,sig);
    const auto& fb=aligned_ref(rate,eng,b,sig);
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
  // A dry 110 Hz click probe with Depth at zero, and deep compression on a tone. Exercise both implementations with transport running.
  const ysfx_time_info_t play{120,1,0,0,{4,4}};
  long tone_seen=0;
  for(int rate:{44100,48000,96000}) for(int eng:{1,0}) for(int a=0;a<3;a++) for(int b=0;b<4;b++) if(a!=b && (b<3 || eng==1)) if(grouped?(tone_seen++%s.count==s.index):s.mine()){
    const long n=2*rate/128*128,t1=rate+37;
    const int delay=rate>=88200?2048:1024, expected=b==3?0:eng*delay;
    const auto level=[&](const Audio& x){ return 10*std::log10(hfburst(x,n,t1-rate/20,t1+rate*3/10,rate)+1e-30); };
    double burst=-999,dry=-999,cut=0,parity=-999,dry_error=0;
    bool ok=true;
    for(int active:{0,1}){
      const int hz=active?440:110;
      Audio tone(2*n);
      for(long i=0;i<n;i++) tone[i]=tone[n+i]=.5*std::sin(2*M_PI*hz*i/rate);
      auto render_tone=[&](const std::string& path){
        Fx e(path);
        for(auto [k,v]:Params{{1,active?100.:0.},{2,-12},{3,20},{4,0},{12,0},{13,0},{14,24},{152,(double)eng},{18,(double)a},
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
  for(int rate:{44100,48000,96000}) for(int from:{1,0}) for(int a=0;a<3;a++) for(int b:{a,(a+1)%3}) for(int sig=0;sig<2;sig++) if(grouped?in_group(rate,sig):s.mine()){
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
    auto raw_ref=[&](int eng,int res)->const std::pair<Audio,int>&{
      const auto key=std::make_tuple(rate,eng,res,sig);
      auto it=raw_refs.find(key);
      if(it==raw_refs.end()){
        Params q=p; q[152]=(double)eng; q[18]=(double)res;
        std::vector<int> pdcs;
        auto y=raw(js,q,false,pdcs);
        it=raw_refs.emplace(key,std::make_pair(std::move(y),pdcs[0])).first;
      }
      return it->second;
    };
    std::vector<int> pd, pn;
    auto ys=raw(js,p,true,pd); const int after=stopped; auto yn=raw(emb,p,true,pn); const int after_native=stopped;
    const auto& [yf,d1]=raw_ref(to,b);
    const auto& [ya,d0]=raw_ref(from,a);
    // v1 Heron updates reported PDC immediately on Eff (one Balanced hop) <-> Live (0).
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
    // Eff<->Live switches between the queued and the immediate Heron path; verify immediate PDC, no clicks/burst, and strict JSFX==native parity.
    // Switching partway through a hop must not permanently move the
    // analysis grid. Compare the last half-second after detector settling.
    bool ok=delay_ok && sw_step<=ref_step*1.0593 && 10*std::log10(hsw/href)<3 && native<-140 && null<-140;
    char nm[96]; std::snprintf(nm,sizeof nm,"engine %s->%s res%d->%d while playing r%d %s",from?"Eff":"Live",to?"Eff":"Live",a,b,rate,sig?"drum":"dense");
    report(ok && finite(ys),nm,"delay %d -> %d, stopped %d (fresh %d), step %.1f vs %.1f dBFS, burst %+.2f dB, quiet samples %ld, %s within %.1f dBFS, native vs JSFX %.1f dBFS",d0,dend,after,d1,db(sw_step),db(ref_step),10*std::log10(hsw/href),quiet,"settles to a fresh start",null,native);
  }
  // Stress: Resolution changes every 150-450 ms (some back before the switch completes), extreme settings, mid-hop.
  for(int rate:{48000,96000}) for(int eng:{1,0}) for(int sig=0;sig<2;sig++) if(grouped?in_group(rate,sig):s.mine()){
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

// The old script saves, the new one loads: every setting kept, new settings at their defaults, the same audio.
// Heron changed its sound in 1.6.2 on purpose: such a project owes its sound to the original filter with the project's settings.
void upgrade(const std::string& before,const std::string& now,const std::string& original){
  const int old_count=[&]{ Fx a(before); int n=0; while(n<385 && ysfx_slider_exists(a.p,n)) n++; return n; }();
  std::mt19937 g(4); auto pick=[&](double lo,double hi){ return std::uniform_real_distribution<double>(lo,hi)(g); };
  for(int project=0;project<12;project++){ const bool heron=project>=6;
    Fx a(before),b(now),o(original);
    // A busy project: every control moved, 8 points, both engines and all Resolutions over the six projects.
    for(int i=0;i<old_count;i++){ ysfx_slider_range_t r; ysfx_slider_get_range(a.p,i,&r);
      double v=pick(r.min,r.max); if(ysfx_slider_is_enum(a.p,i)) v=std::floor(v+.5); else v=(float)v;
      ysfx_slider_set_value(a.p,i,i>=23 && i<151 && (i-23)%4==0 ? (i-23)/4<8 : i==22||i==152 ? 0 : i==17 ? project%3 : i==151 ? project%2 : i==1 ? -3 : i==4 ? 100 : i==250 ? (heron ? 0 : 1+project%2) : heron && i==185 ? std::floor(v) : v); }   // the original counts Lookahead in whole ms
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
    if(heron){ for(int i=0;i<250;i++) if(ysfx_slider_exists(o.p,i)) o.set(i+1,i==185 && project%2==0 ? 0 : ysfx_slider_get_value(b.p,i));   // since 1.6 Live has no delay, whatever Lookahead says
      ysfx_set_time_info(o.p,&stopped); o.start(48000,128); if(auto* c=o.var("depth_curve")) *c=*a.var("depth_curve"); }
    Fx& was=heron?o:a; ysfx_set_time_info(was.p,&playing); ysfx_set_time_info(b.p,&playing);
    const Signal& x=signals().dense; const long n=x.n; Audio y(x.x),z(x.x); int da=0,db_=0;
    for(long i=0;i+128<=n;i+=128){ double* p[2]={y.data()+i,y.data()+n+i}; double* q[2]={z.data()+i,z.data()+n+i}; was.run(p,2,128); b.run(q,2,128); da=was.delay(); db_=b.delay(); }
    double peak=0; const long shift=std::max(da,db_); for(int c=0;c<2;c++) for(long i=0;i+shift<n-128;i++) peak=std::max(peak,std::abs(y[c*n+i+da]-z[c*n+i+db_]));
    report(wrong==0 && da==db_ && finite(y) && finite(z) && db(peak)<-120,(heron?"Heron project ":"project ")+std::to_string(project%6+1)+" from a "+std::to_string(old_count)+"-parameter version","%d settings differ, audio differs by %.1f dBFS, delay %d -> %d",wrong,db(peak),da,db_); } }

// A new start value must not reach an old project: one whose Max cut nobody ever touched keeps the value and the sound it had.
void untouched(const std::string& before,const std::string& now){
  const ysfx_time_info_t stopped{120,0,0,0,{4,4}}, playing{120,1,0,0,{4,4}};
  Fx a(before),b(now); for(auto* f:{&a,&b}){ ysfx_set_time_info(f->p,&stopped); f->start(48000,128); }
  const bool shift=ysfx_slider_exists(b.p,282) && !ysfx_slider_exists(a.p,282);
  a.set(2,-3); a.set(ysfx_slider_exists(a.p,282)?283:251,1);   // Canopy: Heron changed its sound in 1.6.2 on purpose
  auto* st=ysfx_save_state(a.p); require(st,"save the old state");
  if(shift) for(uint32_t j=0;j<st->slider_count;++j) if(st->sliders[j].index==250) st->sliders[j].index=282;
  require(ysfx_load_state(b.p,st),"load the old state"); ysfx_state_free(st);
  int wrong=0; for(int i=0;i<250;i++) wrong+=ysfx_slider_get_value(a.p,i)!=ysfx_slider_get_value(b.p,i);
  const double was=ysfx_slider_get_value(a.p,13),is=ysfx_slider_get_value(b.p,13);
  const auto play=[&](Fx& f){ ysfx_set_time_info(f.p,&playing); const Signal& x=signals().dense; Audio y(x.x); for(long i=0;i+128<=x.n;i+=128){ double* p[2]={y.data()+i,y.data()+x.n+i}; f.run(p,2,128); } return y; };
  const auto x=play(a),y=play(b); const double apart=db(peakdiff(x,y,signals().dense.n,0));
  report(!wrong && was==is && finite(y) && apart<-120,"an older project with an untouched Max cut","Max cut %.1f -> %.1f dB, %d settings differ, audio differs by %.1f dBFS",was,is,wrong,apart); }

// Shape & channel as a lane that glides. On its way from one shape to the next it passes numbers that mean something
// else since 1.6. A project of an earlier version must not hear that, a shelf made since must keep its sound.
void glides(const std::string& before,const std::string& now){
  const auto fill=[](Fx& f,bool shelf){ int k=0;
    for(auto [i,v]:std::vector<std::pair<int,double>>{{1,80},{2,10},{4,0},{8,50},{14,18},{152,0}}) f.set(i,v);
    for(double hz:{150.,700.,2500.,7000.}){ f.set(24+4*k,1); f.set(25+4*k,hz); f.set(26+4*k,-20); f.set(27+4*k,1); f.set(187+k,shelf?shelf_code(k<2?1:2,50,12):0); k++; } };
  const ysfx_time_info_t stopped{120,0,0,0,{4,4}}, playing{120,1,0,0,{4,4}};
  const auto fresh=[&](Fx& f){ ysfx_set_time_info(f.p,&stopped); f.start(48000,128); };
  // Shape by shape, 0.8 s each. "clicked" is what a lane looks like after clicks on the shape buttons: hold, then a shorter glide.
  const auto play=[&](Fx& f,bool clicked,int only){ ysfx_set_time_info(f.p,&playing); const Signal& x=signals().dense; const long n=x.n; Audio y(x.x); const int stops[4][4]={{0,1,2,0},{0,2,1,0},{3,5,4,3},{8,6,7,8}};
    for(long i=0;i+128<=n;i+=128){ const double t=i/48000./.8; const int leg=(int)t%3; double u=t-(int)t; if(clicked) u=std::clamp((u-.5)*2,0.,1.);
      for(int k=0;k<4;k++) if(only<0 || k==only) f.set(187+k,(double)(float)(stops[k][leg]+u*(stops[k][leg+1]-stops[k][leg])));
      double* p[2]={y.data()+i,y.data()+n+i}; f.run(p,2,128); }
    return y; };
  const auto apart=[&](const Audio& a,const Audio& b){ return db(peakdiff(a,b,signals().dense.n,0)); };
  for(bool clicked:{false,true}){
    Fx a(before),b(now); fresh(a); fresh(b); fill(a,false); a.set(ysfx_slider_exists(a.p,282)?283:251,1);
    auto* st=ysfx_save_state(a.p); require(st,"save the old state");
    if(ysfx_slider_exists(b.p,282) && !ysfx_slider_exists(a.p,282)) for(uint32_t j=0;j<st->slider_count;++j) if(st->sliders[j].index==250) st->sliders[j].index=282;
    require(ysfx_load_state(b.p,st),"load the old state"); ysfx_state_free(st);
    const auto x=play(a,clicked,-1),y=play(b,clicked,-1);
    report(finite(y) && apart(x,y)<-120,std::string(clicked?"clicked":"drawn")+" shape lanes of an older project","audio differs by %.1f dBFS",apart(x,y)); }
  // The same lanes on shelves made since 1.6, saved without the mark of this version: builds before 1.6.1 wrote such projects.
  Fx c(now),d(now),e(now); fresh(c); fresh(d); fresh(e); fill(c,true); auto* st=ysfx_save_state(c.p); require(st && st->data_size>28,"save a new state");
  require(ysfx_load_state(e.p,st),"load it"); st->data_size-=28; require(ysfx_load_state(d.p,st),"load it without the mark");
  { // The view: a new copy opens in Carved spectrum, a project keeps it, an older one opens in Cut curtain and undo never switches it.
    Fx f(now); fresh(f); const bool kept=*f.var("carved")==1 && *e.var("carved")==1, plain=*d.var("carved")==0; st->data_size+=28; require(ysfx_load_state(d.p,st),"undo"); st->data_size-=28;
    const bool ok=kept && plain && *d.var("carved")==0; printf("%s the view of new and older projects | new copy and its project %s, older project %s, after undo %s\n",ok?"PASS":"FAIL",kept?"carved":"wrong",plain?"curtain":"wrong",*d.var("carved")==0?"unchanged":"switched");
    require(ysfx_load_state(d.p,st),"load it without the mark again"); } ysfx_state_free(st);
  const auto x=play(c,false,3),y=play(d,false,3),z=play(e,false,3);
  report(x==y && x==z,"shelves made since 1.6 keep their sound","audio differs by %.1f and %.1f dBFS",apart(x,y),apart(x,z)); }
}

int main(int argc,char** argv) try {
  const std::string cmd=argc>2 ? argv[1] : "";
  const bool two=cmd=="steepness" || cmd=="edge" || cmd=="shelf" || cmd=="hand" || cmd=="identity" || cmd=="original" || cmd=="bass" || cmd=="fresh" || cmd=="null" || cmd=="several" || cmd=="bells" || cmd=="switch" || cmd=="upgrade";
  require(argc>(two?3:2),"usage: see the top of sweep.cpp");
  require(cmd!="upgrade" || argc>4,"upgrade needs the original filter");
  const std::string last=cmd!="upgrade" && argc>(two?4:3) ? argv[two?4:3] : "0/1";
  const bool grouped=!last.empty() && last[0]=='g';
  const std::string frac=grouped?last.substr(1):last;
  const auto slash=frac.find('/');
  const Shard s{std::stoi(frac),std::stoi(frac.substr(slash+1))};
  if(cmd=="identity") identity(argv[2],argv[3],{1,2},s);
  else if(cmd=="original") identity(argv[2],argv[3],{0},s);
  else if(cmd=="bass") bass(argv[2],argv[3],s);
  else if(cmd=="fresh") fresh(argv[2],argv[3],s);
  else if(cmd=="steepness") steepness(argv[2],argv[3],s);
  else if(cmd=="edge"){ edge(argv[2],argv[3],s); lower(argv[2],argv[3],s); }
  else if(cmd=="hand") hand(argv[2],argv[3],s);
  else if(cmd=="shelf") shelf(argv[2],argv[3],s),shelf_feel(argv[2],argv[3],s);
  else if(cmd=="several") several(argv[2],argv[3],s);
  else if(cmd=="bells") bells(argv[2],argv[3],s);
  else if(cmd=="null") null(argv[2],argv[3],s);
  else if(cmd=="bits") bits(argv[2],s);
  else if(cmd=="isolation") isolation(argv[2],s);
  else if(cmd=="other") other(argv[2],s);
  else if(cmd=="clicks") clicks(argv[2],s);
  else if(cmd=="switch") switching(argv[2],argv[3],s,grouped);
  else if(cmd=="upgrade") upgrade(argv[2],argv[3],argv[4]),untouched(argv[2],argv[3]),glides(argv[2],argv[3]);
  else require(false,"unknown command "+cmd);
  return failures?1:0;
} catch(const std::exception& e){ std::printf("FAIL %s | stopped\n",e.what()); return 2; }
