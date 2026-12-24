// SPDX-License-Identifier: GPL-3.0-or-later
// Linux offline test. Fork at each edit for a sample-exact "held control"
// reference including the noise, tracker history and current detector state.
// sfs_drag SCRIPT [test|check|still|bench|switch|matrix] [optional raw output] [filter index]
// check and switch are the gate's: check is Swallow only, one PASS or FAIL line for each control, signal and timing.
// Columns: filter, timing, signal, control, hits above -60 dBFS, largest
// onset dBFS, max step, RMS change, delay samples, process CPU ms.
// Control order: frequency, global Depth, Q, point threshold, point Depth.
// In bench mode the two cases are moving frequency and a stationary point.
#include "cases.h"
#include <sys/wait.h>
#include <unistd.h>
#include <cstdio>
#include <ctime>
using namespace std;
constexpr int N=3072, rate=48000;
struct Block { double l[N],r[N]; };
void process(Fx& f,Block& b){
    for(int j=0;j<N;j+=256){
        double* p[]={b.l+j,b.r+j};
        f.run(p,2,256);
    }
}
void held(Fx& f,Block& b){
    int fd[2]; require(pipe(fd)==0,"pipe");
    int pid=fork(); require(pid>=0,"fork");
    if(!pid){
        close(fd[0]); process(f,b);
        _exit(write(fd[1],&b,sizeof b)==sizeof b?0:1);
    }
    close(fd[1]);
    size_t off=0;
    while(off<sizeof b){
        auto n=read(fd[0],(char*)&b+off,sizeof b-off);
        require(n>0,"held read"); off+=n;
    }
    int status; close(fd[0]);
    require(waitpid(pid,&status,0)==pid && status==0,"held process");
}
// Compare each edit with the exact same history held for another block.
// The second difference also catches a step hidden behind a quiet first sample.
int switches(const char* script, bool full, FILE* dump, int filter) {
    int failures=0;
    for(int count:{1,8,32}) for(int timing=0;timing<=(full?1:0);++timing) {
        if(!full && count!=8) continue;
        Fx f(script); f.start(rate,256);
        for(int i=0;i<32;++i){
            f.set(24+i*4,i<count);
            f.set(25+i*4,i?620+135*i:417);
            f.set(26+i*4,i?-18:-36);
            f.set(27+i*4,4);
        }
        for(auto [id,val]:Params{{1,100},{2,20},{12,0},{152,double(timing)},
            {ysfx_slider_exists(f.p,282)?283:251,double(filter)}}) f.set(id,val);
        int sample=0;
        auto input=[&](){
            Block b;
            for(int j=0;j<N;++j){
                double t=2*M_PI*sample++/rate;
                b.l[j]=.4*sin(417*t)+.06*sin(231*t)+.04*sin(755*t);
                b.r[j]=.31*cos(417*t)-.07*sin(231*t)+.03*cos(890*t);
            }
            return b;
        };
        for(int k=0;k<8;++k){auto b=input();process(f,b);}
        for(int rep=0;rep<(full?4:1);++rep){
            auto edit=[&](const char* name,int id,double value){
                Block b=input(),ref=b;
                held(f,ref);
                f.set(id,value);
                process(f,b);
                if(dump)require(fwrite(&b,sizeof b,1,dump)==1,"write");
                double onset=0,bend=0,peak=0;
                for(int c=0;c<2;++c){
                    double last=0,prev=0; bool seen=false;
                    for(int j=0;j<N;++j){
                        double d=c?b.r[j]-ref.r[j]:b.l[j]-ref.l[j];
                        require(isfinite(d),"nonfinite difference");
                        if(abs(d)>1e-10 && !seen) { onset=max(onset,abs(d)); seen=true; }
                        bend=max(bend,abs(d-2*last+prev));
                        peak=max(peak,abs(d));
                        prev=last;last=d;
                    }
                }
                printf("%d %d %s %.4f %.4f %.4f %d\n",count,timing,name,
                    20*log10(onset+1e-15),20*log10(bend+1e-15),20*log10(peak+1e-15),f.delay());
                if(filter==2 && (onset>.001 || bend>.01 || peak<1e-6 || f.delay())) ++failures;
                for(int k=0;k<2;++k){auto next=input();process(f,next);}
            };
            edit("off",24,2); edit("on",24,1);
            edit("delete",24,0); edit("add",24,1);
            for(int ch:{3,6,0,6,3,0}) edit("channel",187,ch);
            // Current shelf tag, 12 dB/oct.
            for(double shape:{1.463012,2.463012,0.}) edit("shape",187,shape);
        }
    }
    printf("%s Swallow point edits %s | %d failures\n",failures?"FAIL":"PASS",script,failures);
    return failures?1:0;
}
int main(int argc,char** argv){
    require(argc>=2,"drag script [bench|still]");
    string mode=argc>2?argv[2]:"test";
    bool bench=mode=="bench",still=mode=="still",check=mode=="check";
    FILE* dump=argc>3 && *argv[3]?fopen(argv[3],"wb"):nullptr;
    if(argc>3 && *argv[3])require(dump,"open dump");
    if(mode=="switch" || mode=="matrix"){
        int result=switches(argv[1],mode=="matrix",dump,argc>4?atoi(argv[4]):2);
        if(dump)require(fclose(dump)==0,"close");
        return result;
    }
    int failures=0;
    for(int sig=bench?2:0;sig<3;sig++){
        vector<Block> input(80);
        mt19937 gen(1224);
        double p[7]={};
        for(int i=0;i<80*N;i++){
            double t=2*M_PI*i/rate, w=gen()/2147483648.-1;
            p[0]=.99886*p[0]+w*.0555179; p[1]=.99332*p[1]+w*.0750759;
            p[2]=.969*p[2]+w*.153852; p[3]=.8665*p[3]+w*.3104856;
            p[4]=.55*p[4]+w*.5329522; p[5]=-.7616*p[5]-w*.016898;
            double pink=.055*(p[0]+p[1]+p[2]+p[3]+p[4]+p[5]+p[6]+w*.5362);
            p[6]=w*.115926;
            double v=139*t+.45*sin(5*t);
            double voice=.15*sin(v)+.08*sin(2*v)+.19*sin(3*v)+.05*sin(6*v)+.03*sin(11*v);
            input[i/N].l[i%N]=input[i/N].r[i%N]=sig==0?.4*sin(417*t):sig==1?voice:pink;
        }
        for(int ft=bench||check?2:0;ft<3;ft++)for(int md=0;md<2;md++)for(int a=0;a<(bench?2:still?1:5);a++){
            if(argc>4 && ft!=atoi(argv[4]))continue;
            Fx f(argv[1]); f.start(rate,256);
            for(int i=0;i<32;i++)f.set(24+i*4,i==0);
            for(auto [id,val]:Params{{1,100},{2,20},{12,0},{25,417},{26,-36},{27,4},{152,double(md)},{ysfx_slider_exists(f.p,282)?283:251,double(ft)}})f.set(id,val);
            double peak=0,step=0,energy=0;int hits=0;
            clock_t cpu=0;
            for(int i=0;i<(bench?200:56);i++){
                Block b=input[i%80],ref=b;
                bool edit=i>=32 && !still && !(bench && a==1);
                if(edit){
                    if(!bench)held(f,ref);
                    double x=abs((i-32)%8-4)/4.;
                    if(a==0)f.set(25,210*pow(4.,x));
                    if(a==1)f.set(1,100*x);
                    if(a==2)f.set(27,.4*pow(80.,x));
                    if(a==3)f.set(26,-36+60*x);
                    if(a==4)f.set(154,200*x);
                }
                auto start=clock(); process(f,b);cpu+=clock()-start;
                if(dump)require(fwrite(&b,sizeof b,1,dump)==1,"write");
                if(still)fwrite(&b,sizeof b,1,stdout);
                if(!edit || bench)continue;
                double onset=0;
                for(int j=0;j<N;j++){
                    require(isfinite(b.l[j])&&isfinite(b.r[j]),"finite");
                    double d=max(abs(b.l[j]-ref.l[j]),abs(b.r[j]-ref.r[j]));
                    if(!onset && d>1e-10)onset=d;
                    energy+=d*d;
                    if(j)step=max(step,abs(b.l[j]-b.l[j-1]));
                }
                peak=max(peak,onset);hits+=onset>.001;
            }
            if(still){fwrite(&ft,sizeof ft,1,stdout);int delay=f.delay();fwrite(&delay,sizeof delay,1,stdout);continue;}
            if(check){
                const char* control[]={"Freq","Depth","Q","Threshold","point Depth"};
                const char* signal[]={"tone","voice","pink noise"};
                bool ok=!hits && energy>1e-10 && f.delay()==0;
                printf("%s drag Swallow %s, %s, %s | %d of 24 moves jump by more than -60 dBFS, the largest by %.1f dBFS, delay %d\n",
                    ok?"PASS":"FAIL",md?"Efficient":"Live",control[a],signal[sig],hits,20*log10(peak+1e-15),f.delay());
                fflush(stdout); failures+=!ok; continue;
            }
            printf("%d %d %d %d %d %.2f %.6f %.6f %d %.3f\n",ft,md,sig,a,hits,20*log10(peak+1e-15),step,sqrt(energy/(24*N)),f.delay(),1000.*cpu/CLOCKS_PER_SEC);
            fflush(stdout);
            if(!bench && ft==2){
                require(energy>1e-10,"Swallow edit did not affect the sound");
                require(f.delay()==0,"unexpected Swallow latency");
                failures+=hits;
            }
        }
    }
    if(dump)require(fclose(dump)==0,"close");
    return failures?1:0;
}
