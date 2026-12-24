// SPDX-License-Identifier: GPL-3.0-or-later
// The filter contract: what every filter must do in the sound. docs/FILTER-CONTRACT.md explains it, contract.txt holds
// the numbers. Everything here is measured as output against input on synthetic sounds. What the detector asks for
// (dsp_cut_l) is never read, because a filter may ignore it.
//   sfs_contract controls <contract.txt> <fx.jsfx>             automation, routing and monitoring
//   sfs_contract run      <contract.txt> <fx.jsfx> <shard/shards>   one line per promise, PASS, FAIL or KNOWN
//   sfs_contract original <contract.txt> <fx.jsfx> <shard/shards>   the same for a script from before the Filter menu, as Heron
//   sfs_contract misses   <contract.txt> <fx.jsfx> <shard/shards>   how far each broken promise misses, without the exceptions
//   sfs_contract steady   <contract.txt> <before.jsfx> <after.jsfx> <shard/shards>   is every steady scene the same, sample by sample
//   sfs_contract lists    <contract.txt> <fx.jsfx>                  every filter and every control has its promise
//   sfs_contract curves   <filter-reference.txt> <fx.jsfx> <shard/shards>   does every filter cut like the stored curves
//   sfs_contract measure  <filter-reference.txt> <fx.jsfx> <shard/shards>   the same curves, to write the file (tools/filter_lock.py)
//   sfs_contract starts   <contract.txt> <fx.jsfx>                  the start value of every control up to 250
//   sfs_contract show     <contract.txt> <fx.jsfx> <shard/shards>   the measured numbers, to write a new line
#include "cases.h"
#include <cstdio>
#include <fnmatch.h>
#include <pffft/pffft_double.h>
#include <set>
#include <sstream>

namespace {
using V=std::vector<double>;
using Words=std::vector<std::string>;
std::string trim(const std::string& s){ const auto a=s.find_first_not_of(" \t\r"),b=s.find_last_not_of(" \t\r"); return a==std::string::npos?"":s.substr(a,b-a+1); }
Words split(const std::string& s,char by){ Words w; std::stringstream in(s); for(std::string x;std::getline(in,x,by);) if(x=trim(x);!x.empty()) w.push_back(x); return w; }
bool like(const std::string& pattern,const std::string& s){ return fnmatch(pattern.c_str(),s.c_str(),0)==0; }

struct Scene { double tone=2000,level=.15,noise=.03,floor=1; V extra; int gate=0,hit=0,rate=48000; std::string where="both"; std::string settings; };
struct Line { std::string kind,filter,engine,scene,name; Words rest; };
struct Except { std::string filter,line; double limit; std::string why; };
struct Contract { std::string base; Words sharp,cuts; double tolerance=0; std::map<std::string,V> curves; std::map<std::string,Scene> scenes; std::vector<Line> lines; std::vector<Except> excepts; std::set<std::string> filters; std::map<std::string,std::string> silent; };

Contract load(const std::string& path){
  Contract c; std::ifstream in(path); require(bool(in),"cannot read "+path); int number=0;
  for(std::string row;std::getline(in,row);){ number++; if(row.empty() || row[0]=='#') continue;
    Words w; { std::stringstream s(row); for(std::string x;std::getline(s,x,'|');) w.push_back(trim(x)); }
    const auto need=[&](size_t n){ require(w.size()>=n,"contract line "+std::to_string(number)+" is too short"); };
    need(2); const auto kind=w[0];
    if(kind=="base") c.base=w[1];
    else if(kind=="grid"){ need(3); c.sharp=split(w[1],' '); c.cuts=split(w[2],' '); }
    else if(kind=="tolerance") c.tolerance=std::stod(w[1]);
    else if(kind=="curve"){ need(7); auto& v=c.curves[w[1]+" | "+w[2]+" | "+w[3]+" | "+w[4]+" | "+w[5]]; for(auto& x:split(w[6],' ')) v.push_back(std::stod(x)); }
    else if(kind=="filters"){ for(auto& f:split(w[1],',')) c.filters.insert(f); }
    else if(kind=="silent"){ need(3); c.silent[w[1]]=w[2]; }
    else if(kind=="except"){ need(5); c.excepts.push_back({w[1],w[2],std::stod(w[3]),w[4]}); }
    else if(kind=="scene"){ need(4); Scene s;
      for(auto& word:split(w[2],' ')){ const auto e=word.find('='); const auto k=word.substr(0,e),v=word.substr(e+1);
        if(k=="tone") s.tone=std::stod(v); else if(k=="level") s.level=std::stod(v); else if(k=="noise") s.noise=std::stod(v); else if(k=="gate") s.gate=std::stoi(v);
        else if(k=="hit") s.hit=std::stoi(v); else if(k=="rate") s.rate=std::stoi(v); else if(k=="where") s.where=v;
        else if(k=="extra"){ for(auto& f:split(v,',')) s.extra.push_back(std::stod(f)); } else require(false,"unknown word "+word+" in contract line "+std::to_string(number)); }
      s.settings=w[3]; c.scenes[w[1]]=s; }
    else { need(6); require(c.scenes.count(w[3]),"contract line "+std::to_string(number)+" names an unknown scene: "+w[3]);
      c.lines.push_back({kind,w[1],w[2],w[3],w[4],Words(w.begin()+5,w.end())}); } }
  return c; }

const int N=16384;
V power(const double* x,long from,long n){
  auto* s=pffftd_new_setup(N,PFFFT_REAL); auto* a=(double*)pffftd_aligned_malloc(N*8); auto* b=(double*)pffftd_aligned_malloc(N*8); V p(N/2);
  for(long o=from;o+N<=n;o+=N/2){ for(int i=0;i<N;i++) a[i]=x[o+i]*(.5-.5*std::cos(2*M_PI*i/N)); pffftd_transform_ordered(s,a,b,nullptr,PFFFT_FORWARD); for(int i=1;i<N/2;i++) p[i]+=b[2*i]*b[2*i]+b[2*i+1]*b[2*i+1]; }
  pffftd_aligned_free(a); pffftd_aligned_free(b); pffftd_destroy_setup(s); return p; }

Signal play_scene(const Scene& s,long n){
  const bool key=s.where=="key"; Signal o{key?4:2,n,V((key?4:2)*n)}; std::mt19937 g(7),h(8); std::normal_distribution<double> G(0,1);
  double b[2][3]={};
  for(long i=0;i<n;i++){ const double t=double(i)/s.rate; const bool on=!s.gate || std::fmod(t*1000,500)<s.gate;
    double v[2]; for(int c=0;c<2;c++){ const double w=c && s.where=="wide"?G(h):G(g); auto& q=b[c]; if(c && s.where!="wide"){ v[1]=v[0]; continue; }
      q[0]=.99765*q[0]+w*.0990460; q[1]=.96300*q[1]+w*.2965164; q[2]=.57000*q[2]+w*1.0526913; v[c]=s.noise*(q[0]+q[1]+q[2]+w*.1848)*(s.hit && !on?.001:1); }
    if(s.where=="sides") v[1]=-v[0];
    double x=on?s.level*std::sin(2*M_PI*s.tone*t):0; for(double f:s.extra) x+=s.level*std::sin(2*M_PI*f*t);
    if(key){ for(int c=0;c<2;c++){ o.x[c*n+i]=v[c]+.1*x; o.x[(2+c)*n+i]=v[c]+4*x; } }
    else { o.x[i]=v[0]+x; o.x[n+i]=v[1]+(s.where=="left"?0:s.where=="side"||s.where=="sides"?-x:x); } }
  return o; }

struct Got { V in[2],out[2],env,line; bool good=true; double tone; int rate;
  double band(double f,int c=0,double half=.04) const { double x=0,z=0; for(int i=1;i<N/2;i++){ const double hz=double(i)*rate/N; if(std::abs(std::log2(hz/f))<half){ x+=in[c][i]; z+=out[c][i]; } } return x>0?10*std::log10(std::max(z,1e-30)/x):0; }
  double heard(double oct,int c=0) const { return band(tone*std::pow(2,oct),c); }
  double drawn(double oct) const { const double u=std::clamp(24*std::log2(tone*std::pow(2,oct)/20),0.,239.); const int i=std::min(238,(int)u); return line[i]*(i+1-u)+line[i+1]*(u-i); }
  // Octaves around the peak where the cut is deeper than half of the cut at the peak, in dB. -1: there is no cut to speak of.
  double width() const { const double t=.5*heard(0); if(t>-.75) return -1; double w=0; for(int d:{-1,1}) for(int k=1;k<=72;k++){ if(heard(d*k/24.)>t) break; w+=1/24.; } return w; } };

struct Bench {
  Contract c; std::string fx; bool original=false,native=false; Words filters; std::map<std::string,Got> done; std::set<std::string> controls;
  int filter_slider=251; V* tail=nullptr;   // steady(): the output after the start, both channels
  Bench(const std::string& file,const std::string& script,bool old):c(load(file)),fx(script),original(old){
    Fx e(fx); native=ysfx_slider_exists(e.p,282); filter_slider=native?283:251;
    if(ysfx_slider_exists(e.p,filter_slider-1)) for(uint32_t i=0;i<ysfx_slider_get_enum_names(e.p,filter_slider-1,nullptr,0);i++) filters.push_back(ysfx_slider_get_enum_name(e.p,filter_slider-1,i));
    if(old){ require(filters.empty(),"this script has a Filter menu; use run"); filters={"Heron"}; }
    require(!filters.empty(),"found no filters in the Filter type control"); }

  // "8=100% 24=1": a slider number and a value, or a share of the slider's range.
  void put(Params& p,Fx& e,const std::string& text){ for(auto& word:split(text,' ')){ const auto k=word.find('='); require(k!=std::string::npos,"not a setting: "+word);
      const int id=std::stoi(word.substr(0,k)); double v=std::stod(word.substr(k+1)); if(word.back()=='%'){ ysfx_slider_range_t r{}; ysfx_slider_get_range(e.p,id-1,&r); v=r.min+(r.max-r.min)*v/100; } p[id]=v; } }

  const Got& play(int filter,int eff,const std::string& scene,const std::string& settings){
    const auto key=std::to_string(filter)+"/"+std::to_string(eff)+"/"+scene+"/"+settings; if(auto it=done.find(key);it!=done.end()) return it->second;
    const Scene& s=c.scenes.at(scene); const long n=s.rate*4L,from=s.rate*3L/2; const Signal in=play_scene(s,n); Got g; g.tone=s.tone; g.rate=s.rate;
    Fx e(fx); Params p; const bool opens=s.settings=="as it opens"; if(!opens){ for(int j=0;j<32;j++) p[24+4*j]=0; put(p,e,c.base); put(p,e,s.settings); } put(p,e,settings);
    p[152]=eff; if(!original) p[filter_slider]=filter;
    for(auto [k,v]:p) if(k>1000 || ysfx_slider_exists(e.p,k-1)) e.set(k,v);
    e.start(s.rate,512); for(auto [k,v]:p) if(k>1000 || ysfx_slider_exists(e.p,k-1)) e.set(k,v);
    const int lag=e.delay(),ch=in.ch; const long len=(n+lag+511)/512*512; V y(ch*len); for(int k=0;k<ch;k++) std::copy_n(in.x.data()+k*n,n,y.data()+k*len);
    // The curve in the window, read the way the window reads it: the deepest value since the last look.
    if(auto* v=e.var("paint_time")) *v=1e30;
    double* line=e.mem("meter_hop_gr"); g.line.assign(240,0.); long looks=0; const int look=s.rate>50000?4:2;
    for(long i=0;i+512<=len;i+=512){ double* q[4]; for(int k=0;k<ch;k++) q[k]=y.data()+k*len+i; e.run(q,ch,512);
      if(i/512%look==look-1){ if(i>=from+lag){ for(int k=0;k<240;k++) g.line[k]+=line[k]; looks++; } std::fill_n(line,240,0.); } }
    for(double& v:g.line) v/=std::max(1L,looks);
    for(double v:y) g.good&=std::isfinite(v);
    if(tail){ tail->clear(); for(int k=0;k<2;k++) tail->insert(tail->end(),y.data()+k*len+lag+from,y.data()+k*len+lag+n); }
    for(int k=0;k<2;k++){ g.in[k]=power(in.x.data()+k*n,from,n); g.out[k]=power(y.data()+k*len+lag,from,n); }
    if(s.gate){ // the level of the tone, every 5 ms of the half second, averaged
      const int step=s.rate/200; g.env.assign(100,0.); int turns=0;
      for(long t=s.rate*3L/2;t+s.rate/2<=n;t+=s.rate/2,turns++) for(int f=0;f<100;f++){ double a=0,b=0; for(int i=0;i<step;i++){ const long k=t+f*step+i; const double w=2*M_PI*s.tone*i/s.rate; a+=y[k+lag]*std::sin(w); b+=y[k+lag]*std::cos(w); } g.env[f]+=std::hypot(a,b)*2/step; }
      for(double& v:g.env) v=20*std::log10(std::max(1e-9,v/turns)); }
    return done[key]=std::move(g); }

  // The largest change of the sound between two settings: every sixth of an octave, both channels, and over time.
  double moved(const Got& a,const Got& b,const Scene& s){ double m=0;
    if(s.gate){ for(int f=1;f<100;f++) if(std::max(a.env[f],b.env[f])>-50) m=std::max(m,std::abs(a.env[f]-b.env[f])); return m; }
    for(int ch:{0,1}) for(int k=0;k<=52;k++) m=std::max(m,std::abs(a.band(40*std::pow(2,k/6.),ch,.083)-b.band(40*std::pow(2,k/6.),ch,.083)));
    for(int ch:{0,1}) m=std::max(m,std::abs(a.heard(0,ch)-b.heard(0,ch))); return m; }
};

int failures=0; bool misses=false;
void say(const Contract& c,const std::string& name,const std::string& filter,bool ok,double miss,const std::string& text){
  if(misses){ if(!ok) std::printf("%s | %.3f\n",name.c_str(),miss); return; }
  const char* word="PASS"; std::string why; const bool kept=ok;
  // An exception is worth only what it says: a larger miss stays red, and one that is no longer needed must go.
  for(auto& x:c.excepts) if(like(x.filter,filter) && like(x.line,name)){ if(kept){ if(x.line==name){ ok=false; why=" (this promise is kept now: delete its exception from contract.txt)"; } } else if(miss<=x.limit){ word="KNOWN"; ok=true; why=" ("+x.why+")"; } }
  if(!ok) word="FAIL";
  std::printf("%s %s | %s%s\n",word,name.c_str(),text.c_str(),why.c_str()); std::fflush(stdout); failures+=!ok; }
template<class... A> std::string text(const char* f,A... a){ char b[400]; std::snprintf(b,sizeof b,f,a...); return b; }

// Keep one running instance across automation steps. Input and output keep
// their original sample positions, so a wrong delay cannot align itself away.
struct Probe {
  Fx fx;
  static constexpr int block=256;
  int rate=48000;
  Probe(const Bench& b,int filter,int efficient,Params controls):fx(b.fx) {
    for(int j=0;j<32;j++) fx.set(24+4*j,0);
    // Full depth, no tilt or transient protection. No lookahead.
    for(auto [id,v]:Params{{1,100},{2,18},{4,0},{5,100},{6,0},{8,50},{9,12},{10,70},
                           {12,0},{14,18},{18,1},{152,double(efficient)},{186,0},{b.filter_slider,double(filter)}})
      fx.set(id,v);
    for(auto [id,v]:controls) fx.set(id,v);
    fx.start(rate,block);
    const ysfx_time_info_t play{120,1,0,0,{4,4}};
    ysfx_set_time_info(fx.p,&play);
  }
  void button(const char* name,int value) {
    auto* p=fx.var(name);
    require(p,name);
    *p=value;
  }
  Signal play(const Signal& input) {
    Signal y=input;
    require(y.n%block==0 && y.ch==2,"stereo probe needs whole blocks");
    for(long i=0;i<y.n;i+=block){
      double* channels[]={y.x.data()+i,y.x.data()+i+y.n};
      fx.run(channels,2,block);
    }
    for(double sample:y.x) require(std::isfinite(sample),"non-finite output in control probe");
    return y;
  }
  Got measure(const Signal& input,double tone) {
    const auto y=play(input);
    Got g;
    g.tone=tone;
    g.rate=rate;
    // Stationary signal. Leave a second for all ramps to settle.
    for(int c:{0,1}){
      g.in[c]=power(input.x.data()+c*input.n,rate,input.n);
      g.out[c]=power(y.x.data()+c*y.n,rate,y.n);
    }
    return g;
  }
};

void controls(Bench& b){
  Scene s;
  const auto mono=play_scene(s,2*48000);
  s.where="wide";
  const auto stereo=play_scene(s,2*48000);
  s.rate=88200;
  const auto highRate=play_scene(s,512*Probe::block);
  const Params point{{24,1},{25,2000},{26,-24},{27,.8}};
  for(int fi=0;fi<int(b.filters.size());fi++) for(int eff:{0,1}){
    const auto& filter=b.filters[fi];
    const std::string label=filter+(eff?" Efficient":" Live");
    auto check=[&](const std::string& name,bool ok,const std::string& detail){
      say(b.c,"controls "+label+", "+name,filter,ok,99,detail);
    };
    if(filter=="Heron"){
      // A fresh instance at each setting cannot catch a stale width cache.
      Probe sweep(b,fi,eff,{{2,-6},{8,0}});
      const auto broad=sweep.measure(mono,2000);
      sweep.fx.set(8,150); // 100% on the panel
      const auto narrow=sweep.measure(mono,2000);
      sweep.fx.set(8,0);
      const auto back=sweep.measure(mono,2000);
      const double a=broad.width(),z=narrow.width(),r=back.width();
      check("Sharpness automation",a>=1.5 && z>=0 && z<=.2 && r>=1.5 && narrow.heard(0)<=-16.2,
            text("0, 100, 0 percent: %.2f, %.2f, %.2f octaves, peak %.2f dB at 100 percent",a,z,r,narrow.heard(0)));

      // Last slot, no other active points. A missing point must fail too.
      Probe last(b,fi,eff,{{148,1},{149,2000},{150,-24},{151,.8}});
      const double full=-last.measure(mono,2000).heard(0);
      last.fx.set(4032,3);
      const double capped=-last.measure(mono,2000).heard(0);
      check("P32 Max cut",full>=16.2 && capped>=2.7 && capped<=3.3,
            text("P32 at 2 kHz cuts %.2f dB with global 18 and %.2f dB with local 3",full,capped));
    }

    // An independent dry reference on both channels after a stopped rate change.
    Probe bypass(b,fi,eff,point);
    bypass.play(stereo);
    const ysfx_time_info_t stop{120,0,0,0,{4,4}};
    ysfx_set_time_info(bypass.fx.p,&stop);
    bypass.fx.start(88200,Probe::block);
    bypass.fx.set(6,6);
    bypass.button("lab_bypass",1);
    const auto dry=bypass.play(highRate);
    const int delay=eff && filter=="Heron"?2048:0;
    double error=0;
    for(int c:{0,1}) for(long i=88200;i<dry.n;i++){
      long k=c*dry.n+i;
      error=std::max(error,std::abs(dry.x[k]-highRate.x[k-delay]));
    }
    check("stereo bypass and delay",bypass.fx.delay()==delay && error<1e-8,
          text("88.2 kHz: expected %d samples, reported %d, peak dry error %.3g",delay,bypass.fx.delay(),error));

    // The full-wet output plus Delta must reconstruct the actual input.
    // The quarter blend must also obey the Output trim, on both channels.
    auto render=[&](Params changes){
      Probe track(b,fi,eff,merge(point,changes));
      return track.play(stereo);
    };
    const auto wet=render({}),mixed=render({{5,25},{6,9}}),delta=render({{5,0},{153,1}});
    const double gain=std::pow(10.,9./20);
    const int lag=eff && filter=="Heron"?1024:0;
    double blendError=0,deltaError=0,removed=0;
    for(int c:{0,1}) for(long i=48000;i<wet.n;i++){
      const long k=c*wet.n+i;
      const double x=stereo.x[k-lag],w=wet.x[k];
      removed=std::max(removed,std::abs(x-w));
      blendError=std::max(blendError,std::abs(mixed.x[k]-gain*(.75*x+.25*w)));
      deltaError=std::max(deltaError,std::abs(w+delta.x[k]-x));
    }
    check("Mix Output Delta",removed>.01 && blendError<1e-6 && deltaError<1e-6,
          text("peak removed %.3g, error at 25 percent and +9 dB %.3g, Delta error %.3g",removed,blendError,deltaError));

    // The quiet target needs more than the maximum 4x compensation.
    // A neighbouring loud tone must not leak into the audition.
    Probe listen(b,fi,eff,merge(point,{{27,4}}));
    listen.button("solo_slot",0);
    Signal pair{2,mono.n,V(2*mono.n)};
    for(long i=0;i<pair.n;i++)
      pair.x[i]=pair.x[i+pair.n]=.02*std::sin(2*M_PI*2000*i/48000)+.2*std::sin(2*M_PI*500*i/48000);
    const auto solo=listen.measure(pair,2000);
    const double target=solo.heard(0),other=solo.band(500);
    check("Listen gain",target>=11 && target<=12.2 && other<-35,
          text("quiet 2 kHz %+.2f dB, loud 500 Hz %+.2f dB",target,other));
  }
}

void run(Bench& b,int index,int count,bool show){
  std::map<std::string,int> groups;   // lines that share renders stay in one shard
  for(size_t fi=0;fi<b.filters.size();fi++) for(auto& l:b.c.lines) for(int eff:{1,0}){
    const auto& f=b.filters[fi]; const std::string eng=eff?"Efficient":"Live";
    if(!like(l.filter,f) || !like(l.engine,eng)) continue;
    const auto& s=b.c.scenes.at(l.scene); if(b.original && (s.settings=="as it opens" || l.rest.back()=="new")) continue;
    const auto group=f+eng+l.scene+(l.kind=="moves"||l.kind=="limit"||l.kind=="still"?l.name+l.rest[0]:"");
    const int mine=groups.emplace(group,(int)groups.size()).first->second; if(mine%count!=index) continue;
    const std::string name=l.kind+" "+f+" "+eng+", "+l.scene+": "+l.name;
    const auto number=[&](size_t i){ require(i<l.rest.size(),"too few numbers in the line "+name); return std::stod(l.rest[i]); };
    if(l.kind=="cut"){ // settings | below peak above | tolerance
      const auto& g=b.play(fi,eff,l.scene,l.rest[0]); const double h[3]={g.heard(-1/3.),g.heard(0),g.heard(1/3.)};
      if(show){ std::printf("%s | %.2f %.2f %.2f\n",name.c_str(),h[0],h[1],h[2]); continue; }
      const auto want=split(l.rest[1],' '); require(want.size()==3,"three numbers wanted: "+name); double off=0; for(int k=0;k<3;k++) off=std::max(off,std::abs(h[k]-std::stod(want[k])));
      say(b.c,name,f,g.good && off<=number(2),off,text("heard %.2f %.2f %.2f dB below, at and above the peak, wanted %s within %s",h[0],h[1],h[2],l.rest[1].c_str(),l.rest[2].c_str())); }
    else if(l.kind=="least"){ // settings | dB
      const auto& g=b.play(fi,eff,l.scene,l.rest[0]); const double h=g.heard(0); say(b.c,name,f,g.good && h<=number(1),h-number(1),text("cuts the peak by %.1f dB in the sound, wanted at least %.1f",-h,-number(1))); }
    else if(l.kind=="narrows"){ // steps of settings, comma | widest allowed at the end | narrowest allowed at the start
      std::string seen; double last=99,first=-1,rise=0,end=0; bool cuts=true; for(auto& step:split(l.rest[0],',')){ const double w=b.play(fi,eff,l.scene,step).width(); cuts&=w>=0; if(first<0) first=w; else rise=std::max(rise,w-last); last=end=w; seen+=text(" %.2f",w); }
      const double miss=std::max({end-number(1),number(2)-first,rise-.09}); say(b.c,name,f,cuts && miss<=0,cuts?miss:99,"the cut is"+seen+text(" octaves wide in the sound%s, wanted from at least %s to at most %s, never wider on the way",cuts?"":" (-1: no cut)",l.rest[2].c_str(),l.rest[1].c_str())); }
    else if(l.kind=="drawn"){ // steps of settings, comma | tolerance
      double off=0; std::string at; for(auto& step:split(l.rest[0],',')) for(double o:{-1/3.,0.,1/3.}){ const auto& g=b.play(fi,eff,l.scene,step); const double d=std::abs(g.heard(o)-g.drawn(o)); if(d>off){ off=d; at=text("at %s, %.2f octaves from the peak: heard %.1f, drawn %.1f dB",step.c_str(),o,g.heard(o),g.drawn(o)); } }
      say(b.c,name,f,off<=number(1),off,"the curve is off by "+text("%.1f dB %s",off,at.c_str())); }
    else if(l.kind=="limit"){ // settings | Max cut | tolerance
      const auto& g=b.play(fi,eff,l.scene,l.rest[0]); const double h=-g.heard(0); say(b.c,name,f,g.good && h<=number(1)+number(2),h-number(1),text("cuts %.1f dB at a Max cut of %.1f",h,number(1))); }
    else if(l.kind=="same"){ // two settings that must sound alike | tolerance
      const auto &x=b.play(fi,eff,l.scene,l.rest[0]),&y=b.play(fi,eff,l.scene,l.rest[1]); double off=0; for(double o:{-1/3.,0.,1/3.}) off=std::max(off,std::abs(x.heard(o)-y.heard(o)));
      say(b.c,name,f,off<=number(2),off,text("%.1f and %.1f dB at the peak, up to %.1f dB apart, wanted within %s",x.heard(0),y.heard(0),off,l.rest[2].c_str())); }
    else if(l.kind=="shrinks"){ // steps of settings, comma | dB a step may go back
      double last[2]={99,99},first=0,back=0; std::string at; for(auto& step:split(l.rest[0],',')){ const auto& g=b.play(fi,eff,l.scene,step); for(int k:{0,1}){ const double cut=-g.heard(k?1/3.:-1/3.); if(cut-last[k]>back){ back=cut-last[k]; at=" at "+step; } last[k]=cut; if(first==0) first=cut; } }
      say(b.c,name,f,back<=number(1),back,text("beside the peak the cut goes from %.1f to %.1f and %.1f dB, and grows by up to %.2f dB in one step%s",first,last[0],last[1],back,at.c_str())); }
    else if(l.kind=="still"){ // settings at one end | at the other | dB the sound may change by
      const double m=b.moved(b.play(fi,eff,l.scene,l.rest[0]),b.play(fi,eff,l.scene,l.rest[1]),s); say(b.c,name,f,m<=number(2),m,text("the sound changes by %.2f dB, at most %s allowed",m,l.rest[2].c_str())); }
    else if(l.kind=="moves"){ // settings at one end | at the other | least change in dB
      const double m=b.moved(b.play(fi,eff,l.scene,l.rest[0]),b.play(fi,eff,l.scene,l.rest[1]),s); say(b.c,name,f,m>=number(2),number(2)-m,text("the sound changes by %.1f dB, wanted at least %s",m,l.rest[2].c_str())); }
    else require(false,"unknown kind "+l.kind); } }

// A repair of clicks or switching has no business in a steady sound. The contract's tolerance would let a small change through.
void steady(Bench& a,Bench& b,int index,int count){
  V x,y; a.tail=&x; b.tail=&y; int turn=0;
  for(size_t i=0;i<b.filters.size();i++){ const auto was=std::find(a.filters.begin(),a.filters.end(),b.filters[i]); if(was==a.filters.end()) continue;
    for(auto& [scene,s]:b.c.scenes) for(int eff:{1,0}){ if(s.gate || turn++%count!=index) continue;
      double top=0; std::string at; for(const char* set:{"8=0%","8=33%","8=100%"}){ a.done.clear(); b.done.clear(); a.play(int(was-a.filters.begin()),eff,scene,set); b.play((int)i,eff,scene,set);
        for(size_t k=0;k<x.size();k++) if(!(std::abs(x[k]-y[k])<=top)){ top=std::abs(x[k]-y[k]); at=set; } }
      const bool ok=top<1e-6; say(b.c,"steady "+b.filters[i]+(eff?" Efficient, ":" Live, ")+scene,"",ok,99,ok?"the same as before":text("differs by %.1f dBFS at %s",20*std::log10(top),at.c_str())); } } }

// The lists come from the plug-in, not from the test. A new filter or control without a promise is red on its first day.
void lists(Bench& b){
  std::set<std::string> golden; for(auto& l:b.c.lines) if(l.kind=="cut") golden.insert(l.filter);
  for(auto& f:b.filters){ const bool ok=b.c.filters.count(f) && golden.count(f); say(b.c,"the filter "+f,f,ok,99,ok?"has its own numbers":"has no numbers of its own in contract.txt: a new filter needs them before anyone hears it"); }
  for(auto& f:b.c.filters) if(!b.original) { const bool ok=std::count(b.filters.begin(),b.filters.end(),f)>0; say(b.c,"the promised filter "+f,f,ok,99,ok?"is in the menu":"is gone from the menu"); }
  // Both engines need the promise. In one of them it may say that the control leaves the sound alone ("still").
  std::set<std::string> have,seen,in[2]; for(auto& l:b.c.lines) if((l.kind=="moves"||l.kind=="still") && l.filter=="*") for(int k:{0,1}) if(like(l.engine,k?"Efficient":"Live")) in[k].insert(l.name.substr(0,l.name.find(',')));
  for(auto& n:in[1]) if(in[0].count(n)) have.insert(n);
  Fx e(b.fx); for(uint32_t i=0;i<ysfx_max_sliders;i++) if(ysfx_slider_exists(e.p,i)){ std::string n=ysfx_slider_get_name(e.p,i); while(!n.empty() && n[0]=='-') n.erase(0,1);
    if(n.size()>4 && n[0]=='P' && std::isdigit(n[1]) && std::isdigit(n[2])) n="Point "+trim(n.substr(3));
    if(!seen.insert(n).second) continue;
    const bool silent=b.c.silent.count(n),ok=have.count(n)||silent; say(b.c,"the control "+n,"",ok,99,silent?"left out: "+b.c.silent[n]:ok?"must move the sound in every filter":"has no \"moves\" line for every filter in contract.txt"); }
}
}

// One curve: the level over time when the tone comes and goes. Else the gain every sixth of an octave from 40 Hz, and every
// twelfth of an octave around the tone.
V curve(const Got& g,const Scene& s){
  if(s.gate) return g.env;
  V v; for(int k=0;k<=52;k++) v.push_back(g.band(40*std::pow(2,k/6.),0,.083)); for(int k=-6;k<=6;k++) v.push_back(g.heard(k/12.)); return v; }
std::string place(const Scene& s,int i){ char t[60];
  if(s.gate) std::snprintf(t,60,"%d ms",i*5); else std::snprintf(t,60,"%.0f Hz",i<=52?40*std::pow(2,i/6.):s.tone*std::pow(2,(i-59)/12.)); return t; }
void curves(Bench& b,int shard,int shards,bool write){
  const auto& c=b.c; require(!c.base.empty() && !c.sharp.empty() && !c.cuts.empty() && (write || c.tolerance>0),"the reference file is not complete"); int n=0;
  for(auto& name:c.filters) for(int eff:{0,1}) for(auto& [scene,s]:c.scenes){ if(n++%shards!=shard) continue;
    const auto who=name+" | "+(eff?"Efficient":"Live")+" | "+scene; const auto at=std::find(b.filters.begin(),b.filters.end(),name);
    double worst=0; std::string text="the same within",missing=at==b.filters.end()?"this filter is not in the menu":""; int seen=0;
    for(auto& sharp:c.sharp) for(auto& cut:c.cuts){ if(!missing.empty()) continue;
      const auto key=who+" | "+sharp+" | "+cut; const auto& g=b.play(at-b.filters.begin(),eff,scene,"8="+sharp+" 14="+cut); const V v=curve(g,s);
      if(write){ std::printf("curve | %s |",key.c_str()); for(double x:v) std::printf(" %.2f",x); std::printf("\n"); continue; }
      const auto old=c.curves.find(key); if(!g.good || old==c.curves.end() || old->second.size()!=v.size()){ missing=g.good?"no stored curve for "+key:"not a number at "+key; continue; }
      seen++; for(size_t i=0;i<v.size();i++){ const double was=old->second[i]; if(s.gate && std::max(was,v[i])<-50) continue;
        if(const double d=std::abs(v[i]-was);d>worst){ worst=d; char t[200]; std::snprintf(t,200,"%.2f dB instead of %.2f at %s, Sharpness %s, Max cut %s;",v[i],was,place(s,(int)i).c_str(),sharp.c_str(),cut.c_str()); text=t; } } }
    if(write) { require(missing.empty(),missing); continue; }
    const bool ok=missing.empty() && worst<=c.tolerance; failures+=!ok;
    if(missing.empty()) std::printf("%s curves %s %s, %s | %s largest difference %.2f dB in %d curves, at most %.2f\n",ok?"PASS":"FAIL",name.c_str(),eff?"Efficient":"Live",scene.c_str(),text.c_str(),worst,seen,c.tolerance);
    else std::printf("FAIL curves %s %s, %s | %s\n",name.c_str(),eff?"Efficient":"Live",scene.c_str(),missing.c_str());
    std::fflush(stdout); } }

int main(int argc,char** argv) try {
  require(argc>=4,"usage: see the top of contract.cpp"); const std::string cmd=argv[1]; require(cmd=="controls"||cmd=="run"||cmd=="original"||cmd=="lists"||cmd=="misses"||cmd=="steady"||cmd=="show"||cmd=="show-original"||cmd=="curves"||cmd=="measure"||cmd=="starts","unknown command "+cmd);
  Bench b(argv[2],argv[3],cmd.find("original")!=std::string::npos);
  misses=cmd=="misses"; if(cmd=="lists") lists(b);
  else if(cmd=="controls") controls(b);
  else if(cmd=="starts"){ Fx e(b.fx); for(int id=1;id<=250;id++) if(ysfx_slider_exists(e.p,id-1)) std::printf("%d=%.10g ",id,ysfx_slider_get_value(e.p,id-1)); std::printf("\n"); }
  else if(cmd=="curves"||cmd=="measure"){ const std::string sh=argc>4?argv[4]:"0/1"; curves(b,std::stoi(sh),std::stoi(sh.substr(sh.find('/')+1)),cmd=="measure"); }
  else if(cmd=="steady"){ require(argc>5,"steady needs two scripts and a shard"); Bench now(argv[2],argv[4],false); const std::string sh=argv[5]; steady(b,now,std::stoi(sh),std::stoi(sh.substr(sh.find('/')+1))); }
  else { const std::string sh=argc>4?argv[4]:"0/1"; run(b,std::stoi(sh),std::stoi(sh.substr(sh.find('/')+1)),cmd.rfind("show",0)==0); }
  return failures?1:0;
} catch(const std::exception& e){ std::printf("FAIL contract | %s\n",e.what()); return 2; }
