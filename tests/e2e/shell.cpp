// SPDX-License-Identifier: GPL-3.0-or-later
// The twin test for the VST3/CLAP shell (src/Plugin.cpp): the real processor and the real editor component,
// driven by a small host without a display. twin.cpp covers the script; this covers what wraps it:
// prepareToPlay, play head, float and double blocks, parameters, state, the editor's image and mouse.
//   sfs_shell lives <first seed> <count>
//   sfs_shell names                        lane texts, parameter count, layouts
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
      case 7: { const int id=std::array<int,10>{0,1,2,6,7,13,14,17,151,185}[(size_t)whole(0,9)]; const float x=(float)whole(0,100)/100; all[id]->setValueNotifyingHost(x); p+=" set:"+std::to_string(id+1)+","+std::to_string(x); break; }
      case 8: { const int j=whole(0,31); all[23+4*j]->setValueNotifyingHost(.5f); all[24+4*j]->setValueNotifyingHost((float)whole(0,100)/100); all[25+4*j]->setValueNotifyingHost((float)whole(0,60)/100); all[186+j]->setValueNotifyingHost((float)whole(0,8)/8); p+=" point:"+std::to_string(j+1); break; }
      case 9: v.dbl=!v.dbl; p+=v.dbl?" double":" float"; v.prepare(); break;
      default: { const int x=whole(47,1050),y=whole(80,560); v.click((float)x,(float)y); p+=" click:"+std::to_string(x)+","+std::to_string(y); } }
    const int ms=whole(20,600); v.run(ms/1000.); p+=" run:"+std::to_string(ms); }
  v.open(); v.transport.playing=false; v.dbl=false; v.rate=48000; v.block=512; v.run(.3); v.prepare(); v.run(.3);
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
  ysfx_free(fx); if(!wrong && seen==283) std::printf("PASS names | %d parameters and %d choice names equal the JSFX\n",seen,choices);
  return wrong || seen!=283; }
}

int main(int argc,char** argv){
  juce::ScopedJuceInitialiser_GUI gui; const juce::String mode(argc>1?argv[1]:""); setvbuf(stdout,nullptr,_IOLBF,0);
  if(mode=="names") return names();
  if(mode!="lives" || argc<4){ std::puts("FAIL usage: see the top of shell.cpp"); return 2; }
  const uint32_t first=(uint32_t)std::stoul(argv[2]); const int count=std::stoi(argv[3]); int failures=0;
  for(int i=0;i<count && failures<3;i++){ std::string steps; const auto what=life(first+(uint32_t)i,steps); if(!what.empty()){ std::printf("FAIL shell life %u | %s |%s\n",first+(uint32_t)i,what.c_str(),steps.c_str()); failures++; } }
  if(!failures) std::printf("PASS shell lives %u to %u | %d random lives end like a new instance\n",first,first+(uint32_t)count-1,count);
  return failures?1:0; }
