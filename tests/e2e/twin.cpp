// SPDX-License-Identifier: GPL-3.0-or-later
// The twin test. Whatever a host and a user do to the plug-in, it must then sound and look exactly like
// a brand-new one that loads the same project. One instance (the veteran) lives through a random life:
// play, stop, seek, sample-rate and block changes, editor open and close, project save and load, clicks,
// drags, wheel, keys, menus, automation. Then both play the same material and everything must match.
// Nothing here knows how the plug-in should look, so no reference pictures need updating.
//   sfs_twin fuzz   <script.jsfx> <native.jsfx> <output dir> <first seed> <count>
//   sfs_twin replay <script.jsfx> <native.jsfx> <output dir> <regressions.txt>
//   sfs_twin once   <script.jsfx> <native.jsfx> <output dir> "<steps>"
// A failing life is cut down to the fewest steps that still fail, printed in the regressions.txt format.
#include "cases.h"
#include <csignal>
#include <cstdio>
#include <optional>
#include <sstream>
#include <sys/time.h>
#include <unistd.h>

// The script reads the wall clock (meters, notices, double clicks). Virtual time makes every run repeatable.
static double now_s=1.7e9;
extern "C" int gettimeofday(struct timeval* __restrict tv,void* __restrict) noexcept {
  tv->tv_sec=(time_t)now_s; tv->tv_usec=(suseconds_t)((now_s-(double)tv->tv_sec)*1e6); return 0; }

namespace {
using Audio=std::vector<double>;
using Picture=std::vector<uint32_t>;

// ------------------------------------------------------------------ the life of a plug-in, as plain text
struct Step { std::string op; std::vector<double> a; double arg(size_t i,double d=0) const { return i<a.size()?a[i]:d; } };
using Life=std::vector<Step>;
std::string text(const Life& l){
  std::ostringstream o; o.precision(9);
  for(size_t i=0;i<l.size();i++){ o<<(i?" ":"")<<l[i].op; for(size_t k=0;k<l[i].a.size();k++) o<<(k?",":":")<<l[i].a[k]; }
  return o.str(); }
Life parse(const std::string& s){
  Life l; std::istringstream in(s); std::string w;
  while(in>>w){ Step st; const auto c=w.find(':'); st.op=w.substr(0,c);
    if(c!=std::string::npos){ std::istringstream v(w.substr(c+1)); std::string n; while(std::getline(v,n,',')) st.a.push_back(std::stod(n)); }
    l.push_back(st); }
  return l; }

// ------------------------------------------------------------------ a copy of the script that logs its text
constexpr uint32_t log_at=8200000; constexpr int log_cols=40, log_chars=30;
enum class Drawn { label, button, popup };
struct Item { Drawn kind; int x,y,w,h; bool font_ok,fits; std::string s; };
void replace_once(std::string& s,const std::string& old,const std::string& now){
  const auto at=s.find(old); require(at!=std::string::npos && s.find(old,at+1)==std::string::npos,"the text log no longer fits the script; every label must be drawn by label() or center(): "+old);
  s.replace(at,old.size(),now); }
std::string instrument(const std::string& path){
  std::string s=script(path);
  size_t calls=0; for(size_t p=0;(p=s.find("gfx_drawstr(",p))!=std::string::npos;p++) calls++;
  require(calls==1,"draw text only through label() or center(), so the text checks see it");
  replace_once(s,"gfx_x=x; gfx_y=y; gfx_drawstr(str);",
    "gfx_x=x; gfx_y=y;\n"
    "  lab_n<600 ? (lab_p="+std::to_string(log_at)+"+40*lab_n;lab_n+=1;gfx_measurestr(str,lab_w,lab_h);\n"
    "    lab_p[0]=x;lab_p[1]=y;lab_p[2]=lab_w;lab_p[3]=lab_h;lab_p[4]=gfx_getfont(#lab_face)==font-1;lab_p[5]=lab_tight;\n"
    "    lab_p[6]=0;lab_i=0;loop(30,lab_p[10+lab_i]=lab_i<strlen(str)?str_getchar(str,lab_i):0;lab_i+=1;););\n"
    "  gfx_drawstr(str);");
  replace_once(s,"  label(x+(w-t)*.5,y+(h-u)*.5,font,c,str);","  lab_tight=t>w+2;label(x+(w-t)*.5,y+(h-u)*.5,font,c,str);lab_tight=0;");
  // Buttons and pop-ups go into the same log: a label may not run into a button it does not belong to.
  for(auto [head,kind]:{std::pair{"  hot=hit(x,y,w,h) && state>=0;pressed=hot&&down;","1"},std::pair{"  ink(0x03080f,.24);gfx_rect(x+4,y+6,w,h);","2"}})
    replace_once(s,head,std::string("  lab_n<600 ? (lab_p=")+std::to_string(log_at)+"+40*lab_n;lab_n+=1;lab_p[0]=x;lab_p[1]=y;lab_p[2]=w;lab_p[3]=h;lab_p[4]=1;lab_p[5]=0;lab_p[6]="+kind+";lab_p[10]=0;);\n"+head);
  const std::string name=path+" with a text log"; scripts()[name]=s; return name; }

// ------------------------------------------------------------------ test material: a pure function of position
void material(long pos,double rate,double& l,double& r){
  if(pos<0){ l=r=0; return; }
  const double t=pos/rate; uint64_t z=(uint64_t)pos*0x9E3779B97F4A7C15ull; z=(z^(z>>30))*0xBF58476D1CE4E5B9ull; z=(z^(z>>27))*0x94D049BB133111EBull; z^=z>>31;
  const double a=(double)(z&0xffffff)/0x800000-1, b=(double)((z>>24)&0xffffff)/0x800000-1, beat=std::exp(-12*std::fmod(t,.25));
  const double mid=.25*std::sin(2*M_PI*180*t)+.18*std::sin(2*M_PI*1230*t)*(.5+.5*std::sin(2*M_PI*1.7*t))+.12*std::sin(2*M_PI*3100*t)+.2*a*beat, side=.07*b+.08*std::sin(2*M_PI*7400*t)*beat;
  l=mid+side; r=mid-side; }

// ------------------------------------------------------------------ one plug-in in one host
const char* const view_settings[]={"more","guide","carved","flat","hide_peaks","show_gr_hold","head","end_hist","lift_ui"};   // the editor's own view and undo list, not part of a project
double allowed=0;   // largest sound difference a trial accepts; above 0 only while judge() repeats a listed case
std::map<std::string,int> known;   // tests/e2e/known.txt: open cosmetic findings, and how often each was seen
struct Host {
  Fx fx; double rate=48000,next_frame=0; int block=512; bool playing=false,open=false; long position=0;
  int w=1120,h=680,mx=-1,my=-1,mods=0,choice=0; Picture canvas; std::string broken,suspect; Audio heard;
  bool listen=false; int frames=0;
  explicit Host(const std::string& script):fx(script){}
  void fail(const std::string& s){ if(broken.empty()) broken=s; }
  void start(){ fx.start((int)rate,block); }
  void transport(bool on){ playing=on; tell(); }
  void tell(){ ysfx_time_info_t t{120,playing?1u:0u,position/rate,position/rate*2,{4,4}}; ysfx_set_time_info(fx.p,&t); }
  // Click the Cut / Lift switch: 1 the Lift side, 0 the Cut side.
  void s_click(double side){ if(!open) return; mx=(int)*fx.var("sw_x")+10; my=(int)(*fx.var("bar_y_top")+*fx.var("bar_h")*(side>.5?.75:.25)); mods=0; tick(); tick(ysfx_button_left); tick(); }
  static int32_t menu(void* self,const char* items,int32_t,int32_t){
    auto& me=*(Host*)self; std::unique_ptr<ysfx_menu_t,decltype(&ysfx_menu_free)> m(ysfx_parse_menu(items),ysfx_menu_free);
    int last=0; if(m) for(uint32_t i=0;i<m->insn_count;i++) if(m->insns[i].opcode==ysfx_menu_item) last=std::max(last,(int)m->insns[i].id);
    const int pick=last?me.choice%(last+1):0;
    auto* native=me.fx.var("native_host"); if(!native || *native==0) return pick;
    if(pick) *me.fx.var("native_result")=pick;
    return 0; }
  void window(bool on){
    open=on; ysfx_gfx_config_t gc{};
    if(on){ canvas.assign((size_t)w*h,0xff000000); gc.user_data=this; gc.show_menu=menu; gc.pixels=(uint8_t*)canvas.data(); gc.pixel_width=w; gc.pixel_height=h; gc.pixel_stride=w*4; gc.scale_factor=1; }
    ysfx_gfx_setup(fx.p,&gc); next_frame=now_s; }
  void frame(int buttons=0,double wheel=0){
    if(!open) return;
    frames++; if(auto* n=fx.var("lab_n")) *n=0;
    ysfx_gfx_update_mouse(fx.p,mods,mx,my,buttons,wheel*120,0); ysfx_gfx_run(fx.p); check_labels(); }
  std::vector<Item> drawn(){
    std::vector<Item> all; auto* n=fx.var("lab_n"); if(!n || !*n) return all; const int count=(int)*n; std::vector<double> m((size_t)count*log_cols); ysfx_read_vmem(fx.p,log_at,m.data(),(uint32_t)m.size());
    for(int i=0;i<count;i++){ const double* q=&m[(size_t)i*log_cols]; Item t{(Drawn)(int)q[6],(int)std::floor(q[0]),(int)std::floor(q[1]),(int)q[2],(int)q[3],q[4]!=0,q[5]==0,{}}; for(int k=0;k<log_chars && q[10+k];k++) t.s+=(char)q[10+k]; all.push_back(t); }
    return all; }
  // A click may change the layout half way through a frame, so a label must be wrong in two drawn frames in a row.
  void check_labels(){
    const auto all=drawn(); if(all.empty()) return; std::string wrong;
    const auto overlap=[](const Item& a,const Item& b){ return std::min(a.x+a.w,b.x+b.w)-std::max(a.x,b.x)>2 && std::min(a.y+a.h,b.y+b.h)-std::max(a.y,b.y)>2; };
    size_t popup=all.size(); for(size_t i=0;i<all.size();i++) if(all[i].kind==Drawn::popup){ popup=i; break; }   // pop-ups cover what is under them
    const double pl=fx.var("left")?*fx.var("left"):0, pr=fx.var("right")?*fx.var("right"):0, pt=fx.var("top")?*fx.var("top"):0, pb=fx.var("bottom")?*fx.var("bottom"):0;
    const auto in_plot=[&](const Item& t){ return t.x>=pl-2 && t.x+t.w<=pr+2 && t.y>=pt-2 && t.y+t.h<=pb+2; };
    for(size_t i=0;i<all.size();i++){ const auto& t=all[i]; if(t.kind!=Drawn::label || t.s.empty()) continue;
      const std::string at=" \""+t.s+"\" at "+std::to_string(t.x)+","+std::to_string(t.y)+" size "+std::to_string(t.w)+"x"+std::to_string(t.h);
      const auto bad=[&](const char* what){ const std::string s=what+at; for(auto& k:known) if(s.rfind(k.first,0)==0){ k.second++; return; } if(wrong.empty()) wrong=s; };
      if(!t.font_ok) bad("text drawn without its font:");
      if(!t.fits) bad("text wider than its box:");
      if(t.x<-1 || t.y<-1 || t.x+t.w>w+1 || t.y+t.h>h+1) bad("text outside the window:");
      for(size_t k=0;k<i;k++) if(all[k].kind==Drawn::label && all[k].s==t.s && all[k].x==t.x && all[k].y==t.y) bad("text drawn twice in one frame:");
      // Catch text overlapping text inside the same layer (chrome/strip/header/drawer/axes, or inside the same popup card).
      const size_t layer_start=i<popup?0:popup;
      for(size_t k=layer_start;k<i;k++){
        if(all[k].kind==Drawn::popup && i>=popup){ continue; }
        if(all[k].kind!=Drawn::label || all[k].s.empty() || !overlap(t,all[k])) continue;
        if(i<popup && in_plot(t) && in_plot(all[k])) continue; // two random points may share coordinates on the plot
        bool separate_popup=false;
        if(i>=popup) for(size_t p=k+1;p<i;p++) if(all[p].kind==Drawn::popup) separate_popup=true;
        if(!separate_popup) bad("text overlaps text:");
      }
      for(size_t k=0;k<popup && i<popup;k++) if(const auto& b=all[k]; b.kind==Drawn::button && overlap(t,b) && !(t.x+t.w/2>=b.x && t.x+t.w/2<b.x+b.w && t.y+t.h/2>=b.y && t.y+t.h/2<b.y+b.h)) bad("text runs into a button:"); }
    if(!wrong.empty() && !suspect.empty()) fail(wrong);
    suspect=wrong; }
  void run(double seconds){
    const long blocks=std::max(1L,(long)(seconds*rate/block)); Audio b((size_t)block*2);
    for(long k=0;k<blocks;k++){
      for(int i=0;i<block;i++) if(playing) material(position+i,rate,b[i],b[block+i]); else b[i]=b[block+i]=0;
      tell(); double* p[2]={b.data(),b.data()+block}; fx.run(p,2,block);
      for(double v:b) if(!std::isfinite(v) || std::abs(v)>16) fail("output not finite or far too loud");
      if(listen) heard.insert(heard.end(),b.begin(),b.end());
      if(playing) position+=block;
      now_s+=block/rate; while(open && now_s>=next_frame){ frame(); next_frame+=.05; } } }
  void tick(int buttons=0,double wheel=0){ now_s+=.05; frame(buttons,wheel); next_frame=now_s+.05; }
  void pointer(const Step& s,size_t i){ mx=(int)s.arg(i); my=(int)s.arg(i+1); }

  std::unique_ptr<ysfx_state_t,decltype(&ysfx_state_free)> save(){ return {ysfx_save_state(fx.p),ysfx_state_free}; }
  void step(const Step& s){
    const auto& o=s.op;
    if(o=="play") transport(true); else if(o=="stop") transport(false);
    else if(o=="seek") position=(long)(s.arg(0)*rate);
    else if(o=="rate"){ rate=s.arg(0,48000); start(); }
    else if(o=="block"){ block=(int)s.arg(0,512); start(); }
    else if(o=="run") run(s.arg(0,300)/1000);
    else if(o=="open") window(true); else if(o=="close") window(false);
    else if(o=="size"){ w=(int)s.arg(0,1120); h=(int)s.arg(1,680); if(open) window(true); }
    else if(o=="set") fx.set((int)s.arg(0,1),s.arg(1));
    else if(o=="state"){ auto st=save(); if(!st || !ysfx_load_state(fx.p,st.get())) fail("the plug-in refused its own state"); }
    else if(!open) return;   // a closed window gets no mouse or keys
    else if(o=="move"){ pointer(s,0); tick(); }
    else if(o=="click"){ pointer(s,0); mods=(int)s.arg(2); choice=(int)s.arg(3); tick(); tick(ysfx_button_left); tick(); mods=0; tick(); }
    else if(o=="side"){ s_click(s.arg(0)); }
    else if(o=="double"){ pointer(s,0); for(int k=0;k<2;k++){ tick(ysfx_button_left); tick(); } }
    else if(o=="right"){ pointer(s,0); choice=(int)s.arg(2); tick(); tick(ysfx_button_right); tick(); tick(); }
    else if(o=="drag"){ pointer(s,0); mods=(int)s.arg(4); tick(); tick(ysfx_button_left); for(int k=1;k<=4;k++){ mx=(int)(s.arg(0)+(s.arg(2)-s.arg(0))*k/4); my=(int)(s.arg(1)+(s.arg(3)-s.arg(1))*k/4); tick(ysfx_button_left); } tick(); mods=0; }
    else if(o=="wheel"){ pointer(s,0); mods=(int)s.arg(3); tick(); tick(0,s.arg(2,1)); tick(); mods=0; }
    else if(o=="key"){ ysfx_gfx_add_key(fx.p,0,(uint32_t)s.arg(0),true); ysfx_gfx_add_key(fx.p,0,(uint32_t)s.arg(0),false); tick(); }
    else require(false,"unknown step "+o); }
};

// ------------------------------------------------------------------ pictures
int different(const Picture& a,const Picture& b){ int n=0; for(size_t i=0;i<a.size();i++) n+=(a[i]&0xffffff)!=(b[i]&0xffffff); return n; }
std::string where(const Picture& a,const Picture& b,int w){ int x0=1<<30,y0=1<<30,x1=-1,y1=-1; for(size_t i=0;i<a.size();i++) if((a[i]&0xffffff)!=(b[i]&0xffffff)){ const int x=(int)(i%w),y=(int)(i/w); x0=std::min(x0,x); x1=std::max(x1,x); y0=std::min(y0,y); y1=std::max(y1,y); }
  return std::to_string(x0)+","+std::to_string(y0)+" to "+std::to_string(x1)+","+std::to_string(y1); }
void ppm(const std::string& path,const Picture& a,int w){ std::ofstream f(path,std::ios::binary); f<<"P6 "<<w<<" "<<a.size()/w<<" 255\n"; for(uint32_t v:a){ const char c[3]={(char)(v>>16),(char)(v>>8),(char)v}; f.write(c,3); } }
// Old pixels in the plot, which every frame must cover during playback. The two instances get different ones, so any
// pixel left standing differs. The bars above and below are redrawn only when they change.
void litter(Host& h,uint32_t s){ const int from=(int)*h.fx.var("top")-2,to=from+(int)*h.fx.var("height")+6;
  for(int i=std::max(0,from)*h.w;i<std::min(to,h.h)*h.w;i++){ s=s*1664525u+1013904223u; h.canvas[i]=0xff000000|(s>>8); } }

struct Scripts { std::string js,native; };
struct Verdict { std::string what; Picture veteran,twin; int w=0; };
std::string kind(const std::string& s){ return s.substr(0,s.find(':')); }

// The last scene, the same for both: play 4.5 s of silence and two seconds of sound, look and listen.
constexpr long lead_in=216000;   // held peaks let go within four seconds
struct Scene { Audio audio; std::vector<Picture> frames; int delay; };
Scene scene(Host& h,uint32_t old_pixels){
  h.heard.clear(); h.listen=true; h.next_frame=now_s; Scene s;
  h.run(4); for(int part=0;part<5;part++){ h.run(.5); if(h.open){ if(h.playing) litter(h,old_pixels); h.mx=-1-part%2; h.tick(); h.tick(); s.frames.push_back(h.canvas); } }
  h.listen=false; s.audio=h.heard; s.delay=h.fx.delay(); return s; }

Verdict live(const std::string& script,const Life& life,Scene* out=nullptr){
  now_s=1.7e9; Host v(script); v.start();
  for(const auto& s:life){ v.step(s); if(!v.broken.empty()) return {v.broken+" (after \""+text({s})+"\")",{},{},0}; }
  if(!v.open) v.window(true);
  v.mx=v.my=-1; v.mods=0; v.step({"key",{27}}); v.step({"key",{27}});   // leave number entry and deselect
  if(auto* f=v.fx.var("freeze")) *f=0;
  v.transport(false); v.run(2.5);   // meters and notices run out
  const bool setup=v.rate!=48000 || v.block!=512; v.rate=48000; v.block=512; if(setup) v.start();
  v.run(.1);
  auto state=v.save(); std::map<std::string,double> view; for(auto* n:view_settings) if(auto* p=v.fx.var(n)) view[n]=*p;
  const double curtain=now_s; v.position=-lead_in; v.transport(true); Scene a=scene(v,1);
  if(!v.broken.empty()) return {v.broken+" (in the last scene)",{},{},0};

  // The twin: a new instance that loads the project, starts playing, and only then opens its editor.
  now_s=curtain; Host t(script); t.w=v.w; t.h=v.h; require(state && ysfx_load_state(t.fx.p,state.get()),"load the project");
  t.position=-lead_in; t.transport(true); t.start(); t.window(true); for(auto& [n,x]:view) *t.fx.var(n.c_str())=x;
  Scene b=scene(t,2);
  if(!t.broken.empty()) return {t.broken+" (in a brand-new instance)",{},{},0};
  for(int i=0;i<385;i++) if(ysfx_slider_exists(v.fx.p,i) && ysfx_slider_get_value(v.fx.p,i)!=ysfx_slider_get_value(t.fx.p,i)) return {"setting lost by save and load: parameter "+std::to_string(i+1),{},{},0};
  if(a.delay!=b.delay) return {"reported delay: "+std::to_string(a.delay)+" samples, a new instance reports "+std::to_string(b.delay),{},{},0};
  double peak=0; size_t first=0; for(size_t i=a.audio.size();i-->0;) if(a.audio[i]!=b.audio[i]){ peak=std::max(peak,std::abs(a.audio[i]-b.audio[i])); first=i; }
  if(peak>allowed) return {"sound: differs from a new instance by "+std::to_string(20*std::log10(peak))+" dBFS from "+std::to_string(first/1024*512/48000.)+" s",{},{},0};
  for(size_t f=0;f<a.frames.size();f++) if(const int n=different(a.frames[f],b.frames[f])) return {"picture: "+std::to_string(n)+" pixels differ from a new instance, in "+where(a.frames[f],b.frames[f],v.w),a.frames[f],b.frames[f],v.w};
  // With Threshold at its ceiling and Lift off the plug-in is a plain delay of exactly the length it reports.
  v.transport(false); v.fx.set(1100,0); v.run(.5); for(auto [id,x]:Params{{2,28},{5,100},{6,0},{153,0},{23,0}}) v.fx.set(id,x); if(auto* p=v.fx.var("lab_bypass")) *p=0;
  v.position=0; v.transport(true); v.listen=true; v.heard.clear(); v.run(.5);
  for(size_t i=0;i<v.heard.size()/2;i++){ const long at=(long)(i/512*512+i%512),in=at-v.fx.delay(); double l=0,r=0; if(in>=0) material(in,48000,l,r);
    if(v.heard[i/512*1024+i%512]!=l || v.heard[i/512*1024+512+i%512]!=r) return {"latency: output is not the input delayed by the reported "+std::to_string(v.fx.delay())+" samples, from sample "+std::to_string(i),{},{},0}; }
  if(out) *out=std::move(a);
  return {}; }

// The script and the native kernels are two builds of one plug-in: same picture, same sound.
Verdict trial(const Scripts& s,const Life& life){
  Scene a,b; auto v=live(s.native,life,&a); if(!v.what.empty()){ v.what="native "+v.what; return v; }
  v=live(s.js,life,&b); if(!v.what.empty()){ v.what="JSFX "+v.what; return v; }
  double peak=0; for(size_t i=0;i<a.audio.size();i++) peak=std::max(peak,std::abs(a.audio[i]-b.audio[i]));
  if(peak>1e-7) return {"native and JSFX sound: differ by "+std::to_string(20*std::log10(peak))+" dBFS",{},{},0};
  return {}; }

// ------------------------------------------------------------------ random lives
Life random_life(uint32_t seed){
  std::mt19937 g(seed),shelves(seed+7919); auto real=[&](double a,double b){ return std::uniform_real_distribution<double>(a,b)(g); }; auto whole=[&](int a,int b){ return std::uniform_int_distribution<int>(a,b)(g); };
  auto r2=[](double v){ return std::round(v*100)/100; };
  Life l; int w=1120,h=680; const int steps=whole(3,16);
  auto xy=[&](std::vector<double>& a){ const int area=whole(0,9); a.push_back(area<6?whole(47,w-63):whole(0,w-1)); a.push_back(area<6?whole(80,h-110):area==6?whole(0,47):area==7?whole(50,78):whole(h-110,h-1)); };
  auto point=[&]{ const int j=whole(0,31); l.push_back({"set",{24.+4*j,1}}); l.push_back({"set",{25.+4*j,std::round(20*std::pow(1000,real(0,1)))}}); l.push_back({"set",{26.+4*j,r2(real(-30,12))}}); l.push_back({"set",{27.+4*j,r2(std::pow(10,real(-.5,1.5)))}});
    if(whole(0,1)){ double b=whole(0,8); if(!whole(0,2)){ const double e=.02+.001*whole(0,401); b=b==8?b-e:b+e; } l.push_back({"set",{187.+j,b}}); } if(!whole(0,3)) l.push_back({"set",{219.+j,r2(real(0,6))}});
    // A shelf as the window makes it: its own Sharp and Steepness, and an Edge. Own dice, so the other steps stay the same.
    if(shelves()%3==0){ const int shape=std::array<int,6>{1,2,4,5,7,8}[shelves()%6]; const double tag=.463+1e-6*(181*(shelves()%201)+shelves()%181);
      l.push_back({"set",{187.+j,shape==8?shape-tag:shape+tag}}); l.push_back({"set",{2001.+j,(double)(5*(shelves()%21))}});
      if(shelves()%3==0){ l.push_back({"set",{26.+4*j,-36}}); l.push_back({"set",{3001.+j,.5*(shelves()%49)}}); } } };
  if(whole(0,3)) l.push_back({"open",{}});
  for(int i=0;i<steps;i++) switch(whole(0,21)){
    case 0: case 1: l.push_back({"play",{}}); break;
    case 2: l.push_back({"stop",{}}); break;
    case 3: l.push_back({"seek",{r2(real(0,60))}}); break;
    case 4: l.push_back({"rate",{(double)std::array<int,5>{44100,48000,88200,96000,192000}[whole(0,4)]}}); break;
    case 5: l.push_back({"block",{(double)std::array<int,6>{32,64,128,480,1024,2048}[whole(0,5)]}}); break;
    case 6: l.push_back({"open",{}}); break;
    case 7: l.push_back({"close",{}}); break;
    case 8: l.push_back({"state",{}}); break;
    case 9: case 10: point(); break;
    case 11: { const int id=std::array<int,16>{1,2,3,4,5,6,7,8,11,12,13,14,15,16,17,23}[whole(0,15)]; const double lo=id==2?-12:id==6?-12:id==16?-100:0, hi=id==2?28:id==6?12:id==8?150:id==13||id==14?24:id==17?2:id==23?1:100; l.push_back({"set",{(double)id,id==17||id==23?whole((int)lo,(int)hi):r2(real(lo,hi))}}); break; }
    case 12: l.push_back({"set",{18,(double)whole(0,2)}}); break;
    case 13: l.push_back({"set",{152,(double)whole(0,1)}}); break;
    case 14: if(whole(0,1)) l.push_back({"set",{186,(double)(5*whole(0,8))}}); else l.push_back({"set",{1100,.5*whole(0,18)}}); break;
    case 15: { const auto s=std::array<std::array<int,2>,4>{{{1120,680},{760,500},{1500,900},{2240,1360}}}[whole(0,3)]; w=s[0]; h=s[1]; l.push_back({"size",{(double)w,(double)h}}); break; }
    case 16: case 17: { Step s{"click",{}}; xy(s.a); s.a.push_back(whole(0,5)?0:(double)(1<<whole(2,4))); s.a.push_back(whole(0,12)); l.push_back(s); break; }
    case 18: { Step s{"drag",{}}; xy(s.a); xy(s.a); s.a.push_back(whole(0,4)?0:(double)(1<<whole(2,4))); l.push_back(s); break; }
    case 19: { Step s{whole(0,1)?"right":"double",{}}; xy(s.a); s.a.push_back(whole(0,14)); l.push_back(s); break; }
    case 20: { Step s{"wheel",{}}; xy(s.a); s.a.push_back(whole(0,1)?1:-1); s.a.push_back(0); l.push_back(s); break; }
    default: l.push_back({"key",{(double)std::array<int,8>{27,8,13,98,115,49,50,46}[whole(0,7)]}}); }
  // Time passes between steps.
  Life out; for(auto& s:l){ out.push_back(s); if(s.op!="set" || !whole(0,3)) out.push_back({"run",{(double)(whole(0,4)?whole(20,400):whole(400,2500))}}); }
  // Every third life works on the Lift side of the window too. A generator of its own keeps the others as they were.
  if(seed%3==1){ std::mt19937 q(seed); auto pick=[&](double a,double b){ return std::round(100*std::uniform_real_distribution<double>(a,b)(q))/100; };
    Life more{{"open",{}},{"side",{1}},{"set",{1100,pick(1,9)}}};
    for(int i=0;i<3;i++){ const int k=(int)pick(0,5.99); more.push_back({"set",{1105.+4*k,std::floor(pick(0,2.99))}}); more.push_back({"set",{1106.+4*k,std::round(20*std::pow(1000,pick(0,1)))}}); more.push_back({"set",{1107.+4*k,pick(.1,9)}}); more.push_back({"set",{1108.+4*k,pick(.4,3)}}); }
    more.push_back({"set",{1101.+std::floor(pick(0,3.99)),pick(0,100)}});
    if(seed%2) more.push_back({"set",{1129,pick(-90,-30)}});
    out.insert(out.begin(),more.begin(),more.end()); if(seed%6==1) out.push_back({"side",{0}}); }
  return out; }

Life shrink(const Scripts& s,Life life,const std::string& what){
  const auto same=[&](const Life& l){ try { return kind(trial(s,l).what)==kind(what); } catch(const std::exception&){ return false; } };
  for(size_t chunk=std::max<size_t>(1,life.size()/2);;){ bool cut=false;
    for(size_t i=0;i<life.size();){ Life l=life; l.erase(l.begin()+i,l.begin()+std::min(life.size(),i+chunk)); if(same(l)){ life=l; cut=true; } else i+=chunk; }
    if(chunk>1) chunk=(chunk+1)/2; else if(!cut) break; }
  return life; }

char current[8192];
void crashed(int){ const char a[]="FAIL crash | "; (void)!write(1,a,sizeof a-1); (void)!write(1,current,strlen(current)); (void)!write(1,"\n",1); _exit(3); }
}

int main(int argc,char** argv) try {
  require(argc>5,"usage: see the top of twin.cpp"); setvbuf(stdout,nullptr,_IOLBF,0);
  for(int s:{SIGSEGV,SIGFPE,SIGABRT,SIGILL,SIGBUS}) signal(s,crashed);
  if(const char* path=getenv("SFS_KNOWN")){ std::ifstream in(path); std::string line; while(std::getline(in,line)) if(!line.empty() && line[0]!='#') known[line]=0; }
  const std::string mode=argv[1],dir=argv[4]; const Scripts s{instrument(argv[2]),instrument(argv[3])}; int failures=0;
  const auto judge=[&](const std::string& name,const Life& life,bool cut){
    std::snprintf(current,sizeof current,"%s | %s",name.c_str(),text(life).c_str());
    Life l=life; auto v=trial(s,l);
    if(v.what.empty()){ if(mode!="fuzz") std::printf("PASS %s | %zu steps\n",name.c_str(),l.size()); return; }
    if(cut){ l=shrink(s,l,v.what); v=trial(s,l); }
    // A listed sound case: exactly these steps, and every other check of the trial must still pass.
    if(auto k=known.find("sound below -200 dBFS after: "+text(l)); k!=known.end()){
      allowed=1e-10; const auto again=trial(s,l); allowed=0; if(again.what.empty()){ k->second++; return; } v=again; }
    std::printf("FAIL %s | %s | %s\n",name.c_str(),v.what.c_str(),text(l).c_str()); failures++;
    if(v.w){ std::string f=name; for(char& c:f) if(!isalnum((unsigned char)c)) c='-'; ppm(dir+"/"+f+".veteran.ppm",v.veteran,v.w); ppm(dir+"/"+f+".new.ppm",v.twin,v.w); } };
  if(mode=="fuzz"){ const uint32_t first=(uint32_t)std::stoul(argv[5]); const int count=argc>6?std::stoi(argv[6]):1;
    for(int i=0;i<count && failures<3;i++) judge("life "+std::to_string(first+i),random_life(first+i),true);
    if(!failures) std::printf("PASS lives %u to %u | %d random lives end like a new instance\n",first,first+count-1,count); }
  else if(mode=="once") judge("life",parse(argv[5]),false);
  else if(mode=="replay"){ std::ifstream in(argv[5]); require(bool(in),"cannot read the regressions"); std::string line;
    while(std::getline(in,line)){ const auto bar=line.find('|'); if(line.empty() || line[0]=='#' || bar==std::string::npos) continue;
      std::string name=line.substr(0,bar); while(!name.empty() && name.back()==' ') name.pop_back(); judge(name,parse(line.substr(bar+1)),false); } }
  else require(false,"unknown mode "+mode);
  for(auto& [line,count]:known) if(count) std::printf("KNOWN %s | seen %d times\n",line.c_str(),count);
  return failures?1:0;
} catch(const std::exception& e){ std::printf("FAIL %s | stopped\n",e.what()); return 2; }
