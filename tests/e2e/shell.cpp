// SPDX-License-Identifier: GPL-3.0-or-later
// The twin test for the VST3/CLAP shell (src/Plugin.cpp): the real processor and the real editor component,
// driven by a small host without a display. twin.cpp covers the script; this covers what wraps it:
// prepareToPlay, play head, float and double blocks, parameters, state, the editor's image and mouse.
//   sfs_shell lives <first seed> <count>
//   sfs_shell names                        lane texts, parameter count, layouts
//   sfs_shell edits                        what the window tells the host, feedback text, typed Edge
#include <juce_audio_processors/juce_audio_processors.h>
#include <ysfx.h>
#include <cstdio>
#include <random>
#include <sys/time.h>

static double now_s=1.7e9;   // the script's clock (JUCE timers use another one and never fire here)
extern "C" int gettimeofday(struct timeval* __restrict tv,void* __restrict) noexcept {
  tv->tv_sec=(time_t)now_s; tv->tv_usec=(suseconds_t)((now_s-(double)tv->tv_sec)*1e6); return 0; }

namespace {
using Floats=std::vector<float>;
struct Transport final : juce::AudioPlayHead {
  bool playing=false; double seconds=0;
  juce::Optional<PositionInfo> getPosition() const override { PositionInfo p; p.setIsPlaying(playing); p.setTimeInSeconds(seconds); p.setBpm(120.0); return p; } };
struct Host {
  Transport transport; std::unique_ptr<juce::AudioProcessor> plug{createPluginFilter()}; std::unique_ptr<juce::AudioProcessorEditor> editor;
  double rate=48000; int block=512; bool dbl=false; long position=0; int since=0; Floats heard; bool listen=false;
  Host(){ plug->setPlayHead(&transport); prepare(); }
  ~Host(){ editor.reset(); }
  void prepare(){ plug->setRateAndBufferSizeDetails(rate,block); plug->prepareToPlay(rate,block); }
  void open(){ if(!editor){ editor.reset(plug->createEditor()); look(); } }
  // Releasing the mouse outside the plot redraws at once, like the 20 Hz timer does in a host.
  void look(){ if(!editor) return; const auto at=juce::Point<float>(-5,-5); const auto t=juce::Time(); auto mouse=juce::Desktop::getInstance().getMainMouseSource();
    editor->mouseUp(juce::MouseEvent(mouse,at,{},0,0,0,0,0,editor.get(),editor.get(),t,at,t,1,false)); }
  void click(float x,float y){ if(!editor) return; const auto t=juce::Time(); auto mouse=juce::Desktop::getInstance().getMainMouseSource(); const juce::Point<float> at(x,y);
    const juce::MouseEvent e(mouse,at,juce::ModifierKeys::leftButtonModifier,0,0,0,0,0,editor.get(),editor.get(),t,at,t,1,false);
    editor->mouseDown(e); now_s+=.05; editor->mouseUp(e); now_s+=.05; look(); }
  template<class T> void blocks(double seconds){
    juce::AudioBuffer<T> b(plug->getTotalNumInputChannels(),block); juce::MidiBuffer midi;
    for(long k=(long)(seconds*rate/block);k-->0;){
      b.clear(); if(transport.playing && position>=0) for(int i=0;i<block;i++){ const double t=(position+i)/rate, m=.3*std::sin(2*M_PI*220*t)+.2*std::sin(2*M_PI*3100*t)*std::exp(-12*std::fmod(t,.25)), s=.1*std::sin(2*M_PI*7000*t); b.setSample(0,i,(T)(m+s)); b.setSample(1,i,(T)(m-s)); }
      transport.seconds=position/rate; plug->processBlock(b,midi);
      if(listen) for(int c=0;c<2;c++) for(int i=0;i<block;i++) heard.push_back((float)b.getSample(c,i));
      if(transport.playing) position+=block;
      now_s+=block/rate; since+=block; if(since>=rate/20){ since=0; look(); } } }
  void run(double seconds){ dbl ? blocks<double>(seconds) : blocks<float>(seconds); }
  juce::MemoryBlock save(){ juce::MemoryBlock m; plug->getStateInformation(m); return m; }
  juce::Image picture(){ look(); return editor->createComponentSnapshot(editor->getLocalBounds(),true,1.0f); } };

int different(const juce::Image& a,const juce::Image& b){ int n=0; for(int y=0;y<a.getHeight();y++) for(int x=0;x<a.getWidth();x++) n+=a.getPixelAt(x,y)!=b.getPixelAt(x,y); return n; }
struct Scene { Floats audio; std::vector<juce::Image> pictures; int delay; };
Scene scene(Host& h){ Scene s; h.position=-216000; h.since=0; h.heard.clear(); h.listen=true; h.run(4.5); for(int i=0;i<3;i++){ h.run(.5); s.pictures.push_back(h.picture()); } s.audio=h.heard; s.delay=h.plug->getLatencySamples(); return s; }

std::string life(uint32_t seed,std::string& steps){
  std::mt19937 g(seed); auto whole=[&](int a,int b){ return std::uniform_int_distribution<int>(a,b)(g); }; auto& p=steps; now_s=1.7e9;
  Host v; const int count=whole(3,12);
  for(int i=0;i<count;i++){
    const auto& all=v.plug->getParameters();
    switch(whole(0,10)){
      case 0: v.open(); p+=" open"; break;
      case 1: v.editor.reset(); p+=" close"; break;
      case 2: case 3: v.transport.playing=true; p+=" play"; break;
      case 4: v.transport.playing=false; p+=" stop"; break;
      case 5: v.rate=std::array<double,4>{44100,48000,88200,96000}[(size_t)whole(0,3)]; v.block=std::array<int,4>{64,256,512,1024}[(size_t)whole(0,3)]; v.plug->releaseResources(); v.prepare(); p+=" prepare:"+std::to_string((int)v.rate)+","+std::to_string(v.block); break;
      case 6: { const auto m=v.save(); v.plug->setStateInformation(m.getData(),(int)m.getSize()); p+=" state"; break; }
      case 7: { const int id=std::array<int,12>{0,1,2,6,7,13,14,17,151,185,315,346}[(size_t)whole(0,11)]; const float x=(float)whole(0,100)/100; all[id]->setValueNotifyingHost(x); p+=" set:"+std::to_string(id+1)+","+std::to_string(x); break; }
      case 8: { const int j=whole(0,31); all[23+4*j]->setValueNotifyingHost(.5f); all[24+4*j]->setValueNotifyingHost((float)whole(0,100)/100); all[25+4*j]->setValueNotifyingHost((float)whole(0,60)/100); const int shape=whole(0,8); all[186+j]->setValueNotifyingHost(static_cast<juce::RangedAudioParameter*>(all[186+j])->convertTo0to1((float)(shape%3 && j%2 ? shape+(shape==8?-1:1)*(.463+1e-6*(181*(3*j)+2*j)) : shape))); all[283+j]->setValueNotifyingHost((float)(j%5)/4); p+=" point:"+std::to_string(j+1); break; }
      case 9: v.dbl=!v.dbl; p+=v.dbl?" double":" float"; v.prepare(); break;
      default: { const int x=whole(47,1050),y=whole(80,560); v.click((float)x,(float)y); p+=" click:"+std::to_string(x)+","+std::to_string(y); } }
    const int ms=whole(20,600); v.run(ms/1000.); p+=" run:"+std::to_string(ms); }
  v.open(); for(int i=0;i<2;i++){ v.editor->keyPressed(juce::KeyPress(juce::KeyPress::escapeKey)); v.look(); }   // leave number entry and deselect
  v.transport.playing=false; v.dbl=false; v.rate=48000; v.block=512; v.run(.3); v.prepare(); v.run(.3);
  // Loading rounds a value by about one float step. Repeated saving and loading must settle, close to the start.
  std::vector<float> set; for(auto* p:v.plug->getParameters()) set.push_back(p->getValue());
  auto state=v.save(); for(int i=0;;i++){ v.plug->setStateInformation(state.getData(),(int)state.getSize()); const auto next=v.save(); if(next==state) break; state=next; if(i==8) return "state: values keep moving when a project is saved and loaded again"; }
  for(size_t i=0;i<set.size();i++) if(const float now=v.plug->getParameters()[(int)i]->getValue(); std::abs(now-set[i])>1e-6f) return "state: parameter "+std::to_string(i+1)+" was at "+std::to_string(set[i])+" of its range, loads at "+std::to_string(now);
  v.run(.1); const double curtain=now_s; v.transport.playing=true; const Scene a=scene(v);
  now_s=curtain; Host t; t.plug->setStateInformation(state.getData(),(int)state.getSize()); t.transport.playing=true; t.prepare(); t.open(); const Scene b=scene(t);
  if(v.save()!=t.save()) return "state: a saved and loaded project saves differently";
  if(a.delay!=b.delay) return "reported delay "+std::to_string(a.delay)+", a new instance reports "+std::to_string(b.delay);
  float peak=0; for(size_t i=0;i<a.audio.size();i++){ if(!std::isfinite(a.audio[i])) return "output not finite"; peak=std::max(peak,std::abs(a.audio[i]-b.audio[i])); }
  if(peak>0) return "sound differs from a new instance by "+std::to_string(20*std::log10(peak))+" dBFS";
  for(size_t i=0;i<a.pictures.size();i++) if(const int n=different(a.pictures[i],b.pictures[i])) return "picture: "+std::to_string(n)+" pixels differ from a new instance";
  return {}; }

int names(){
  std::unique_ptr<juce::AudioProcessor> plug(createPluginFilter()); int wrong=0,choices=0,seen=0;
  auto* cfg=ysfx_config_new(); auto* fx=ysfx_new(cfg); ysfx_config_free(cfg); ysfx_load_file(fx,"names.jsfx",ysfx_load_ignoring_imports);
  for(auto* p:plug->getParameters()){ const auto i=(uint32_t)p->getParameterIndex(); ysfx_slider_range_t r; if(!ysfx_slider_get_range(fx,i,&r)){ wrong++; continue; } seen++;
    if(p->getName(128)!=juce::String::fromUTF8(ysfx_slider_get_name(fx,i))){ wrong++; std::printf("FAIL parameter %u is called \"%s\" | the JSFX says \"%s\"\n",i+1,p->getName(128).toRawUTF8(),ysfx_slider_get_name(fx,i)); }
    for(uint32_t k=0;k<ysfx_slider_get_enum_size(fx,i);k++){ choices++; const auto shown=p->getText((float)(k/(r.max-r.min)),128), want=juce::String::fromUTF8(ysfx_slider_get_enum_name(fx,i,k));
      if(shown!=want){ wrong++; std::printf("FAIL lane of \"%s\" shows \"%s\" | the JSFX says \"%s\"\n",p->getName(128).toRawUTF8(),shown.toRawUTF8(),want.toRawUTF8()); } } }
  ysfx_free(fx); if(!wrong && seen==347) std::printf("PASS names | %d parameters and %d choice names equal the JSFX\n",seen,choices);
  return wrong || seen!=347; }

// What the window tells the host, and texts the shell writes and reads itself.
struct Told final : juce::AudioProcessorListener { std::vector<float> last=std::vector<float>(347,-1.f);
  void audioProcessorParameterChanged(juce::AudioProcessor*,int i,float v) override { if(i>=0 && i<347) last[(size_t)i]=v; }
  void audioProcessorChanged(juce::AudioProcessor*,const ChangeDetails&) override {} };
void every(juce::Component& c,const std::function<void(juce::Component&)>& f){ f(c); for(auto* k:c.getChildren()) every(*k,f); }
int edits(){
  int wrong=0; auto check=[&](bool good,const char* what,const juce::String& seen){ if(!good) wrong++; std::printf("%s %s%s%s\n",good?"PASS":"FAIL",what,good?"":" | ",good?"":seen.toRawUTF8()); };
  // Where the preset arrow is: the same script at the same size.
  auto layout=[](int w,int h,std::initializer_list<const char*> names){ std::vector<int> out; std::vector<uint8_t> px((size_t)(w*h*4)); auto* cfg=ysfx_config_new(); auto* fx=ysfx_new(cfg); ysfx_config_free(cfg);
    ysfx_load_file(fx,"edits.jsfx",ysfx_load_ignoring_imports); ysfx_compile(fx,0); ysfx_set_sample_rate(fx,48000); ysfx_init(fx); ysfx_gfx_config_t g{}; g.pixels=px.data(); g.pixel_width=(uint32_t)w; g.pixel_height=(uint32_t)h; g.scale_factor=1; ysfx_gfx_setup(fx,&g);
    for(int i=0;i<3;i++){ now_s+=.04; ysfx_gfx_update_mouse(fx,0,-1,-1,0,0,0); ysfx_gfx_run(fx); } for(auto* n:names){ auto* v=ysfx_find_var(fx,n); out.push_back(v?(int)*v:-1); } ysfx_free(fx); return out; };
  auto value=[](Host& h,int i){ auto* p=static_cast<juce::RangedAudioParameter*>(h.plug->getParameters()[i]); return p->convertFrom0to1(p->getValue()); };
  auto set=[](Host& h,int i,float v){ auto* p=static_cast<juce::RangedAudioParameter*>(h.plug->getParameters()[i]); p->setValueNotifyingHost(p->convertTo0to1(v)); };
  const float low=1+.463f+1e-6f*(181*100+12);
  { Host h; set(h,186,low); set(h,283,100); h.open(); h.run(.3);
    const auto at=layout(h.editor->getWidth(),h.editor->getHeight(),{"pre_x","pre_w","ty","thh"}); Told told; h.plug->addListener(&told);
    now_s+=1; h.click((float)(at[0]+at[1]-12),(float)(at[2]+at[3]/2)); h.run(.3);
    check(value(h,186)<.01f,"preset step changes the shape",juce::String(value(h,186)));
    check(std::abs(told.last[283]-.5f)<1e-6f && std::abs(value(h,283)-50)<1e-4f,"preset step tells the host the new Edge","host heard "+juce::String(told.last[283])+", value "+juce::String(value(h,283)));
    h.plug->removeListener(&told); }
  for(float old:{1.46f,1.461f,1.462f}){ Host h; set(h,186,old); h.open(); h.run(.3);
    every(*h.editor,[](juce::Component& c){ if(auto* b=dynamic_cast<juce::Button*>(&c); b && b->getButtonText().containsIgnoreCase("feedback") && b->onClick) b->onClick(); });
    every(*h.editor,[](juce::Component& c){ if(auto* b=dynamic_cast<juce::ToggleButton*>(&c); b && b->getButtonText().contains("point layout") && !b->getToggleState()) b->setToggleState(true,juce::sendNotificationSync); });
    juce::String text; every(*h.editor,[&](juce::Component& c){ if(auto* e=dynamic_cast<juce::TextEditor*>(&c); e && e->getText().contains("P01:")) text=e->getText(); });
    const auto line=text.fromFirstOccurrenceOf("P01:",true,false).upToFirstOccurrenceOf("\n",false,false), want="Edge "+juce::String(juce::roundToInt((old-1.46f)*50000))+"%";
    check(line.contains(want),"feedback names an old Dynamic Shelf's Edge",want+" missing in: "+line); }
  { Host h; auto* p=static_cast<juce::RangedAudioParameter*>(h.plug->getParameters()[283]); set(h,283,70); auto typed=[&](const char* t){ return p->convertFrom0to1(p->getValueForText(t)); };
    for(auto [t,v]:std::vector<std::pair<const char*,float>>{{"35",35},{"35 %",35},{"off",0},{"0",0},{"120",100},{"abc",70},{"",70}}) check(std::abs(typed(t)-v)<.01f,(std::string("typed Edge \"")+t+"\"").c_str(),juce::String(typed(t))); }
  // A new copy starts with the script's values. A project from before 1.6.3 has Max cut at 3 dB when nobody touched it.
  { Host h; auto* cfg=ysfx_config_new(); auto* fx=ysfx_new(cfg); ysfx_config_free(cfg); ysfx_load_file(fx,"names.jsfx",ysfx_load_ignoring_imports);
    juce::String wrong_at; for(int i=0;i<347;i++){ ysfx_slider_range_t r; if(!ysfx_slider_get_range(fx,(uint32_t)i,&r) || std::abs(value(h,i)-(float)r.def)>1e-3f) wrong_at<<" "<<(i+1); } ysfx_free(fx);
    check(wrong_at.isEmpty(),"a new copy has the start values of the script","parameters"+wrong_at);
    check(std::abs(value(h,13)-24.0f)<1e-4f,"a new copy starts at Max cut 24 dB",juce::String(value(h,13))); }
  for(int oldN:{283,347}){ Host h; juce::MemoryBlock b; { juce::MemoryOutputStream out(b,false); out.writeInt(1); for(int i=0;i<oldN;i++) out.writeFloat(i==13?3.0f:value(h,i));
      out.write("SFSC",4); out.writeInt(3); out.writeInt(3); out.write("SFSD",4); out.writeInt(3); out.writeInt(0); }
    h.plug->setStateInformation(b.getData(),(int)b.getSize()); h.open(); h.run(.3);
    check(std::abs(value(h,13)-3.0f)<1e-4f,("a project with "+std::to_string(oldN)+" values keeps Max cut 3 dB").c_str(),juce::String(value(h,13))); }
  // Older projects: 1.5.0 has 283 values, an early 1.6.0 has 315, and the 1.6.0 test versions with Lift have 385.
  // Their 38 Lift values are skipped, everything before and after them is read.
  for (int oldN : {283, 315, 385}) {
    for (bool tagged : {false, true}) {
      Host h;
      juce::MemoryBlock blob;
      { juce::MemoryOutputStream out(blob, false);
        out.writeInt(1);
        for (int i = 0; i < oldN; ++i) {
          float v = i < 347 ? value(h, i) : 7.5f;   // Lift was on
          if (i == 0) v = 67.0f;
          if (i == 283 && oldN >= 315) v = 75.0f;
          if (i == 315 && oldN == 385) v = 12.0f;
          if (i == 346 && oldN == 385) v = 3.0f;
          out.writeFloat(v);
        }
        if (tagged) { out.write("SFSW", 4); out.writeInt(900); out.writeInt(600); out.write("SFSC", 4); out.writeInt(3); out.writeInt(3); out.write("SFSD", 4); out.writeInt(2); out.writeInt(0); } }
      h.plug->setStateInformation(blob.getData(), (int)blob.getSize());
      const std::string tag = "old " + std::to_string(oldN) + (tagged ? " tagged" : "");
      check(std::abs(value(h, 0) - 67.0f) < 1e-4f, (tag + " keeps Depth").c_str(), juce::String(value(h, 0)));
      if (oldN == 283) check(std::abs(value(h, 283)) < 1e-4f, (tag + " opens Edge at 0").c_str(), juce::String(value(h, 283)));
      if (oldN >= 315) check(std::abs(value(h, 283) - 75.0f) < 1e-4f, (tag + " keeps Edge").c_str(), juce::String(value(h, 283)));
      const float first = oldN == 385 ? 12.0f : 0.0f, last = oldN == 385 ? 3.0f : 0.0f;
      check(std::abs(value(h, 315) - first) < 1e-4f && std::abs(value(h, 346) - last) < 1e-4f, (tag + (oldN == 385 ? " keeps the lower thresholds" : " no extra threshold")).c_str(), juce::String(value(h, 315)));
      if (tagged) { juce::MemoryBlock again; h.plug->getStateInformation(again);
        juce::MemoryInputStream in(again, false); in.setPosition(4 + 4 * 347); char m[4] = {}; in.read(m, 4); const int w = in.readInt(), t = in.readInt();
        check(again.getSize() == 4 + 4 * 347 + 36 && std::memcmp(m, "SFSW", 4) == 0 && w == 900 && t == 600, (tag + " keeps the window size and saves 347 values").c_str(), juce::String((int)again.getSize())); }
    }
  }
  // A new copy opens in Carved spectrum and the project keeps the view. Older projects open in Cut curtain. Undo never switches it.
  { const auto saved = [](Host& h) { juce::MemoryBlock b; h.plug->getStateInformation(b); return b; };
    const auto carved = [](const juce::MemoryBlock& b) { return juce::String::fromUTF8((const char*)b.getData() + b.getSize() - 12, 4) == "SFSV"; };
    Host fresh, again, old, wide; const auto fresh_state = saved(fresh); check(carved(fresh_state), "a new copy opens in Carved spectrum", "");
    again.plug->setStateInformation(fresh_state.getData(), (int)fresh_state.getSize()); check(carved(saved(again)), "a project keeps Carved spectrum", "");
    juce::MemoryBlock before = fresh_state; before.setSize(fresh_state.getSize() - 12);
    old.plug->setStateInformation(before.getData(), (int)before.getSize()); check(!carved(saved(old)), "a project from before opens in Cut curtain", "");
    old.plug->setStateInformation(fresh_state.getData(), (int)fresh_state.getSize()); check(!carved(saved(old)), "undo does not switch the view", "");
    juce::MemoryBlock sized(fresh_state.getData(), 4 + 4 * 347); { juce::MemoryOutputStream o(sized, true); float depth = 33; std::memcpy((char*)sized.getData() + 4, &depth, 4);
      o.write("SFSW", 4); o.writeInt(900); o.writeInt(600); o.write((const char*)fresh_state.getData() + 4 + 4 * 347, fresh_state.getSize() - 4 - 4 * 347); }
    wide.plug->setStateInformation(sized.getData(), (int)sized.getSize());
    check(std::abs(value(wide, 0) - 33.0f) < 1e-4f && carved(saved(wide)) && saved(wide).getSize() == sized.getSize(), "all four extra blocks load together", juce::String(value(wide, 0))); }
  // Shape numbers from .463 up are shelves made since 1.6. A 1.5.0 project can hold one too, in the middle of a glide:
  // there 1.47 always meant the plain shelf 1.269. It must stay that after saving here, and a newer project keeps its shelf.
  { auto blob=[&](int n,float shape){ Host h; juce::MemoryBlock b; juce::MemoryOutputStream out(b,false); out.writeInt(1);
      for(int i=0;i<n;i++) out.writeFloat(i==1?0.f:i==23?1.f:i==25?-20.f:i==186?shape:value(h,i));
      out.write("SFSC",4); out.writeInt(3); out.writeInt(3); out.write("SFSD",4); out.writeInt(2); out.writeInt(0); out.flush(); return b; };
    auto sound=[&](const juce::MemoryBlock& b){ Host h; h.plug->setStateInformation(b.getData(),(int)b.getSize()); h.transport.playing=true; h.listen=true; h.run(1); return h.heard; };
    auto again=[&](const juce::MemoryBlock& b){ Host h; h.plug->setStateInformation(b.getData(),(int)b.getSize()); h.open(); h.run(.2); return h.save(); };
    const auto plain=sound(blob(283,1.269f)),glide=sound(blob(283,1.47f)),shelf=sound(blob(347,1.47f));
    check(glide==plain,"a 1.5.0 project keeps its shape during a glide","");
    check(sound(again(blob(283,1.47f)))==plain,"and after it was saved here","");
    check(shelf!=plain && sound(again(blob(347,1.47f)))==shelf,"a shelf made since 1.6 keeps its sound after saving",""); }
  return wrong?1:0; }
}

int main(int argc,char** argv){
  juce::ScopedJuceInitialiser_GUI gui; const juce::String mode(argc>1?argv[1]:""); setvbuf(stdout,nullptr,_IOLBF,0);
  if(mode=="names") return names();
  if(mode=="edits") return edits();
  if(mode!="lives" || argc<4){ std::puts("FAIL usage: see the top of shell.cpp"); return 2; }
  const uint32_t first=(uint32_t)std::stoul(argv[2]); const int count=std::stoi(argv[3]); int failures=0;
  for(int i=0;i<count && failures<3;i++){ std::string steps; const auto what=life(first+(uint32_t)i,steps); if(!what.empty()){ std::printf("FAIL shell life %u | %s |%s\n",first+(uint32_t)i,what.c_str(),steps.c_str()); failures++; } }
  if(!failures) std::printf("PASS shell lives %u to %u | %d random lives end like a new instance\n",first,first+(uint32_t)count-1,count);
  return failures?1:0; }
