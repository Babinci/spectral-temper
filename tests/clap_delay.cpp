// SPDX-License-Identifier: GPL-3.0-or-later
// The built CLAP in a small host that follows request_restart() and latency.changed(). In Efficient the plug-in asks
// for a restart when a control changes the delay, and takes the new filter only then. src/Plugin.cpp works that delay
// out a second time. When its answer differs from the engine's, a filter change is silently left out.
//   sfs_clap_delay <Spectral Temper.clap>     Linux only, no window, no REAPER. The right delay comes from the plug-in
//   itself, activated with the same settings, so this file holds no delay rule of its own.
#include <clap/clap.h>
#include <dlfcn.h>
#include <poll.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace {
constexpr int kBlock=512;
constexpr int kDepth=0,kThreshold=1,kEngine=151,kLookahead=185,kFilter=282;   // places in the parameter list
const clap_plugin_factory_t* factory=nullptr;
bool in_audio=false;
int failed=0;

double now(){ timespec t; clock_gettime(CLOCK_MONOTONIC,&t); return t.tv_sec*1e3+t.tv_nsec*1e-6; }
void report(bool ok,const std::string& name,const std::string& detail){ if(!ok) failed=1; std::printf("%s %s | %s\n",ok?"PASS":"FAIL",name.c_str(),detail.c_str()); std::fflush(stdout); }

struct State { int filter,look; };   // always Efficient
std::string name(State s){ static const char* f[]={"Heron","Canopy","Swallow"}; return std::string(f[s.filter])+(s.look?" with 3 ms":" without")+" Lookahead"; }

struct Host {
  clap_host_t h{}; const clap_plugin_t* p=nullptr;
  const clap_plugin_latency_t* latency=nullptr; const clap_plugin_params_t* params=nullptr;
  const clap_plugin_posix_fd_support_t* fd=nullptr; const clap_plugin_timer_support_t* timer=nullptr;
  std::map<int,int> fds; std::map<clap_id,std::pair<double,double>> timers; clap_id next=1;
  std::vector<clap_param_info_t> info; std::vector<std::pair<int,double>> queue;
  bool callback=false,restart=false,active=false,playing=false; int restarts=0,told=0; double rate; long pos=0;
  static Host& of(const clap_host_t* h){ return *(Host*)h->host_data; }

  static const void* extension(const clap_host_t*,const char* id){
    static const clap_host_latency_t lat{[](const clap_host_t* h){ of(h).told=(int)of(h).latency->get(of(h).p); }};
    static const clap_host_thread_check_t thread{[](const clap_host_t*){ return !in_audio; },[](const clap_host_t*){ return in_audio; }};
    static const clap_host_posix_fd_support_t files{[](const clap_host_t* h,int f,clap_posix_fd_flags_t g){ of(h).fds[f]=(int)g; return true; },
      [](const clap_host_t* h,int f,clap_posix_fd_flags_t g){ of(h).fds[f]=(int)g; return true; },[](const clap_host_t* h,int f){ of(h).fds.erase(f); return true; }};
    static const clap_host_timer_support_t time{[](const clap_host_t* h,uint32_t ms,clap_id* id){ *id=of(h).next++; of(h).timers[*id]={double(ms),now()}; return true; },
      [](const clap_host_t* h,clap_id id){ of(h).timers.erase(id); return true; }};
    static const clap_host_params_t par{[](const clap_host_t*,clap_param_rescan_flags){},[](const clap_host_t*,clap_id,clap_param_clear_flags){},[](const clap_host_t*){}};
    static const clap_host_state_t state{[](const clap_host_t*){}};
    const std::pair<const char*,const void*> all[]={{CLAP_EXT_LATENCY,&lat},{CLAP_EXT_THREAD_CHECK,&thread},{CLAP_EXT_POSIX_FD_SUPPORT,&files},{CLAP_EXT_TIMER_SUPPORT,&time},{CLAP_EXT_PARAMS,&par},{CLAP_EXT_STATE,&state}};
    for(auto& [k,v]:all) if(!std::strcmp(id,k)) return v;
    return nullptr; }

  explicit Host(double r):rate(r){
    h={CLAP_VERSION,this,"sfs_clap_delay","none","","1",extension,[](const clap_host_t* x){ of(x).restart=true; },[](const clap_host_t*){},[](const clap_host_t* x){ of(x).callback=true; }};
    p=factory->create_plugin(factory,&h,factory->get_plugin_descriptor(factory,0)->id);
    if(!p || !p->init(p)){ std::puts("FAIL the CLAP starts | init"); std::exit(1); }
    const auto get=[&](const char* id){ return p->get_extension(p,id); };
    latency=(const clap_plugin_latency_t*)get(CLAP_EXT_LATENCY); params=(const clap_plugin_params_t*)get(CLAP_EXT_PARAMS);
    fd=(const clap_plugin_posix_fd_support_t*)get(CLAP_EXT_POSIX_FD_SUPPORT); timer=(const clap_plugin_timer_support_t*)get(CLAP_EXT_TIMER_SUPPORT);
    if(!latency || !params || !fd || !timer){ std::puts("FAIL the CLAP starts | an extension is missing"); std::exit(1); }
    for(uint32_t i=0;i<params->count(p);i++){ clap_param_info_t one{}; params->get_info(p,i,&one); info.push_back(one); }
    const std::pair<int,const char*> want[]={{kEngine,"Engine"},{kLookahead,"Lookahead ms"},{kFilter,"Filter type"}};
    for(auto [i,n]:want) if(i>=(int)info.size() || std::strcmp(info[i].name,n)){ std::printf("FAIL the parameter list | %s is not at place %d\n",n,i); std::exit(1); } }

  void activate(){
    if(active){ in_audio=true; p->stop_processing(p); in_audio=false; p->deactivate(p); }
    if(!p->activate(p,rate,1,kBlock)){ std::puts("FAIL the CLAP starts | activate"); std::exit(1); }
    active=true; told=(int)latency->get(p); in_audio=true; p->start_processing(p); in_audio=false; }

  void block(float first,float* left){
    using List=std::vector<clap_event_param_value_t>; List list;
    for(auto [i,v]:queue){ clap_event_param_value_t e{}; e.header={sizeof e,0,CLAP_CORE_EVENT_SPACE_ID,CLAP_EVENT_PARAM_VALUE,0};
      e.param_id=info[i].id; e.cookie=info[i].cookie; e.note_id=e.port_index=e.channel=e.key=-1; e.value=info[i].min_value+(info[i].max_value-info[i].min_value)*v; list.push_back(e); }
    queue.clear();
    const clap_input_events_t in{&list,[](const clap_input_events_t* q){ return (uint32_t)((List*)q->ctx)->size(); },[](const clap_input_events_t* q,uint32_t i){ return (const clap_event_header_t*)&(*(List*)q->ctx)[i]; }};
    const clap_output_events_t out{nullptr,[](const clap_output_events_t*,const clap_event_header_t*){ return true; }};
    clap_event_transport_t t{}; t.header={sizeof t,0,CLAP_CORE_EVENT_SPACE_ID,CLAP_EVENT_TRANSPORT,0}; t.tempo=120;
    t.flags=CLAP_TRANSPORT_HAS_TEMPO|CLAP_TRANSPORT_HAS_SECONDS_TIMELINE|(playing?CLAP_TRANSPORT_IS_PLAYING:0); t.song_pos_seconds=(clap_sectime)(pos/rate*CLAP_SECTIME_FACTOR);
    float x[kBlock]={},key[kBlock]={},right[kBlock]; x[0]=first; float *a[]={x,x},*k[]={key,key},*o[]={left,right};
    const clap_audio_buffer_t ins[]={{a,nullptr,2,0,0},{k,nullptr,2,0,0}}; clap_audio_buffer_t outs{o,nullptr,2,0,0};
    const clap_process_t job{pos,kBlock,&t,ins,&outs,2,1,&in,&out};
    in_audio=true; p->process(p,&job); in_audio=false; if(playing) pos+=kBlock; }

  // The main thread and the audio in turns, close to real time. Stops early once the host knows the wanted delay.
  void run(double ms,int until=-1){
    const double end=now()+ms; float left[kBlock];
    while(now()<end && told!=until){
      std::vector<pollfd> q; for(auto [f,g]:fds) q.push_back({f,POLLIN,0});
      poll(q.data(),q.size(),5); for(auto& e:q) if(e.revents&POLLIN) fd->on_fd(p,e.fd,CLAP_POSIX_FD_READ);
      const auto due=timers; for(auto& [id,t]:due) if(now()-t.second>=t.first){ timers[id].second=now(); timer->on_timer(p,id); }
      if(callback){ callback=false; p->on_main_thread(p); }
      if(restart){ restart=false; restarts++; activate(); }
      block(0,left); } }

  // The delay of one click. Threshold is at its top, so nothing is cut.
  int click(){ float left[kBlock]; for(int i=0;i<20;i++) block(0,left); int at=-1; float best=.01f;
    for(int k=0;k<20;k++){ block(k?0:.5f,left); for(int i=0;i<kBlock;i++) if(std::fabs(left[i])>best){ best=std::fabs(left[i]); at=k*kBlock+i; } } return at; }

  void set(State s){ queue.insert(queue.end(),{{kDepth,1},{kThreshold,1},{kEngine,1},{kLookahead,s.look*3/40.},{kFilter,s.filter/2.}}); }
  void open(State s){ playing=false; set(s); run(20); restart=false; activate(); }
};

void at(double rate){
  Host h(rate); const State all[]={{0,0},{0,1},{1,0},{1,1},{2,0},{2,1}}; int delay[6]; const std::string hz=" at "+std::to_string((int)rate)+" Hz";
  for(int i=0;i<6;i++){ h.open(all[i]); h.restarts=0; h.run(400); const int heard=h.click(); delay[i]=h.told;
    report(h.told==heard && h.restarts==0,name(all[i])+hz,"reports "+std::to_string(h.told)+" samples, a click takes "+std::to_string(heard)+", "+std::to_string(h.restarts)+" restarts asked for nothing"); }
  for(int a=0;a<6;a++) for(int b=0;b<6;b++) if((all[a].filter==0)!=(all[b].filter==0)) for(bool play:{false,true}){   // to Heron and away from it
    h.open(all[a]); h.run(400);
    if(play){ h.playing=true; h.run(60); h.set(all[b]); h.run(300); h.playing=false; } else h.set(all[b]);
    h.run(3000,delay[b]); h.run(30); const int heard=h.click();
    report(h.told==delay[b] && heard==delay[b],name(all[a])+" to "+name(all[b])+(play?", changed while playing, then stopped":", stopped")+hz,
           "reports "+std::to_string(h.told)+" samples, a click takes "+std::to_string(heard)+", "+std::to_string(delay[b])+" expected"); } }
}

int main(int argc,char** argv){
  if(argc!=2){ std::puts("usage: sfs_clap_delay <Spectral Temper.clap>"); return 2; }
  std::vector<pid_t> children;
  for(double rate:{44100.,48000.,96000.}){ const pid_t child=fork(); if(child<0){ std::perror("fork"); return 1; } if(child){ children.push_back(child); continue; }
    void* lib=dlopen(argv[1],RTLD_NOW|RTLD_LOCAL); if(!lib){ std::printf("FAIL the CLAP loads | %s\n",dlerror()); std::fflush(stdout); _exit(1); }
    const auto* entry=(const clap_plugin_entry_t*)dlsym(lib,"clap_entry"); if(!entry || !entry->init(argv[1])){ std::puts("FAIL the CLAP loads | clap_entry"); std::fflush(stdout); _exit(1); }
    factory=(const clap_plugin_factory_t*)entry->get_factory(CLAP_PLUGIN_FACTORY_ID); at(rate); std::fflush(stdout); _exit(failed); }
  int bad=0; for(pid_t c:children){ int s=0; waitpid(c,&s,0); bad|=s!=0; } return bad; }
