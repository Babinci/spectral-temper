// SPDX-License-Identifier: GPL-3.0-or-later
#include <ysfx.h>
#include <algorithm>
#include <cmath>
#include <iostream>
#include <set>
#include <string>
#include <sys/time.h>
#include <vector>

static double now_s=1.7e9;
extern "C" int gettimeofday(struct timeval* __restrict tv,void* __restrict) noexcept {
    tv->tv_sec=(time_t)now_s; tv->tv_usec=(suseconds_t)((now_s-(double)tv->tv_sec)*1e6); return 0;
}

int main() {
    auto* cfg=ysfx_config_new();
    auto* p=ysfx_new(cfg);
    ysfx_config_free(cfg);
    if (!ysfx_load_file(p,"ui.jsfx",ysfx_load_ignoring_imports) || !ysfx_compile(p,0)) {std::cerr<<"Failure line "<<__LINE__<<"\n"; return 1;}
    ysfx_set_sample_rate(p,48000);
    ysfx_init(p);
    ysfx_time_info_t stopped{120,0,0,0,{4,4}};
    ysfx_set_time_info(p,&stopped);
    std::vector<uint8_t> pixels(1120*680*4);
    ysfx_gfx_config_t gc{};
    gc.pixels=pixels.data();
    gc.pixel_width=1120; gc.pixel_height=680; gc.scale_factor=1;
    static int menu_item=0; // what the next popup menu answers
    static std::string menu_words; // what it said
    gc.show_menu=[](void*,const char* text,int32_t,int32_t)->int32_t { menu_words=text; return menu_item; };
    ysfx_gfx_setup(p,&gc);
    auto move=[&](int x,int y,int button=0) {
        now_s+=.04;
        ysfx_gfx_update_mouse(p,0,x,y,button,0,0);
        ysfx_gfx_run(p);
    };
    auto click=[&](int x,int y){ now_s+=.55; move(x,y,1); move(x,y); };
    auto var=[&](const char* n){ return double(*ysfx_find_var(p,n)); };
    auto arr=[&](const char* n,int i){ ysfx_real v; ysfx_read_vmem(p,uint32_t(var(n))+i,&v,1); return double(v); };

    move(0,0);
    const int ty=int(var("ty")+var("thh")/2);
    // Fresh load must equal Init: +20 dB threshold, 3 starting points (200 Hz, 3 kHz, 5 kHz), and stepping presets updates curve/points
    {
        if (std::abs(ysfx_slider_get_value(p,1)-20.0)>1e-4 ||
            ysfx_slider_get_value(p,23)!=1 || std::abs(ysfx_slider_get_value(p,24)-200)>1e-3 || std::abs(ysfx_slider_get_value(p,26)-0.8)>1e-3 ||
            ysfx_slider_get_value(p,27)!=1 || std::abs(ysfx_slider_get_value(p,28)-3000)>1e-3 ||
            ysfx_slider_get_value(p,31)!=1 || std::abs(ysfx_slider_get_value(p,32)-5000)>1e-3 ||
            ysfx_slider_get_value(p,35)!=0 ||
            std::abs(ysfx_slider_get_value(p,ysfx_slider_exists(p,282)?282:250)-0.0)>1e-6 ||
            std::abs(ysfx_slider_get_value(p,3)-50.0)>1e-4 ||
            std::abs(ysfx_slider_get_value(p,12)-6.0)>1e-4) {
            std::cerr<<"Failure line "<<__LINE__<<" fresh load defaults mismatch ft="<<ysfx_slider_get_value(p,250)<<" tilt="<<ysfx_slider_get_value(p,3)<<" knee="<<ysfx_slider_get_value(p,12)<<"\n"; return 1;
        }
        // Step right (>) on preset pill -> Vocal resonance (changes Threshold to +16 dB and points to 240/2800/6500 Hz)
        const int pre_x=int(var("pre_x")), pre_w=int(var("pre_w"));
        click(pre_x + pre_w - 12, ty);
        if (std::abs(ysfx_slider_get_value(p,1)-16.0)>1e-4 ||
            std::abs(ysfx_slider_get_value(p,24)-240)>1e-3 || std::abs(ysfx_slider_get_value(p,25)-6.0)>1e-3 ||
            std::abs(ysfx_slider_get_value(p,28)-2800)>1e-3 || std::abs(ysfx_slider_get_value(p,32)-6500)>1e-3) {
            std::cerr<<"Failure line "<<__LINE__<<" preset Vocal resonance did not update points/curve\n"; return 1;
        }
        // Step left (<) back to Init -> restores exact fresh-load state
        click(pre_x + 12, ty);
        if (std::abs(ysfx_slider_get_value(p,1)-20.0)>1e-4 ||
            std::abs(ysfx_slider_get_value(p,24)-200)>1e-3 || std::abs(ysfx_slider_get_value(p,25)+4.0)>1e-3 ||
            std::abs(ysfx_slider_get_value(p,28)-3000)>1e-3 || std::abs(ysfx_slider_get_value(p,32)-5000)>1e-3) {
            std::cerr<<"Failure line "<<__LINE__<<" Init preset did not restore fresh-load curve\n"; return 1;
        }
        if (ysfx_slider_get_value(p,13)!=24) { std::cerr<<"Failure line "<<__LINE__<<" Init sets Max cut to "<<ysfx_slider_get_value(p,13)<<" dB instead of 24\n"; return 1; }
        std::cout<<"Fresh Init defaults (200/3k/5k Hz, +20 dB) and curve-aware preset switching OK\n";
    }
    const int eng_x=int(var("engine_x")), eng_w=int(var("engine_w"));
    auto latency=[&](){return ysfx_slider_get_value(p,151);};
    if (latency()!=1) {std::cerr<<"Failure line "<<__LINE__<<"\n"; return 1;}
    // Switch Efficient -> Live -> Efficient
    click(eng_x + int(eng_w*0.80), ty);
    if (latency()!=0) {std::cerr<<"Failure line "<<__LINE__<<"\n"; return 1;}
    click(eng_x + int(eng_w*0.25), ty);
    if (latency()!=1) {std::cerr<<"Failure line "<<__LINE__<<"\n"; return 1;}
    // Toggle Delta on and off
    const int del_cx=int(var("del_x")+var("del_w")/2);
    click(del_cx, ty);
    if (ysfx_slider_get_value(p,152)!=1) {std::cerr<<"Failure line "<<__LINE__<<"\n"; return 1;}
    click(del_cx, ty);
    if (ysfx_slider_get_value(p,152)!=0) {std::cerr<<"Failure line "<<__LINE__<<"\n"; return 1;}
    // Open Help (?)
    const int q_cx=int(var("q_x")+var("q_w")/2);
    // Before opening ?, verify Efficient | Live hover tooltip shows without latency readout
    {
        auto hover_tip=[&](int hx,int hy){
            move(hx,hy);
            now_s+=0.7; move(hx,hy);
        };
        hover_tip(eng_x+int(eng_w*0.25), ty);
        if (ysfx_find_var(p,"tip_lat_spls")!=nullptr) { std::cerr<<"Failure line "<<__LINE__<<" tooltip must not report latency\n"; return 1; }
        click(eng_x+int(eng_w*0.80), ty); // Live
        hover_tip(eng_x+int(eng_w*0.80), ty);
        if (ysfx_find_var(p,"tip_lat_spls")!=nullptr) { std::cerr<<"Failure line "<<__LINE__<<" tooltip must not report latency\n"; return 1; }
        click(eng_x+int(eng_w*0.25), ty); // back to Efficient
        move(5,5);
        std::cout<<"Efficient/Live tooltip (no latency readout) OK\n";
    }
    click(q_cx, ty);

    bool ok=true;
    std::set<int> seen;
    auto expect=[&](int x,int y,int id) {
        move(x,y);
        const auto* v=ysfx_find_var(p,"help_id");
        if (!v || int(*v)!=id) {
            std::cerr<<"Hover "<<x<<","<<y<<" expected "<<id<<" got "<<(v?*v:-1)<<"\n";
            ok=false;
        } else seen.insert(id);
    };
    // Header controls: View, Freeze, Efficient|Live, Filter, preset
    expect(eng_x+int(eng_w*0.25), ty, 34);
    expect(eng_x+int(eng_w*0.80), ty, 34);
    expect(int(var("vt_x0")+var("vt_w0")/2), ty, 50);
    expect(int(var("vt_x2")+var("vt_w2")/2), ty, 42);
    expect(int(var("ft_x")+var("ft_w")/2), ty, 57);
    if (var("vt_x0")+var("vt_w0")>var("vt_x2") || var("vt_x2")+var("vt_w2")>eng_x || eng_x+eng_w>var("ft_x") || var("ft_x")+var("ft_w")>=var("pre_x")) {
        std::cerr<<"Failure line "<<__LINE__<<" header order or overlap\n"; return 1;
    }
    expect(int(var("pre_x")+var("pre_w")/2), ty, 45);
    expect(int(var("ab_x")+var("ab_w")/2), ty, 44);
    expect(int(var("copy_x")+var("copy_w")/2), ty, 44);
    expect(int(var("undo_x")+var("undo_w")/2), ty, 46);
    expect(int(var("redo_x")+var("undo_w")/2), ty, 46);
    expect(del_cx, ty, 36);
    expect(int(var("byp_x")+var("byp_w")/2), ty, 43);
    expect(int(var("more_x_btn")+var("more_w_btn")/2), ty, 35);
    expect(q_cx, ty, 37);

    // Top strip: Points stays on left, MAX CUT readout on right
    const int sty=int(var("tools_y")+var("tool_h")/2);
    expect(int(var("vt_x1")+var("vt_w1")/2), sty, 47);
    expect(int(var("badge_x")+var("badge_w")/2), sty, 31);

    // Graph and Low/High edge handles
    expect(720, 150, 28);
    expect(int(var("left"))+2, int(var("bottom"))-8, 21);
    expect(int(var("right"))-2, int(var("bottom"))-8, 22);

    // Main bar (8 cards): Depth, Threshold, Speed, Max cut, Sharpness (wide), Tilt, Mix, Output
    int primary[]={1,2,3,14,8,13,5,6};
    const int bcy=int(var("bar_y_top")+var("bar_h")/2);
    for (int j=0;j<8;++j) {
        int cx=int(arr("card_x",j)+arr("card_w",j)/2);
        expect(cx, bcy, primary[j]);
    }
    // Verify Sharpness card is wide (>= 200 px at 1120 width) and covers x=600
    if (arr("card_w",4)<200 || arr("card_x",4)>600 || arr("card_x",4)+arr("card_w",4)<600) {
        std::cerr<<"Failure line "<<__LINE__<<" sharp card "<<arr("card_x",4)<<"+"<<arr("card_w",4)<<"\n"; return 1;
    }

    // Select point P01 on the graph and inspect all 13 cells in the fixed TOP STRIP
    const int px0=int(arr("hx",0)), py0=int(arr("hy",0));
    expect(px0, py0, 41);
    click(px0, py0);
    const int slot=int(var("selected"));
    const int tcy=int(var("tray_y")+var("tray_h")/2);
    // Freq, Thresh, Q, Edge, Sharp, Depth, Max cut, Shape, Ch, Listen, Bypass, Del, Steepness (the line under Q)
    int strip_ids[]={25,26,27,58,54,48,56,51,53,32,24,33,59};
    auto cellY=[&](int j){ return j==12 ? int((var("steep_y")+var("tray_y")+var("tray_h"))/2) : tcy; };
    auto inspect=[&](std::set<int> hidden) {
        for (int j=0;j<13;++j) {
            if ((arr("strip_w",j)<=0)!=(hidden.count(j)>0)) {
                std::cerr<<"Strip cell "<<j<<" width "<<arr("strip_w",j)<<"\n"; ok=false;
            } else if (!hidden.count(j)) expect(int(arr("strip_x",j)+arr("strip_w",j)/2), cellY(j), strip_ids[j]);
        }
    };
    inspect({3}); // a bell has no Edge
    // The sliders share the room between Steepness and the shape buttons: equal, side by side, no gap.
    auto sliderLayout=[&](std::vector<int> cells, int least) {
        double x=arr("strip_x",12)+arr("strip_w",12);
        for(int j:cells) {
            if(arr("strip_w",j)<least || std::abs(arr("strip_w",j)-arr("strip_w",cells[0]))>1 || std::abs(arr("strip_x",j)-x)>1) return false;
            x=arr("strip_x",j)+arr("strip_w",j);
        }
        return x<=arr("strip_x",7) && arr("strip_x",7)-x<=8;
    };
    if (!sliderLayout({4,5,6},110) || arr("strip_w",8)>=74) {
        std::cerr<<"Failure line "<<__LINE__<<" strip layout sharp="<<arr("strip_w",4)<<" depth="<<arr("strip_w",5)<<" mc="<<arr("strip_w",6)<<" ch="<<arr("strip_w",8)<<"\n"; return 1;
    }
    {
        const int spx=int(arr("strip_x",4)+arr("strip_w",4)/2);
        move(spx, tcy); move(spx, tcy, 1); move(spx+40, tcy, 1); move(spx+40, tcy, 0);
        const double v=ysfx_slider_get_value(p,186+slot), a=std::abs(v-std::round(v));
        const double ps=a<.01?0.0:double((int(std::lround((a-.02)/.001))%201)-100);
        if (!(ps>30)) { std::cerr<<"Failure line "<<__LINE__<<" strip sharp drag "<<ps<<"\n"; return 1; }
        // Alt-click resets back to neutral (0 raw = 50% display)
        ysfx_gfx_update_mouse(p,ysfx_mod_alt,spx,tcy,1,0,0); ysfx_gfx_run(p);
        ysfx_gfx_update_mouse(p,ysfx_mod_alt,spx,tcy,0,0,0); ysfx_gfx_run(p);
        const double v2=ysfx_slider_get_value(p,186+slot), a2=std::abs(v2-std::round(v2));
        if (a2>=.01) { std::cerr<<"Failure line "<<__LINE__<<" strip sharp reset "<<a2<<"\n"; return 1; }

        // Per-point Depth slider drags smoothly 1:1 and resets back to 100%
        const int dpx=int(arr("strip_x",5)+arr("strip_w",5)/2);
        move(dpx, tcy); move(dpx, tcy, 1); move(dpx+40, tcy, 1); move(dpx+40, tcy, 0);
        const double dv1=ysfx_slider_get_value(p,153+slot);
        if (!(dv1>140.0 && dv1<=200.0)) { std::cerr<<"Failure line "<<__LINE__<<" strip depth drag "<<dv1<<"\n"; return 1; }
        ysfx_gfx_update_mouse(p,ysfx_mod_alt,dpx,tcy,1,0,0); ysfx_gfx_run(p);
        ysfx_gfx_update_mouse(p,ysfx_mod_alt,dpx,tcy,0,0,0); ysfx_gfx_run(p);
        if (std::abs(ysfx_slider_get_value(p,153+slot)-100.0)>1e-4) {
            std::cerr<<"Failure line "<<__LINE__<<" strip depth reset "<<ysfx_slider_get_value(p,153+slot)<<"\n"; return 1;
        }

        // Per-point Max cut slider (cell 6, right next to Depth): far left = Off (25.0), drags RIGHT to 0.5..24.0 dB,
        // drags LEFT back to Off, wheel up/down steps from Off, Undo/Redo restores, and Alt-click resets back to Off (25.0)
        if (arr("pt_max_cut", slot) <= 24.05) {
            std::cerr<<"Failure line "<<__LINE__<<" pt_max_cut default not Off: "<<arr("pt_max_cut", slot)<<"\n"; return 1;
        }
        const int mcx=int(arr("strip_x",6)+arr("strip_w",6)/2);
        const int undo_cx0=int(var("undo_x")+var("undo_w")/2), redo_cx0=int(var("redo_x")+var("undo_w")/2);
        const int rev_mc0=int(var("edit_revision"));
        move(mcx, tcy); move(mcx, tcy, 1); move(mcx+55, tcy, 1); move(mcx+55, tcy, 0);
        const double mc1=arr("pt_max_cut", slot);
        if (!(mc1>=4.0 && mc1<=12.0) || int(var("edit_revision"))!=rev_mc0+1 || int(var("entry"))!=0) {
            std::cerr<<"Failure line "<<__LINE__<<" strip max cut drag right "<<mc1<<" rev="<<var("edit_revision")<<" entry="<<var("entry")<<"\n"; return 1;
        }
        click(undo_cx0, ty);
        if (arr("pt_max_cut", slot)<=24.05) {
            std::cerr<<"Failure line "<<__LINE__<<" strip max cut undo "<<arr("pt_max_cut", slot)<<"\n"; return 1;
        }
        click(redo_cx0, ty);
        if (std::abs(arr("pt_max_cut", slot)-mc1)>1e-3) {
            std::cerr<<"Failure line "<<__LINE__<<" strip max cut redo "<<arr("pt_max_cut", slot)<<"\n"; return 1;
        }
        // Drag far LEFT snaps back to Off (25.0)
        move(mcx, tcy); move(mcx, tcy, 1); move(mcx-90, tcy, 1); move(mcx-90, tcy, 0);
        if (arr("pt_max_cut", slot)<=24.05) {
            std::cerr<<"Failure line "<<__LINE__<<" strip max cut drag left to Off "<<arr("pt_max_cut", slot)<<"\n"; return 1;
        }
        // Wheel up from Off steps to 0.5 dB, wheel down returns to Off
        move(mcx, tcy); now_s+=.5;
        ysfx_gfx_update_mouse(p,0,mcx,tcy,0,1.0,0); ysfx_gfx_run(p);
        if (std::abs(arr("pt_max_cut", slot)-0.5)>1e-3) {
            std::cerr<<"Failure line "<<__LINE__<<" strip max cut wheel up "<<arr("pt_max_cut", slot)<<"\n"; return 1;
        }
        ysfx_gfx_update_mouse(p,0,mcx,tcy,0,-1.0,0); ysfx_gfx_run(p);
        now_s+=.4; move(mcx, tcy);
        if (arr("pt_max_cut", slot)<=24.05) {
            std::cerr<<"Failure line "<<__LINE__<<" strip max cut wheel down to Off "<<arr("pt_max_cut", slot)<<"\n"; return 1;
        }
        // Drag right again, then Alt-click resets back to Off (25.0)
        move(mcx, tcy); move(mcx, tcy, 1); move(mcx+40, tcy, 1); move(mcx+40, tcy, 0);
        ysfx_gfx_update_mouse(p,ysfx_mod_alt,mcx,tcy,1,0,0); ysfx_gfx_run(p);
        ysfx_gfx_update_mouse(p,ysfx_mod_alt,mcx,tcy,0,0,0); ysfx_gfx_run(p);
        if (arr("pt_max_cut", slot)<=24.05) {
            std::cerr<<"Failure line "<<__LINE__<<" strip max cut alt-reset "<<arr("pt_max_cut", slot)<<"\n"; return 1;
        }
    }

    // 3-way Shape switch in top strip sets Bell(0), Low shelf(1), High shelf(2) directly
    auto shapeX=[&](int s){ return int(arr("strip_x",7)+2+var("shape_w")*(s+.5)); };
    for (int s=1; s<=3; ++s) {
        int want=s%3;
        click(shapeX(want), tcy);
        if (int(std::round(ysfx_slider_get_value(p,186+slot)))%3 != want) {
            std::cerr<<"Failure line "<<__LINE__<<" shape "<<ysfx_slider_get_value(p,186+slot)<<"\n"; return 1;
        }
        inspect(want ? std::set<int>{} : std::set<int>{3}); // Edge comes with a shelf
        if (want && !sliderLayout({3,4,5,6},84)) { std::cerr<<"Failure line "<<__LINE__<<" shelf slider layout\n"; return 1; }
    }
    // Every shelf control does something: Edge drags, wheels, resets, undoes, and changes nothing else.
    {
        auto edge=[&](){ return ysfx_slider_exists(p,283+slot) ? ysfx_slider_get_value(p,283+slot)*.01 : arr("pt_edge",slot); };
        auto code=[&](){ return double(ysfx_slider_get_value(p,186+slot)); };
        auto all=[&](){ std::vector<double> v; for(int i=0;i<251;++i) v.push_back(ysfx_slider_get_value(p,i)); return v; };
        const int undo=int(var("undo_x")+var("undo_w")/2), redo=int(var("redo_x")+var("undo_w")/2);
        for (int kind : {1,2}) {
            click(shapeX(0), tcy); click(shapeX(kind), tcy);
            inspect({});
            const auto before=all();
            const int ex=int(arr("strip_x",3)), ew=int(arr("strip_w",3)), mid=ex+ew/2;
            if (kind==2) { now_s+=.55; ysfx_gfx_update_mouse(p,ysfx_mod_alt,mid,tcy,1,0,0); ysfx_gfx_run(p); ysfx_gfx_update_mouse(p,ysfx_mod_alt,mid,tcy,0,0,0); ysfx_gfx_run(p); now_s+=.55; } // the last old shelf left its Edge
            auto want=[&](const char* what,double v){ if (std::abs(edge()-v)<1e-6 && all()==before) return true; std::cerr<<"Edge "<<what<<" gives "<<edge()<<(all()==before?"":" and moves another control")<<"\n"; return false; };
            bool good=want("on a new shelf",.5);
            move(mid,tcy); move(mid,tcy,1); move(mid+ew,tcy,1); move(mid+ew,tcy); good=good&&want("dragged right",1);
            click(undo,ty); good=good&&want("undo",.5);
            click(redo,ty); good=good&&want("redo",1);
            now_s+=.55; move(mid,tcy); move(mid,tcy,1); move(mid-2*ew,tcy,1); move(mid-2*ew,tcy); good=good&&want("dragged left",0);
            now_s+=.55; ysfx_gfx_update_mouse(p,0,mid,tcy,0,1.0,0); ysfx_gfx_run(p); now_s+=.4; move(mid,tcy); good=good&&want("one wheel step",.05);
            now_s+=.55; ysfx_gfx_update_mouse(p,ysfx_mod_alt,mid,tcy,1,0,0); ysfx_gfx_run(p); ysfx_gfx_update_mouse(p,ysfx_mod_alt,mid,tcy,0,0,0); ysfx_gfx_run(p);
            good=good&&want("reset",.5);
            if (!good) { std::cerr<<"Failure line "<<__LINE__<<" Edge\n"; return 1; }
            // A shelf from an older project keeps its sound until one of its controls is used. Undo brings it back.
            for (double old : {double(kind),kind+.321,kind+.422+1e-6*(181*160+36),kind+.46,kind+.462}) {   // .321: the older "steep"
                const bool dynamic=old-kind>.459;
                ysfx_slider_set_value(p,186+slot,old); move(5,5); move(6,5);
                const double stored=code(), depth=ysfx_slider_get_value(p,153+slot);
                const int dx=int(arr("strip_x",5)+arr("strip_w",5)/2), sx=int(arr("strip_x",4)+arr("strip_w",4)/2);
                now_s+=.55; move(dx,tcy); move(dx,tcy,1); move(dx+20,tcy,1); move(dx+20,tcy);
                const bool changed=code()!=stored;
                const auto steep=[&](){ const double tag=code()-3*std::floor(code()/3)-kind; return int(std::lround((tag-(tag>.4629?.463:.422))*1e6))%181; };
                const int converted=steep();
                if (std::abs(old-kind-.321)<1e-9 && converted!=36) { std::cerr<<"Failure line "<<__LINE__<<" a steep old shelf gets "<<converted*.5+6<<" dB/oct instead of 24\n"; return 1; }
                if (changed==dynamic || ysfx_slider_get_value(p,153+slot)==depth) { std::cerr<<"Failure line "<<__LINE__<<" Depth on an old shelf "<<old<<" gives "<<code()<<"\n"; return 1; }
                click(undo,ty);
                if (code()!=stored) { std::cerr<<"Failure line "<<__LINE__<<" undo on an old shelf "<<old<<" gives "<<code()<<"\n"; return 1; }
                if (!dynamic) {
                    // Channel makes it a new shelf too, with the same Steepness as any other control does.
                    click(int(arr("strip_x",8)+arr("strip_w",8)/2),tcy);
                    if (std::floor(code()/3)!=1 || steep()!=converted) { std::cerr<<"Failure line "<<__LINE__<<" Channel on an old shelf "<<old<<" gives "<<code()<<", Steepness "<<steep()*.5+6<<" instead of "<<converted*.5+6<<"\n"; return 1; }
                    click(undo,ty);
                }
                now_s+=.55; move(sx,tcy); move(sx,tcy,1); move(sx+30,tcy,1); move(sx+30,tcy);
                const double tag=code()-kind;
                if (tag<.4629 || tag>.4995) { std::cerr<<"Failure line "<<__LINE__<<" Sharp on an old shelf "<<old<<" gives "<<code()<<"\n"; return 1; }
                click(undo,ty);
                if (code()!=stored) { std::cerr<<"Failure line "<<__LINE__<<" undo on an old shelf "<<old<<" gives "<<code()<<"\n"; return 1; }
            }
        }
        click(shapeX(0), tcy);
        ysfx_slider_set_value(p,186+slot,0); move(5,5); move(6,5);
        std::cout<<"Edge, and shelves from older projects, OK\n";
    }
    // 3-way Channel switch in top strip sets Stereo(0), Mid(1), Side(2) directly
    const int ch_x=int(arr("strip_x",8)), ch_w=int(arr("strip_w",8));
    for (int c=1; c<=3; ++c) {
        int want=c%3;
        click(ch_x + int(ch_w*(2*want+1)/6), tcy);
        if (int(std::round(ysfx_slider_get_value(p,186+slot)))/3 != want) {
            std::cerr<<"Failure line "<<__LINE__<<" chan "<<ysfx_slider_get_value(p,186+slot)<<"\n"; return 1;
        }
    }
    // The same three in the point's menu: each line sets the channel it names, and the tick stands at that line
    {
        const std::string names[]={"Stereo (left and right)","Mid only (centre)","Side only (edges)"};
        auto menu=[&](int item){ menu_item=item; now_s+=.55; move(ch_x+4,tcy); move(ch_x+4,tcy,ysfx_button_right); move(ch_x+4,tcy); menu_item=0; };
        const double guide=var("guide"); // a menu closes the guide, and the next checks read it
        for (int want : {1,2,0}) {
            menu(0);
            int item=0, at=0; // the menu counts its lines without the dividers
            for (size_t from=0,to; from<=menu_words.size(); from=to+1) {
                to=std::min(menu_words.find('|',from),menu_words.size());
                if (to>from) { ++item; if (menu_words.substr(from,to-from)==names[want]) at=item; }
            }
            if (at) menu(at);
            const int got=int(std::round(ysfx_slider_get_value(p,186+slot)))/3;
            menu(0);
            if (!at || got!=want || menu_words.find("|!"+names[want]+"|")==std::string::npos) {
                std::cerr<<"Failure line "<<__LINE__<<" the menu line "<<names[want]<<" sets channel "<<got<<" instead of "<<want<<": "<<menu_words<<"\n"; return 1;
            }
        }
        *ysfx_find_var(p,"guide")=guide;
        std::cout<<"Stereo, Mid and Side in the point menu OK\n";
    }

    // Width grips, Ctrl-drag Q, grip-up Sharpness, Undo/Redo & A/B preservation
    {
        const int q=26+4*slot;
        ysfx_slider_set_value(p,q,4); move(5,5); move(6,5);
        const double hx=arr("hx",slot), hy=arr("hy",slot), w=var("width");
        const double half=std::max(14.0,w*std::asinh(.5/4)/std::log(1000.));
        const int gx=int(hx+half+3), gy=int(hy);
        move(gx,gy);
        if (int(var("qgrip"))!=2 || int(var("help_id"))!=27) {std::cerr<<"Failure line "<<__LINE__<<" grip "<<var("qgrip")<<"\n"; return 1;}
        move(gx,gy,1); move(gx+40,gy,1); move(gx+40,gy,1); move(gx+40,gy);
        const double wide=ysfx_slider_get_value(p,q), exp_q=1/(2*std::sinh((gx+40-hx)/w*std::log(1000.)));
        if (!(wide<4) || std::abs(wide-exp_q)>1e-6) {std::cerr<<"Failure line "<<__LINE__<<" Q "<<wide<<" vs "<<exp_q<<"\n"; return 1;}
        move(5,5); move(6,5);
        const double half2=std::max(14.0,w*std::asinh(.5/wide)/std::log(1000.));
        move(int(hx+half2+3),gy); move(int(hx+half2+3),gy,1); move(int(hx+3),gy,1); move(int(hx+3),gy,1); move(int(hx+3),gy);
        if (ysfx_slider_get_value(p,q)!=16) {std::cerr<<"Failure line "<<__LINE__<<" clamp "<<ysfx_slider_get_value(p,q)<<"\n"; return 1;}

        // Ctrl + drag up 60 px doubles Q (from 2), frequency and threshold stay
        ysfx_slider_set_value(p,q,2); move(5,5); move(6,5);
        const double f0=ysfx_slider_get_value(p,q-2), g0=ysfx_slider_get_value(p,q-1);
        auto ctrl=[&](int x,int y,int b){ ysfx_gfx_update_mouse(p,ysfx_mod_ctrl,x,y,b,0,0); ysfx_gfx_run(p); };
        ctrl(int(hx),gy,1); ctrl(int(hx),gy-30,1); ctrl(int(hx),gy-60,1); ctrl(int(hx),gy-60,0);
        if (std::abs(ysfx_slider_get_value(p,q)-4)>1e-9 || ysfx_slider_get_value(p,q-2)!=f0 || ysfx_slider_get_value(p,q-1)!=g0)
            {std::cerr<<"Failure line "<<__LINE__<<" ctrl Q "<<ysfx_slider_get_value(p,q)<<"\n"; return 1;}

        // Grip dragged up/down sets point Sharpness (+100 per 120 px)
        const int sc=186+slot; const double shape0=std::round(ysfx_slider_get_value(p,sc));
        ysfx_slider_set_value(p,q,4); move(5,5); move(6,5);
        const double half3=std::max(14.0,w*std::asinh(.5/4)/std::log(1000.));
        const int gx3=int(hx+half3+3);
        move(gx3,gy); move(gx3,gy,1); move(gx3,gy-30,1); move(gx3,gy-60,1); move(gx3,gy-60);
        auto sharp=[&](){ const double v=ysfx_slider_get_value(p,sc),a=std::abs(v-std::round(v)); return a<.01?0.0:a>.4219?double(int(std::lround((a-(a>.4629?.463:.422))*1e6))/181-100):double((int(std::lround((a-.02)/.001))%201)-100); };
        if (sharp()!=50 || ysfx_slider_get_value(p,q)!=4 || std::round(ysfx_slider_get_value(p,sc))!=shape0)
            {std::cerr<<"Failure line "<<__LINE__<<" sharp "<<sharp()<<" Q "<<ysfx_slider_get_value(p,q)<<"\n"; return 1;}
        move(5,5); move(6,5); move(gx3,gy); move(gx3,gy,1); move(gx3,gy+60,1); move(gx3,gy+120,1); move(gx3,gy+120);
        if (sharp()!=-50 || std::round(ysfx_slider_get_value(p,sc))!=shape0) {std::cerr<<"Failure line "<<__LINE__<<" sharp "<<sharp()<<"\n"; return 1;}

        // Shape switch preserves Sharpness
        move(5,5); move(6,5);
        click(shapeX(1), tcy); // Low shelf (1)
        if (sharp()!=-50 || std::round(ysfx_slider_get_value(p,sc))!=1) {std::cerr<<"Failure line "<<__LINE__<<" shape kept "<<sharp()<<"\n"; return 1;}

        // Undo / Redo / A|B preserve Sharpness
        const int undo_cx=int(var("undo_x")+var("undo_w")/2), redo_cx=int(var("redo_x")+var("undo_w")/2);
        const int bank_a=int(var("ab_x")+var("ab_w")*0.25), bank_b=int(var("ab_x")+var("ab_w")*0.75);
        click(undo_cx, ty); if (sharp()!=-50 || std::round(ysfx_slider_get_value(p,sc))!=shape0) {std::cerr<<"Failure line "<<__LINE__<<" undo "<<sharp()<<"\n"; return 1;}
        click(undo_cx, ty); if (sharp()!=50) {std::cerr<<"Failure line "<<__LINE__<<" undo2 "<<sharp()<<"\n"; return 1;}
        click(redo_cx, ty); click(redo_cx, ty); if (sharp()!=-50) {std::cerr<<"Failure line "<<__LINE__<<" redo "<<sharp()<<"\n"; return 1;}
        click(bank_b, ty);
        move(5,5); move(6,5); move(gx3,gy); move(gx3,gy,1); move(gx3,gy-60,1); move(gx3,gy-120,1); move(gx3,gy-120);
        const double inB=sharp();
        click(bank_a, ty); const double backA=sharp();
        click(bank_b, ty);
        if (backA!=-50 || inB==-50 || sharp()!=inB) {std::cerr<<"Failure line "<<__LINE__<<" A/B "<<backA<<" "<<inB<<" "<<sharp()<<"\n"; return 1;}

        // Alt+click (<4 px) on point toggles bypass (handle moves to curve when bypassed, so re-read hy)
        auto alt=[&](int x,int y,int b){ ysfx_gfx_update_mouse(p,ysfx_mod_alt,x,y,b,0,0); ysfx_gfx_run(p); };
        const double st0=ysfx_slider_get_value(p,23+4*slot);
        alt(int(hx),gy,1); alt(int(hx),gy,0);
        if (ysfx_slider_get_value(p,23+4*slot)==st0) {std::cerr<<"Failure line "<<__LINE__<<" alt bypass\n"; return 1;}
        move(5,5);
        const int gy2=int(arr("hy",slot));
        alt(int(hx),gy2,1); alt(int(hx),gy2,0);
        if (ysfx_slider_get_value(p,23+4*slot)!=st0) {std::cerr<<"Failure line "<<__LINE__<<" alt unbypass\n"; return 1;}

        // Headphone Listen button quasi-mode:
        //  - short click (< 4 px, <= 400 ms) = latch toggle ON/OFF
        //  - press & drag (>= 4 px) from unlatched = momentary solo while dragging, stops on release
        //  - long hold (< 4 px, > 400 ms) from unlatched = momentary solo while held, stops on release
        //  - press & drag or hold while ALREADY latched = stays latched on release
        //  - dragging point body while latched keeps solo; Esc / empty graph click ends solo; only 1 point soloed
        move(5,5); move(6,5);
        if (int(var("pt_lst_vis"))!=1 || var("pt_lst_y")<=arr("hy",slot)) {
            std::cerr<<"Failure line "<<__LINE__<<" pt_lst placement\n"; return 1;
        }
        const int lcx=int(var("pt_lst_x")+var("pt_lst_w")/2), lcy=int(var("pt_lst_y")+var("pt_lst_h")/2);
        expect(lcx, lcy, 32);
        // 1. Short click (tolerating 2 px click jitter, <= 400 ms) latches Listen ON without moving freq or adding undo
        const double f_init=ysfx_slider_get_value(p,24+4*slot), g_init=ysfx_slider_get_value(p,25+4*slot);
        const int rev_before_click=int(var("edit_revision"));
        now_s+=.55; move(lcx, lcy, 1); move(lcx+2, lcy, 1); move(lcx+2, lcy, 0);
        if (int(var("solo_slot"))!=slot || int(var("momentary"))!=0 ||
            std::abs(ysfx_slider_get_value(p,24+4*slot)-f_init)>1e-4 || int(var("edit_revision"))!=rev_before_click) {
            std::cerr<<"Failure line "<<__LINE__<<" pt_lst latch on solo="<<var("solo_slot")<<" mom="<<var("momentary")<<" rev="<<var("edit_revision")<<"\n"; return 1;
        }
        // 2. Pressing ALREADY-LATCHED headphones and dragging keeps Listen latched on release, sweeps freq, 1 undo restores
        {
            const int rev0=int(var("edit_revision"));
            now_s+=.55; move(lcx, lcy, 1);
            if (int(var("solo_slot"))!=slot || int(var("momentary"))!=0) { std::cerr<<"Failure line "<<__LINE__<<" latched pt_lst dropped solo on press\n"; return 1; }
            move(lcx-40, lcy+18, 1);
            if (int(var("solo_slot"))!=slot || int(var("momentary"))!=0) { std::cerr<<"Failure line "<<__LINE__<<" latched pt_lst dropped solo mid-drag\n"; return 1; }
            move(lcx-40, lcy+18, 0);
            const double f_lit=ysfx_slider_get_value(p,24+4*slot), g_lit=ysfx_slider_get_value(p,25+4*slot);
            if (int(var("solo_slot"))!=slot || int(var("momentary"))!=0 || f_lit>=f_init*0.9 || std::abs(g_lit-g_init)>1e-4 || int(var("edit_revision"))!=rev0+1) {
                std::cerr<<"Failure line "<<__LINE__<<" latched pt_lst drag solo="<<var("solo_slot")<<" mom="<<var("momentary")<<" f="<<f_lit<<" g="<<g_lit<<" rev="<<var("edit_revision")<<"/"<<rev0+1<<"\n"; return 1;
            }
            click(undo_cx, ty);
            if (std::abs(ysfx_slider_get_value(p,24+4*slot)-f_init)>1e-2) {
                std::cerr<<"Failure line "<<__LINE__<<" latched pt_lst undo "<<ysfx_slider_get_value(p,24+4*slot)<<" vs "<<f_init<<"\n"; return 1;
            }
        }
        // 3. Long hold (> 400 ms) while ALREADY latched stays latched on release
        {
            const int lcx_h=int(var("pt_lst_x")+var("pt_lst_w")/2), lcy_h=int(var("pt_lst_y")+var("pt_lst_h")/2);
            if (int(var("solo_slot"))!=slot) click(lcx_h, lcy_h);
            now_s+=.55; move(lcx_h, lcy_h, 1); now_s+=.55; move(lcx_h, lcy_h, 1); move(lcx_h, lcy_h, 0);
            if (int(var("solo_slot"))!=slot || int(var("momentary"))!=0) {
                std::cerr<<"Failure line "<<__LINE__<<" latched long hold dropped solo="<<var("solo_slot")<<"\n"; return 1;
            }
        }
        // 4. While latched ON, drag point body (freq + thresh): Listen stays latched, headphones icon follows point
        const int lcx_cur=int(var("pt_lst_x")+var("pt_lst_w")/2), lcy_cur=int(var("pt_lst_y")+var("pt_lst_h")/2);
        const double f_before=ysfx_slider_get_value(p,24+4*slot);
        const int px_now=int(arr("hx",slot)), py_now=int(arr("hy",slot));
        move(px_now, py_now, 1); move(px_now+40, py_now-14, 1); move(px_now+40, py_now-14, 0);
        if (int(var("solo_slot"))!=slot || ysfx_slider_get_value(p,24+4*slot)<=f_before) {
            std::cerr<<"Failure line "<<__LINE__<<" drag body while listening\n"; return 1;
        }
        const int lcx2=int(var("pt_lst_x")+var("pt_lst_w")/2), lcy2=int(var("pt_lst_y")+var("pt_lst_h")/2);
        if (lcx2<=lcx_cur) { std::cerr<<"Failure line "<<__LINE__<<" pt_lst did not follow point\n"; return 1; }
        // 5. Second short click unlatches Listen OFF
        click(lcx2, lcy2);
        if (int(var("solo_slot"))!=-1 || int(var("momentary"))!=0) {
            std::cerr<<"Failure line "<<__LINE__<<" pt_lst toggle off solo="<<var("solo_slot")<<"\n"; return 1;
        }
        // 6. Long hold (> 400 ms, no movement) from UNLATCHED = momentary: solo while held, OFF on release, no undo step
        {
            const int rev0=int(var("edit_revision"));
            const double f0=ysfx_slider_get_value(p,24+4*slot);
            now_s+=.55; move(lcx2, lcy2, 1);
            if (int(var("solo_slot"))!=slot || int(var("momentary"))!=1) {
                std::cerr<<"Failure line "<<__LINE__<<" long hold did not enter momentary solo="<<var("solo_slot")<<" mom="<<var("momentary")<<"\n"; return 1;
            }
            now_s+=.50; move(lcx2, lcy2, 1);
            if (int(var("solo_slot"))!=slot || int(var("momentary"))!=1) {
                std::cerr<<"Failure line "<<__LINE__<<" long hold dropped mid-hold\n"; return 1;
            }
            move(lcx2, lcy2, 0);
            if (int(var("solo_slot"))!=-1 || int(var("momentary"))!=0 ||
                std::abs(ysfx_slider_get_value(p,24+4*slot)-f0)>1e-4 || int(var("edit_revision"))!=rev0) {
                std::cerr<<"Failure line "<<__LINE__<<" long hold release did not stop solo="<<var("solo_slot")<<" rev="<<var("edit_revision")<<"\n"; return 1;
            }
        }
        // 7. Press headphones (from Listen OFF), drag 1 octave right (+20 px vertical drift), release:
        //    momentary solo while dragging, STOPS automatically on release, freq moved 1 octave, thresh steady, 1 undo restores
        {
            const double f0=ysfx_slider_get_value(p,24+4*slot), g0=ysfx_slider_get_value(p,25+4*slot);
            const int rev0=int(var("edit_revision"));
            const int dx_oct=int(std::round(var("width")*std::log(2.0)/std::log(1000.0)));
            const int hx0=int(var("pt_lst_x")+var("pt_lst_w")/2), hy0=int(var("pt_lst_y")+var("pt_lst_h")/2);
            now_s+=.55; move(hx0, hy0, 1);
            if (int(var("solo_slot"))!=slot || int(var("momentary"))!=1) { std::cerr<<"Failure line "<<__LINE__<<" pt_lst press did not start momentary Listen\n"; return 1; }
            move(hx0+dx_oct/2, hy0+10, 1);
            if (int(var("solo_slot"))!=slot || int(var("momentary"))!=1) { std::cerr<<"Failure line "<<__LINE__<<" pt_lst mid-drag lost momentary Listen\n"; return 1; }
            move(hx0+dx_oct, hy0+20, 1);
            move(hx0+dx_oct, hy0+20, 0);
            const double f1=ysfx_slider_get_value(p,24+4*slot), g1=ysfx_slider_get_value(p,25+4*slot);
            const double expected_f=std::min(20000.0, f0*2.0);
            if (int(var("solo_slot"))!=-1 || int(var("momentary"))!=0 || std::abs(f1/expected_f-1.0)>0.03 || std::abs(g1-g0)>1e-4 || int(var("edit_revision"))!=rev0+1) {
                std::cerr<<"Failure line "<<__LINE__<<" pt_lst 1-oct momentary drag solo="<<var("solo_slot")<<" mom="<<var("momentary")<<" f1="<<f1<<" want="<<expected_f<<" g1="<<g1<<" rev="<<var("edit_revision")<<"/"<<rev0+1<<"\n"; return 1;
            }
            if (int(var("pt_lst_x")+var("pt_lst_w")/2)<=hx0+dx_oct/2) {
                std::cerr<<"Failure line "<<__LINE__<<" pt_lst did not track 1-oct drag\n"; return 1;
            }
            click(undo_cx, ty);
            if (std::abs(ysfx_slider_get_value(p,24+4*slot)-f0)>1e-2) {
                std::cerr<<"Failure line "<<__LINE__<<" pt_lst 1-oct undo failed "<<ysfx_slider_get_value(p,24+4*slot)<<" vs "<<f0<<"\n"; return 1;
            }
        }
        // 8. Shift = fine modifier on headphones drag (0.1x travel), momentary stops on release, 1 undo restores
        {
            const double f0=ysfx_slider_get_value(p,24+4*slot);
            const int hx0=int(var("pt_lst_x")+var("pt_lst_w")/2), hy0=int(var("pt_lst_y")+var("pt_lst_h")/2);
            now_s+=.55;
            ysfx_gfx_update_mouse(p,ysfx_mod_shift,hx0,hy0,1,0,0); ysfx_gfx_run(p);
            ysfx_gfx_update_mouse(p,ysfx_mod_shift,hx0+100,hy0,1,0,0); ysfx_gfx_run(p);
            ysfx_gfx_update_mouse(p,ysfx_mod_shift,hx0+100,hy0,0,0,0); ysfx_gfx_run(p);
            const double f_fine=ysfx_slider_get_value(p,24+4*slot);
            const double want_fine=f0*std::pow(1000.0, (100.0*0.1)/var("width"));
            if (int(var("solo_slot"))!=-1 || std::abs(f_fine/want_fine-1.0)>0.03) {
                std::cerr<<"Failure line "<<__LINE__<<" pt_lst shift-fine solo="<<var("solo_slot")<<" f="<<f_fine<<" want="<<want_fine<<"\n"; return 1;
            }
            click(undo_cx, ty);
            if (std::abs(ysfx_slider_get_value(p,24+4*slot)-f0)>1e-2) {
                std::cerr<<"Failure line "<<__LINE__<<" pt_lst shift-fine undo failed\n"; return 1;
            }
        }
        // 9. Strip Listen button (cell 9) matches quasi-mode: short click latches on/off, unlatched drag stops on release,
        //    latched drag keeps solo on, Esc and empty-graph click clear solo
        const int slx=int(arr("strip_x",9)+arr("strip_w",9)/2);
        click(slx, tcy);
        if (int(var("solo_slot"))!=slot || int(var("momentary"))!=0) {
            std::cerr<<"Failure line "<<__LINE__<<" strip listen toggle on\n"; return 1;
        }
        click(slx, tcy);
        if (int(var("solo_slot"))!=-1) {
            std::cerr<<"Failure line "<<__LINE__<<" strip listen toggle off\n"; return 1;
        }
        {
            const double f0=ysfx_slider_get_value(p,24+4*slot);
            now_s+=.55; move(slx, tcy, 1); move(slx+35, tcy, 1); move(slx+35, tcy, 0);
            if (int(var("solo_slot"))!=-1 || ysfx_slider_get_value(p,24+4*slot)<=f0*1.1) {
                std::cerr<<"Failure line "<<__LINE__<<" strip listen momentary drag solo="<<var("solo_slot")<<" f="<<ysfx_slider_get_value(p,24+4*slot)<<"\n"; return 1;
            }
            click(undo_cx, ty);
            if (std::abs(ysfx_slider_get_value(p,24+4*slot)-f0)>1e-2) {
                std::cerr<<"Failure line "<<__LINE__<<" strip listen drag undo failed\n"; return 1;
            }
            // Esc clears latched solo, and clicking empty graph clears latched solo
            click(slx, tcy);
            if (int(var("solo_slot"))!=slot) { std::cerr<<"Failure line "<<__LINE__<<" relatch for Esc\n"; return 1; }
            now_s+=.04; ysfx_gfx_add_key(p,0,27,true); ysfx_gfx_add_key(p,0,27,false); ysfx_gfx_run(p);
            if (int(var("solo_slot"))!=-1) { std::cerr<<"Failure line "<<__LINE__<<" Esc did not clear solo\n"; return 1; }
            click(int(arr("hx",slot)), int(arr("hy",slot)));
            click(slx, tcy);
            if (int(var("solo_slot"))!=slot) { std::cerr<<"Failure line "<<__LINE__<<" relatch for empty click\n"; return 1; }
            click(int(var("left"))+25, int(var("bottom"))-25);
            if (int(var("solo_slot"))!=-1) { std::cerr<<"Failure line "<<__LINE__<<" empty click did not clear solo\n"; return 1; }
            click(int(arr("hx",slot)), int(arr("hy",slot)));
        }
        std::cout<<"Top strip, Q grips, Sharpness, Max cut, Undo/Redo, A/B, Alt-click bypass, Point Listen quasi-mode OK\n";
    }

    // Open Advanced drawer (above main bar, 13 non-duplicate DSP controls including Resolution)
    click(int(var("more_x_btn")+var("more_w_btn")/2), ty);
    const int mrh=int(var("m_row_h"));
    int more_ids[]={7,4,17,9,10,11,12,49,18,15,16,19,20};
    for (int i=0;i<13;++i) {
        expect(int(arr("more_x",i)+arr("more_w",i)/2), int(arr("more_y",i))+mrh/2, more_ids[i]);
    }
    // Always-visible Updates header chip across states 0..5: zero overlap, brand visible at 1120x680
    *ysfx_find_var(p,"native_host")=1;
    *ysfx_find_var(p,"native_host_reaper")=1;
    for (int st=0; st<=5; ++st) {
        *ysfx_find_var(p,"native_update_state")=st;
        move(5,5); move(6,5);
        if (var("upd_vis")!=1 || var("upd_w")<24 || var("more_x_btn")+var("more_w_btn")>=var("upd_x") || var("upd_x")+var("upd_w")>=var("q_x") || var("vt_x2")+var("vt_w2")>var("engine_x") || var("ft_x")+var("ft_w")>=var("pre_x") || var("engine_w")<80) {
            std::cerr<<"Failure line "<<__LINE__<<" header Updates chip layout st="<<st<<"\n"; return 1;
        }
        if (st!=2 && var("brand")!=1) {
            std::cerr<<"Failure line "<<__LINE__<<" header brand hidden at 1120px st="<<st<<"\n"; return 1;
        }
        expect(int(var("upd_x")+var("upd_w")/2), ty, 55);
    }
    // Clicking header Updates chip in native mode sets native_about=1 (opens card WITHOUT an unsolicited network check)
    *ysfx_find_var(p,"native_update_state")=0;
    *ysfx_find_var(p,"native_about")=0;
    *ysfx_find_var(p,"native_about_open")=0;
    move(5,5);
    click(int(var("upd_x")+var("upd_w")/2), ty);
    if (var("native_about")!=1 || var("guide")!=0) {
        std::cerr<<"Failure line "<<__LINE__<<" header Updates native_about="<<var("native_about")<<" guide="<<var("guide")<<"\n"; return 1;
    }
    // Clicking header Updates chip in JSFX mode toggles upd_card (ReaPack update card) on and off
    *ysfx_find_var(p,"native_about")=0;
    *ysfx_find_var(p,"native_host")=0;
    move(5,5);
    click(int(var("upd_x")+var("upd_w")/2), ty);
    if (var("upd_card")!=1) {
        std::cerr<<"Failure line "<<__LINE__<<" JSFX Updates chip did not open upd_card\n"; return 1;
    }
    click(int(var("upd_x")+var("upd_w")/2), ty);
    if (var("upd_card")!=0) {
        std::cerr<<"Failure line "<<__LINE__<<" JSFX Updates chip did not close upd_card\n"; return 1;
    }
    // Re-open ? guide for remaining hover checks below
    click(q_cx, ty);
    move(5,5);
    // Verify Main bar stays visible when Advanced is open!
    for (int j=0;j<8;++j) {
        int cx=int(arr("card_x",j)+arr("card_w",j)/2);
        expect(cx, bcy, primary[j]);
    }

    // Verify unified Speed <-> Attack/Release UI sync (both directions)
    {
        // Dragging Speed card (card index 2) to the right raises Attack (>12 ms) and Release (>70 ms)
        const int spx=int(arr("card_x",2)+arr("card_w",2)/2);
        move(spx, bcy); move(spx, bcy, 1); move(spx+50, bcy, 1); move(spx+50, bcy, 0);
        const double sp1=ysfx_slider_get_value(p,2), att1=ysfx_slider_get_value(p,8), rel1=ysfx_slider_get_value(p,9);
        if (!(sp1>55 && att1>14 && rel1>80)) {
            std::cerr<<"Failure line "<<__LINE__<<" speed drag sync "<<sp1<<" "<<att1<<" "<<rel1<<"\n"; return 1;
        }
        // Reset Speed via Alt+click -> restores 50% / 12 ms / 70 ms together
        ysfx_gfx_update_mouse(p,ysfx_mod_alt,spx,bcy,1,0,0); ysfx_gfx_run(p);
        ysfx_gfx_update_mouse(p,ysfx_mod_alt,spx,bcy,0,0,0); ysfx_gfx_run(p);
        if (std::abs(ysfx_slider_get_value(p,2)-50)>1e-4 || std::abs(ysfx_slider_get_value(p,8)-12)>1e-3 || std::abs(ysfx_slider_get_value(p,9)-70)>1e-3) {
            std::cerr<<"Failure line "<<__LINE__<<" speed reset sync "<<ysfx_slider_get_value(p,2)<<" "<<ysfx_slider_get_value(p,8)<<" "<<ysfx_slider_get_value(p,9)<<"\n"; return 1;
        }
        // Advanced is already open above; drag Release (row index 4: 7,13,17,9,10,...) right -> Speed moves up!
        const int rlx=int(arr("more_x",4)+arr("more_w",4)/2), rly=int(arr("more_y",4)+var("m_row_h")/2);
        move(rlx, rly); move(rlx, rly, 1); move(rlx+80, rly, 1); move(rlx+80, rly, 0);
        if (!(ysfx_slider_get_value(p,9)>150 && ysfx_slider_get_value(p,2)>55)) {
            std::cerr<<"Failure line "<<__LINE__<<" release drag sync "<<ysfx_slider_get_value(p,9)<<" sp="<<ysfx_slider_get_value(p,2)<<"\n"; return 1;
        }
        // Restore defaults via Alt+click on Speed
        ysfx_gfx_update_mouse(p,ysfx_mod_alt,spx,bcy,1,0,0); ysfx_gfx_run(p);
        ysfx_gfx_update_mouse(p,ysfx_mod_alt,spx,bcy,0,0,0); ysfx_gfx_run(p);
        std::cout<<"Unified Speed <-> Attack/Release UI sync OK\n";
    }

    // Verify double-click (even with 2 px hand jitter) & Ctrl-click reset sliders to default
    {
        auto dblclick=[&](int x,int y,int jitter=0){
            now_s+=.55; move(x,y,1); if(jitter) move(x+jitter,y,1); move(x+jitter,y,0);
            now_s+=.12; move(x+jitter,y,1); move(x+jitter,y,0);
        };
        // 1. Sharpness card double-click (with 2 px jitter on first click) resets 135 -> 50 (33% display)
        ysfx_slider_set_value(p,7,135); move(5,5);
        dblclick(int(arr("card_x",4)+arr("card_w",4)/2), bcy, 2);
        if (std::abs(ysfx_slider_get_value(p,7)-50)>1e-4) {
            std::cerr<<"Failure line "<<__LINE__<<" dblclick sharpness "<<ysfx_slider_get_value(p,7)<<"\n"; return 1;
        }
        // 2. Speed card double-click resets Speed=50, Attack=12, Release=70 together
        ysfx_slider_set_value(p,8,0.1); ysfx_slider_set_value(p,9,5000); ysfx_slider_set_value(p,2,95); move(5,5);
        dblclick(int(arr("card_x",2)+arr("card_w",2)/2), bcy);
        if (std::abs(ysfx_slider_get_value(p,2)-50)>1e-4 || std::abs(ysfx_slider_get_value(p,8)-12)>1e-3 || std::abs(ysfx_slider_get_value(p,9)-70)>1e-3) {
            std::cerr<<"Failure line "<<__LINE__<<" dblclick speed "<<ysfx_slider_get_value(p,2)<<" "<<ysfx_slider_get_value(p,8)<<" "<<ysfx_slider_get_value(p,9)<<"\n"; return 1;
        }
        // 3. Advanced Release row double-click resets Release=70 and re-syncs Speed=50
        ysfx_slider_set_value(p,9,5000); ysfx_slider_set_value(p,2,95); move(5,5);
        dblclick(int(arr("more_x",4)+arr("more_w",4)/2), int(arr("more_y",4)+var("m_row_h")/2));
        if (std::abs(ysfx_slider_get_value(p,9)-70)>1e-3 || std::abs(ysfx_slider_get_value(p,2)-50)>1e-3) {
            std::cerr<<"Failure line "<<__LINE__<<" dblclick release "<<ysfx_slider_get_value(p,9)<<" sp="<<ysfx_slider_get_value(p,2)<<"\n"; return 1;
        }
        // 4. Top-strip per-point Sharpness double-click resets back to neutral (0 raw = 50% display)
        const int spx=int(arr("strip_x",4)+arr("strip_w",4)/2);
        move(spx, tcy); move(spx, tcy, 1); move(spx+40, tcy, 1); move(spx+40, tcy, 0);
        dblclick(spx, tcy, 1);
        const double sv=ysfx_slider_get_value(p,186+slot), sa=std::abs(sv-std::round(sv));
        if (sa>=.01 && (sa<.4219 || int(std::lround((sa-(sa>.4629?.463:.422))*1e6))/181!=100)) {
            std::cerr<<"Failure line "<<__LINE__<<" dblclick strip sharp "<<sa<<"\n"; return 1;
        }
        // 5. Ctrl-click on Depth card resets 90 -> 50
        ysfx_slider_set_value(p,0,90); move(5,5);
        const int dpx=int(arr("card_x",0)+arr("card_w",0)/2);
        now_s+=.55;
        ysfx_gfx_update_mouse(p,ysfx_mod_ctrl,dpx,bcy,1,0,0); ysfx_gfx_run(p);
        ysfx_gfx_update_mouse(p,ysfx_mod_ctrl,dpx,bcy,0,0,0); ysfx_gfx_run(p);
        if (std::abs(ysfx_slider_get_value(p,0)-50)>1e-4) {
            std::cerr<<"Failure line "<<__LINE__<<" ctrl-click depth "<<ysfx_slider_get_value(p,0)<<"\n"; return 1;
        }
        std::cout<<"Double-click and Ctrl-click slider reset OK\n";
    }

    // Verify double-clicking the graph creates a new point with 2.5x wider default Q (0.8) and wider Listens-to width
    {
        // Close Advanced drawer so graph is completely open
        click(int(var("more_x_btn")+var("more_w_btn")/2), ty);
        auto dbl=[&](int x,int y){
            now_s+=.55; move(x,y,1); move(x,y,0);
            now_s+=.12; move(x,y,1); move(x,y,0);
        };
        const int gx=int(var("left")+var("width")*0.48);
        const int gy=int(var("top")+var("height")*0.42);
        dbl(gx, gy);
        const int nslot=int(var("selected"));
        if (nslot<3) {
            std::cerr<<"Failure line "<<__LINE__<<" new point slot "<<nslot<<"\n"; return 1;
        }
        const double nq=ysfx_slider_get_value(p,26+4*nslot);
        const double nd=ysfx_slider_get_value(p,153+nslot);
        const double own_oct=2.0*std::asinh(0.5/nq)/std::log(2.0);
        if (std::abs(nq-0.8)>1e-4 || std::abs(nd-100.0)>1e-4 || own_oct<1.65) {
            std::cerr<<"Failure line "<<__LINE__<<" new point Q="<<nq<<" Depth="<<nd<<" oct="<<own_oct<<"\n"; return 1;
        }
        // Resetting Q on the strip also resets to 0.8
        ysfx_slider_set_value(p,26+4*nslot,6.0); move(5,5);
        dbl(int(arr("strip_x",2)+arr("strip_w",2)/2), tcy);
        if (std::abs(ysfx_slider_get_value(p,26+4*nslot)-0.8)>1e-4) {
            std::cerr<<"Failure line "<<__LINE__<<" Q reset "<<ysfx_slider_get_value(p,26+4*nslot)<<"\n"; return 1;
        }
        std::cout<<"New point default Q=0.8 (2.5x wider, "<<own_oct<<" oct) and Depth=100% OK\n";
    }

    // Verify rubber-band marquee selection, multi-point relative edits, typed set-all, group drag, single Undo, and menu-closes-guide
    {
        // Reset to clean Init (3 points: P01 @ 200 Hz, P02 @ 3 kHz, P03 @ 5 kHz)
        const int pre_x=int(var("pre_x")), pre_w=int(var("pre_w"));
        click(pre_x + pre_w - 12, ty); // Vocal
        click(pre_x + 12, ty);         // Init
        // Opening View menu while ? guide is open immediately closes guide (zero menu-over-help overlap)
        if (int(var("guide"))!=1) click(q_cx, ty);
        if (int(var("guide"))!=1) { std::cerr<<"Failure line "<<__LINE__<<" guide not open\n"; return 1; }
        click(int(var("vt_x0")+var("vt_w0")/2), ty);
        if (int(var("guide"))!=0) { std::cerr<<"Failure line "<<__LINE__<<" View menu did not close guide\n"; return 1; }
        move(5,5);

        auto drag_mod=[&](int x0,int y0,int x1,int y1,int mod){
            now_s+=.55;
            ysfx_gfx_update_mouse(p,mod,x0,y0,0,0,0); ysfx_gfx_run(p);
            ysfx_gfx_update_mouse(p,mod,x0,y0,1,0,0); ysfx_gfx_run(p);
            ysfx_gfx_update_mouse(p,mod,(x0+x1)/2,(y0+y1)/2,1,0,0); ysfx_gfx_run(p);
            ysfx_gfx_update_mouse(p,mod,x1,y1,1,0,0); ysfx_gfx_run(p);
            ysfx_gfx_update_mouse(p,mod,x1,y1,0,0,0); ysfx_gfx_run(p);
        };
        auto click_mod=[&](int x,int y,int mod){
            now_s+=.55;
            ysfx_gfx_update_mouse(p,mod,x,y,0,0,0); ysfx_gfx_run(p);
            ysfx_gfx_update_mouse(p,mod,x,y,1,0,0); ysfx_gfx_run(p);
            ysfx_gfx_update_mouse(p,mod,x,y,0,0,0); ysfx_gfx_run(p);
        };
        auto send_key=[&](uint32_t k){
            now_s+=.04;
            ysfx_gfx_add_key(p,0,k,true); ysfx_gfx_add_key(p,0,k,false);
            ysfx_gfx_run(p);
        };
        const int x0=int(arr("hx",0)), y0=int(arr("hy",0));
        const int x1=int(arr("hx",1)), y1=int(arr("hy",1));
        const int x2=int(arr("hx",2)), y2=int(arr("hy",2));
        // 1. Plain click-drag on empty graph draws marquee and selects P02 & P03
        drag_mod(x1-40, std::min(y1,y2)-40, x2+40, std::max(y1,y2)+40, 0);
        if (int(var("sel_count"))!=2 || arr("sel_arr",0)!=0 || arr("sel_arr",1)!=1 || arr("sel_arr",2)!=1) {
            std::cerr<<"Failure line "<<__LINE__<<" marquee plain sel_count="<<var("sel_count")<<"\n"; return 1;
        }
        // 2. Shift+drag adds P01 -> all 3 selected
        drag_mod(x0-35, y0-35, x0+35, y0+35, ysfx_mod_shift);
        if (int(var("sel_count"))!=3 || arr("sel_arr",0)!=1 || arr("sel_arr",1)!=1 || arr("sel_arr",2)!=1) {
            std::cerr<<"Failure line "<<__LINE__<<" marquee shift-add sel_count="<<var("sel_count")<<"\n"; return 1;
        }
        // 3. Ctrl+drag over P02 toggles P02 off -> 2 selected
        drag_mod(x1-25, y1-25, x1+25, y1+25, ysfx_mod_ctrl);
        if (int(var("sel_count"))!=2 || arr("sel_arr",0)!=1 || arr("sel_arr",1)!=0 || arr("sel_arr",2)!=1) {
            std::cerr<<"Failure line "<<__LINE__<<" marquee ctrl-toggle sel_count="<<var("sel_count")<<"\n"; return 1;
        }
        // 4. Ctrl+click on P02 toggles P02 back in -> 3 selected
        click_mod(x1, y1, ysfx_mod_ctrl);
        if (int(var("sel_count"))!=3 || arr("sel_arr",1)!=1) {
            std::cerr<<"Failure line "<<__LINE__<<" ctrl-click toggle sel_count="<<var("sel_count")<<"\n"; return 1;
        }
        // 5. Esc clears selection; plain click empty clears selection
        send_key(27);
        if (int(var("sel_count"))!=0) { std::cerr<<"Failure line "<<__LINE__<<" Esc clear failed\n"; return 1; }
        drag_mod(x0-40, std::min({y0,y1,y2})-40, x2+40, std::max({y0,y1,y2})+40, 0);
        if (int(var("sel_count"))!=3) { std::cerr<<"Failure line "<<__LINE__<<" marquee all-3 failed\n"; return 1; }
        click(int(var("left"))+25, int(var("bottom"))-25);
        if (int(var("sel_count"))!=0) { std::cerr<<"Failure line "<<__LINE__<<" empty click clear failed\n"; return 1; }

        // Give P01/P02/P03 distinct Depth (70/100/130%), Sharp (-30/0/+30 raw), Thresh (-8/-10/-12 dB), Q (0.8/1.2/2.0)
        ysfx_slider_set_value(p, 153+0, 70);  ysfx_slider_set_value(p, 153+1, 100); ysfx_slider_set_value(p, 153+2, 130);
        ysfx_slider_set_value(p, 186+0, 0.09); ysfx_slider_set_value(p, 186+1, 0.0); ysfx_slider_set_value(p, 186+2, 0.15); // -30, 0, +30 raw
        ysfx_slider_set_value(p, 25+4*0, -8); ysfx_slider_set_value(p, 25+4*1, -10); ysfx_slider_set_value(p, 25+4*2, -12);
        ysfx_slider_set_value(p, 26+4*0, 0.8); ysfx_slider_set_value(p, 26+4*1, 1.2); ysfx_slider_set_value(p, 26+4*2, 2.0);
        move(5,5); move(6,5);
        // Select all 3 via marquee
        const int y0m=int(arr("hy",0)), y1m=int(arr("hy",1)), y2m=int(arr("hy",2));
        drag_mod(int(arr("hx",0))-40, std::min({y0m,y1m,y2m})-40, int(arr("hx",2))+40, std::max({y0m,y1m,y2m})+40, 0);
        if (int(var("sel_count"))!=3) { std::cerr<<"Failure line "<<__LINE__<<" re-select 3 failed\n"; return 1; }

        auto sharp_of=[&](int i){ const double v=ysfx_slider_get_value(p,186+i), a=std::abs(v-std::round(v)); return a<.01?0.0:double((int(std::lround((a-.02)/.001))%201)-100); };
        const int undo_cx=int(var("undo_x")+var("undo_w")/2);

        // Three bells become shelves together: each starts at 12 dB/oct with its own Sharp, and keeps both as a bell again
        for (int sh : {1,0}) {
            click(shapeX(sh),tcy);
            for (int i=0;i<3;++i) {
                const double v=ysfx_slider_get_value(p,186+i), w=(sh ? 1.463 : .422)+1e-6*(181*(70+30*i)+12);
                if (std::abs(v-w)>1e-9) { std::cerr<<"Failure line "<<__LINE__<<" three points to shape "<<sh<<": "<<i<<" "<<v<<" not "<<w<<"\n"; return 1; }
            }
        }
        click(undo_cx, ty); click(undo_cx, ty); move(5,5);

        // Three old shelves to High: the edit ends their automation too, so nothing is left for the next edit.
        { double keep[3]; for (int i=0;i<3;++i) { keep[i]=ysfx_slider_get_value(p,186+i); ysfx_slider_set_value(p,186+i,1); }
          move(5,5); click(shapeX(2),tcy);
          if (std::round(ysfx_slider_get_value(p,187))!=2 || var("adopted")!=0) { std::cerr<<"Failure line "<<__LINE__<<" three old shelves to High: "<<ysfx_slider_get_value(p,187)<<", left open "<<var("adopted")<<"\n"; return 1; }
          click(undo_cx, ty); for (int i=0;i<3;++i) ysfx_slider_set_value(p,186+i,keep[i]); move(5,5); }

        // A right-click on Steepness opens its list; the choice goes to every selected point
        const int st_cx=int(arr("strip_x",12)+arr("strip_w",12)/2);
        menu_item=5; now_s+=.55; move(st_cx,cellY(12)); move(st_cx,cellY(12),ysfx_button_right); move(st_cx,cellY(12)); menu_item=0;
        for (int i=0;i<3;++i) {
            const double v=ysfx_slider_get_value(p,186+i), a=std::abs(v-std::round(v));
            if (std::abs((int(std::lround((a-(a>.4629?.463:.422))*1e6))%181)*.5+6-48)>1e-9) { std::cerr<<"Failure line "<<__LINE__<<" Steepness list on three points "<<i<<" "<<v<<"\n"; return 1; }
        }
        click(undo_cx, ty);
        move(5,5);

        // 6. Relative drag on DEPTH slider keeps exact differences (+30% between points) and undoes in ONE step
        const int d_cx=int(arr("strip_x",5)+arr("strip_w",5)/2);
        // Use the same proportion of the resized track without hitting either stop.
        const int distance=int(.30*(arr("strip_w",5)-16));
        drag_mod(d_cx, tcy, d_cx-distance, tcy, 0);
        const double d0=ysfx_slider_get_value(p,153+0), d1=ysfx_slider_get_value(p,153+1), d2=ysfx_slider_get_value(p,153+2);
        if (!(d0<65 && std::abs((d1-d0)-30.0)<0.2 && std::abs((d2-d1)-30.0)<0.2)) {
            std::cerr<<"Failure line "<<__LINE__<<" multi relative depth "<<d0<<" "<<d1<<" "<<d2<<"\n"; return 1;
        }
        click(undo_cx, ty);
        if (std::abs(ysfx_slider_get_value(p,153+0)-70)>1e-3 || std::abs(ysfx_slider_get_value(p,153+1)-100)>1e-3 || std::abs(ysfx_slider_get_value(p,153+2)-130)>1e-3) {
            std::cerr<<"Failure line "<<__LINE__<<" multi depth single undo failed\n"; return 1;
        }

        // 7. Relative drag on SHARP slider keeps exact differences and undoes in ONE step
        const int s_cx=int(arr("strip_x",4)+arr("strip_w",4)/2);
        drag_mod(s_cx, tcy, s_cx+distance, tcy, 0);
        const double s0=sharp_of(0), s1=sharp_of(1), s2=sharp_of(2);
        if (!(s1>10 && std::abs((s1-s0)-30.0)<=1.5 && std::abs((s2-s1)-30.0)<=1.5)) {
            std::cerr<<"Failure line "<<__LINE__<<" multi relative sharp "<<s0<<" "<<s1<<" "<<s2<<"\n"; return 1;
        }
        click(undo_cx, ty);
        if (std::abs(sharp_of(0)+30)>1.5 || std::abs(sharp_of(1))>1.5 || std::abs(sharp_of(2)-30)>1.5) {
            std::cerr<<"Failure line "<<__LINE__<<" multi sharp single undo failed\n"; return 1;
        }

        // 8. Relative drag on THRESH and Q keeps differences/ratios
        const int th_cx=int(arr("strip_x",1)+arr("strip_w",1)/2);
        drag_mod(th_cx, tcy, th_cx+24, tcy, 0);
        const double th0=ysfx_slider_get_value(p,25+4*0), th1=ysfx_slider_get_value(p,25+4*1), th2=ysfx_slider_get_value(p,25+4*2);
        if (!(th0>-7.5 && std::abs((th0-th1)-2.0)<0.1 && std::abs((th1-th2)-2.0)<0.1)) {
            std::cerr<<"Failure line "<<__LINE__<<" multi relative thresh "<<th0<<" "<<th1<<" "<<th2<<"\n"; return 1;
        }
        click(undo_cx, ty);
        const int q_x_s=int(arr("strip_x",2)+arr("strip_w",2)/2);
        drag_mod(q_x_s, tcy, q_x_s+24, tcy, 0);
        const double q0=ysfx_slider_get_value(p,26+4*0), q1=ysfx_slider_get_value(p,26+4*1), q2=ysfx_slider_get_value(p,26+4*2);
        if (!(q0>0.9 && std::abs((q1/q0)-1.5)<0.05 && std::abs((q2/q1)-(2.0/1.2))<0.05)) {
            std::cerr<<"Failure line "<<__LINE__<<" multi relative Q "<<q0<<" "<<q1<<" "<<q2<<"\n"; return 1;
        }
        click(undo_cx, ty);

        // 9. Typed value (Shift+double-click on DEPTH -> "85" + Enter) sets ALL 3 to 85%, single Undo restores
        now_s+=.55;
        ysfx_gfx_update_mouse(p,ysfx_mod_shift,d_cx,tcy,1,0,0); ysfx_gfx_run(p);
        ysfx_gfx_update_mouse(p,ysfx_mod_shift,d_cx,tcy,0,0,0); ysfx_gfx_run(p);
        now_s+=.10;
        ysfx_gfx_update_mouse(p,ysfx_mod_shift,d_cx,tcy,1,0,0); ysfx_gfx_run(p);
        ysfx_gfx_update_mouse(p,ysfx_mod_shift,d_cx,tcy,0,0,0); ysfx_gfx_run(p);
        send_key('8'); send_key('5'); send_key(13);
        if (std::abs(ysfx_slider_get_value(p,153+0)-85)>1e-3 || std::abs(ysfx_slider_get_value(p,153+1)-85)>1e-3 || std::abs(ysfx_slider_get_value(p,153+2)-85)>1e-3) {
            std::cerr<<"Failure line "<<__LINE__<<" multi typed set-all depth failed\n"; return 1;
        }
        click(undo_cx, ty);

        // 9b. Multi-select MAX CUT: typed value sets all 3 to 4.5 dB, relative drag moves all 3 together, single Undo restores
        const int mc_cx=int(arr("strip_x",6)+arr("strip_w",6)/2);
        now_s+=.55;
        ysfx_gfx_update_mouse(p,ysfx_mod_shift,mc_cx,tcy,1,0,0); ysfx_gfx_run(p);
        ysfx_gfx_update_mouse(p,ysfx_mod_shift,mc_cx,tcy,0,0,0); ysfx_gfx_run(p);
        now_s+=.10;
        ysfx_gfx_update_mouse(p,ysfx_mod_shift,mc_cx,tcy,1,0,0); ysfx_gfx_run(p);
        ysfx_gfx_update_mouse(p,ysfx_mod_shift,mc_cx,tcy,0,0,0); ysfx_gfx_run(p);
        send_key('4'); send_key('.'); send_key('5'); send_key(13);
        if (std::abs(arr("pt_max_cut",0)-4.5)>1e-3 || std::abs(arr("pt_max_cut",1)-4.5)>1e-3 || std::abs(arr("pt_max_cut",2)-4.5)>1e-3) {
            std::cerr<<"Failure line "<<__LINE__<<" multi typed set-all max cut failed "<<arr("pt_max_cut",0)<<"\n"; return 1;
        }
        drag_mod(mc_cx, tcy, mc_cx+24, tcy, 0);
        if (!(arr("pt_max_cut",0)>5.0 && std::abs(arr("pt_max_cut",0)-arr("pt_max_cut",1))<1e-3 && std::abs(arr("pt_max_cut",1)-arr("pt_max_cut",2))<1e-3)) {
            std::cerr<<"Failure line "<<__LINE__<<" multi relative max cut drag "<<arr("pt_max_cut",0)<<" "<<arr("pt_max_cut",1)<<"\n"; return 1;
        }
        click(undo_cx, ty); click(undo_cx, ty);
        if (arr("pt_max_cut",0)<=24.05 || arr("pt_max_cut",1)<=24.05 || arr("pt_max_cut",2)<=24.05) {
            std::cerr<<"Failure line "<<__LINE__<<" multi max cut undo failed "<<arr("pt_max_cut",0)<<"\n"; return 1;
        }

        // 10. Shape and Channel set all 3, and dragging one selected point moves all 3 in freq/thresh
        click(shapeX(1), tcy); // Low shelf
        const int ch_cx_m=int(arr("strip_x",8)+arr("strip_w",8)*0.55); // Mid
        click(ch_cx_m, tcy);
        for (int i=0;i<3;++i) {
            const int scv=int(std::round(ysfx_slider_get_value(p,186+i)));
            if (scv%3!=1 || scv/3!=1) { std::cerr<<"Failure line "<<__LINE__<<" multi shape/ch slot "<<i<<"="<<scv<<"\n"; return 1; }
        }
        click(undo_cx, ty); click(undo_cx, ty);

        const double f0b=ysfx_slider_get_value(p,24+4*0), f1b=ysfx_slider_get_value(p,24+4*1), f2b=ysfx_slider_get_value(p,24+4*2);
        const double g0b=ysfx_slider_get_value(p,25+4*0), g1b=ysfx_slider_get_value(p,25+4*1), g2b=ysfx_slider_get_value(p,25+4*2);
        const int px1=int(arr("hx",1)), py1=int(arr("hy",1));
        drag_mod(px1, py1, px1+30, py1-20, 0);
        const double r0=ysfx_slider_get_value(p,24+4*0)/f0b, r1=ysfx_slider_get_value(p,24+4*1)/f1b, r2=ysfx_slider_get_value(p,24+4*2)/f2b;
        const double dg0=ysfx_slider_get_value(p,25+4*0)-g0b, dg1=ysfx_slider_get_value(p,25+4*1)-g1b, dg2=ysfx_slider_get_value(p,25+4*2)-g2b;
        if (!(r0>1.1 && std::abs(r0-r1)<0.02 && std::abs(r1-r2)<0.02 && dg0>1.0 && std::abs(dg0-dg1)<0.1 && std::abs(dg1-dg2)<0.1)) {
            std::cerr<<"Failure line "<<__LINE__<<" group drag ratios "<<r0<<"/"<<r1<<"/"<<r2<<" dg "<<dg0<<"/"<<dg1<<"/"<<dg2<<"\n"; return 1;
        }
        click(undo_cx, ty);
        if (std::abs(ysfx_slider_get_value(p,24+4*0)-f0b)>1e-2 || std::abs(ysfx_slider_get_value(p,24+4*2)-f2b)>1e-2) {
            std::cerr<<"Failure line "<<__LINE__<<" group drag single undo failed\n"; return 1;
        }
        // 11. A group stops when its first point reaches a limit. Proportions survive going far past it and back, in
        // separate moves, by wheel, slider, width handle, dot and arrow keys. Undo brings the start back.
        {
            const auto val=[&](int kind,int i){ const double v=ysfx_slider_get_value(p,24+4*i+kind); // 0 Hz, 1 dB, 2 Q, 3 Steepness
                if (kind==3) { const double c=ysfx_slider_get_value(p,186+i), a=std::abs(c-std::round(c)); return (std::lround((a-(a>.4629?.463:.422))*1e6)%181)*.5+6; }
                return kind==1?v-arr("pt_thr_ext",i):v; };
            std::vector<double> kept; for (int i=0;i<256;++i) kept.push_back(ysfx_slider_get_value(p,i));
            const double start[4][3]={{100,1000,6000},{-30,-10,12},{.6,1,4},{12,24,60}};
            const int cell[4]={0,1,2,12};
            for (int kind=0;kind<4;++kind) for (int way=0;way<5;++way) {
                if ((way==2 && kind!=2) || (way==3 && kind>1) || (way==4 && kind>1)) continue;
                now_s+=.55; move(5,5);
                for (int i=0;i<3;++i) { for (int k=0;k<3;++k) ysfx_slider_set_value(p,24+4*i+k,start[k][i]); ysfx_slider_set_value(p,186+i,.422+1e-6*(181*100+(start[3][i]-6)*2)); }
                move(5,5); move(6,5); now_s+=.55; move(5,5);
                const auto same=[&](const char* when){
                    for (int i=1;i<3;++i) { const bool ratio=kind==0||kind==2; const double a=val(kind,0), b=val(kind,i), want=ratio?start[kind][i]/start[kind][0]:start[kind][i]-start[kind][0], got=ratio?b/a:b-a;
                        if (std::abs(got-want)>(ratio?.004*want:kind==3?.51:.01)) { std::cerr<<"Failure line "<<__LINE__<<" group of points, setting "<<kind<<", way "<<way<<", "<<when<<": "<<val(kind,0)<<" "<<val(kind,1)<<" "<<val(kind,2)<<"\n"; return false; } }
                    return true; };
                const int sx=int(arr("strip_x",cell[kind])+arr("strip_w",cell[kind])/2);
                const auto go=[&](int dir){
                    if (way==0) { now_s+=.55; move(sx,tcy); for (int n=0;n<60;++n) { now_s+=.02; ysfx_gfx_update_mouse(p,0,sx,tcy,0,4*dir,0); ysfx_gfx_run(p); } now_s+=.55; move(sx,tcy); move(5,5); }
                    else if (way==1) drag_mod(sx,tcy,sx+900*dir,tcy,0);
                    else if (way==2) { const int s=int(var("selected")); const double h=var("width")*std::log(1.0/(2*val(2,s))+std::sqrt(1+1/(4*val(2,s)*val(2,s))))/std::log(1000.0);
                        const int gx=int(arr("hx",s)+(h>14?h:14)), gy=int(arr("hy",s)); drag_mod(gx,gy,dir>0?int(arr("hx",s))+1:gx+700,gy,0); }
                    else if (way==3) { const int gx=int(arr("hx",1)), gy=int(arr("hy",1)); kind==0?drag_mod(gx,gy,gx+900*dir,gy,0):drag_mod(gx,gy,gx,gy-900*dir,0); }
                    else for (int n=0;n<300;++n) send_key(kind==0?(dir>0?ysfx_key_right:ysfx_key_left):(dir>0?ysfx_key_up:ysfx_key_down)); };
                const double before=val(kind,0);
                go(1); const double up=val(kind,0); if (!same("up")) return 1;
                if (!(up>before*1.0+(kind==2?.05:.4))) { std::cerr<<"Failure line "<<__LINE__<<" group did not move, setting "<<kind<<", way "<<way<<": "<<before<<" "<<up<<"\n"; return 1; }
                go(-1); const double low=val(kind,0); if (!same("down")) return 1;
                if (!(low<before)) { std::cerr<<"Failure line "<<__LINE__<<" group did not come back, setting "<<kind<<", way "<<way<<": "<<low<<"\n"; return 1; }
                go(1); if (!same("up again")) return 1;
                if (way<4) { click(undo_cx,ty); click(undo_cx,ty); click(undo_cx,ty); if (std::abs(val(kind,0)-before)>.01*std::abs(before)+.01) { std::cerr<<"Failure line "<<__LINE__<<" group undo, setting "<<kind<<", way "<<way<<": "<<val(kind,0)<<" instead of "<<before<<"\n"; return 1; } }
            }
            for (int i=0;i<256;++i) if (ysfx_slider_get_value(p,i)!=kept[i]) ysfx_slider_set_value(p,i,kept[i]);
            now_s+=.55; move(5,5); move(6,5);
            std::cout<<"A group keeps its proportions at the limits: Freq, Threshold, Q and Steepness, by wheel, slider, handle, dot and keys OK\n";
        }
        // Plain click on one member of multi-select without drag narrows to that point
        click(int(arr("hx",1)), int(arr("hy",1)));
        if (int(var("sel_count"))!=1 || int(var("selected"))!=1) {
            std::cerr<<"Failure line "<<__LINE__<<" narrow multi-select on plain click failed\n"; return 1;
        }
        // Verify Channel, Max cut, and Listen hover tooltips dwell cleanly (guide is off here)
        const int ch_mid=int(arr("strip_x",8)+arr("strip_w",8)/2);
        move(ch_mid, tcy); now_s+=0.7; move(ch_mid, tcy);
        if (int(var("tip_show"))!=1 || int(var("tip_id"))!=53) {
            std::cerr<<"Failure line "<<__LINE__<<" channel tooltip tip_show="<<var("tip_show")<<" id="<<var("tip_id")<<"\n"; return 1;
        }
        const int mc_mid=int(arr("strip_x",6)+arr("strip_w",6)/2);
        move(mc_mid, tcy); now_s+=0.7; move(mc_mid, tcy);
        if (int(var("tip_show"))!=1 || int(var("tip_id"))!=56) {
            std::cerr<<"Failure line "<<__LINE__<<" max cut tooltip tip_show="<<var("tip_show")<<" id="<<var("tip_id")<<"\n"; return 1;
        }
        const int ptl_mx=int(var("pt_lst_x")+var("pt_lst_w")/2), ptl_my=int(var("pt_lst_y")+var("pt_lst_h")/2);
        move(ptl_mx, ptl_my); now_s+=0.7; move(ptl_mx, ptl_my);
        if (int(var("tip_show"))!=1 || int(var("tip_id"))!=32) {
            std::cerr<<"Failure line "<<__LINE__<<" listen tooltip tip_show="<<var("tip_show")<<" id="<<var("tip_id")<<"\n"; return 1;
        }
        // Verify smallest 720x440 window keeps strip controls valid and uncramped (including per-point MAX CUT)
        std::vector<uint8_t> small_px(720*440*4);
        gc.pixels=small_px.data(); gc.pixel_width=720; gc.pixel_height=440;
        ysfx_gfx_setup(p,&gc);
        move(5,5); move(6,5);
        // The buttons keep a size a finger-steady click can hit, and Pts stays in reach.
        if (!sliderLayout({4,5,6},44) || arr("strip_w",8)<44 || arr("strip_w",9)<20 || var("shape_w")<18 || var("vt_w1")<20) {
            std::cerr<<"Failure line "<<__LINE__<<" 720x440 strip cramped sharp="<<arr("strip_w",4)<<" depth="<<arr("strip_w",5)<<" mc="<<arr("strip_w",6)<<" ch="<<arr("strip_w",8)<<"\n"; return 1;
        }
        gc.pixels=pixels.data(); gc.pixel_width=1120; gc.pixel_height=680;
        ysfx_gfx_setup(p,&gc);
        move(5,5); move(6,5);
        std::cout<<"Marquee, multi-select relative/typed/group edits, single undo, menu-closes-guide and 720x440 strip OK\n";
    }

    // Verify single-click-to-type on EVERY numeric value in top strip and main bar (units, clamping, invalid, Esc, Tab, double-click reset)
    {
        auto type_str=[&](const char* s, uint32_t end_key){
            for (const unsigned char* q=(const unsigned char*)s; *q; ++q) {
                now_s+=.03; ysfx_gfx_add_key(p,0,*q,true); ysfx_gfx_add_key(p,0,*q,false); ysfx_gfx_run(p);
            }
            if (end_key) {
                now_s+=.03; ysfx_gfx_add_key(p,0,end_key,true); ysfx_gfx_add_key(p,0,end_key,false); ysfx_gfx_run(p);
            }
        };
        auto click_type=[&](int x, int y, const char* s, uint32_t end_key=13){
            now_s+=.55;
            move(x,y); move(x,y,1); move(x,y,0);
            if (int(var("entry"))==0) return false;
            type_str(s, end_key);
            return true;
        };
        const int bcy=int(var("bar_y_top")+var("bar_h")/2);
        auto card_cx=[&](int j){ return int(arr("card_x",j)+arr("card_w",j)/2); };
        auto strip_cx=[&](int j){ return int(arr("strip_x",j)+arr("strip_w",j)/2); };
        // Ensure point 1 is selected
        const int s_cur=int(var("selected"));
        if (s_cur<0) { click(int(arr("hx",0)), int(arr("hy",0))); }
        const int ps=int(var("selected"));

        // 1. All 8 bottom-bar cards: single-click opens entry and parses plain & unit values
        if (!click_type(card_cx(0), bcy, "62%") || std::abs(ysfx_slider_get_value(p,0)-62.0)>1e-3) {
            std::cerr<<"Failure line "<<__LINE__<<" click-type Depth 62%\n"; return 1;
        }
        // A final 5 px of motion can arrive in the button-up frame.
        // Compare with holding the same endpoint for an extra frame.
        auto depth_drag=[&](bool hold, bool fine) {
            if (!click_type(card_cx(0), bcy, "80%")) return -1.0;
            now_s+=.55;
            const int x=card_cx(0);
            auto held=[&](int dx) {
                now_s+=.04;
                ysfx_gfx_update_mouse(p,fine ? ysfx_mod_shift : 0,x-dx,bcy,1,0,0);
                ysfx_gfx_run(p);
            };
            held(0); held(25);
            if (hold) held(30);
            move(x-30,bcy,0);
            return double(ysfx_slider_get_value(p,0));
        };
        for (bool fine : {false,true}) {
            const double held=depth_drag(true,fine), released=depth_drag(false,fine);
            if (held<=0 || held>=80 || std::abs(held-released)>1e-6) {
                std::cerr<<"Depth at release "<<released<<" vs held "<<held<<" fine "<<fine<<"\n"; return 1;
            }
        }
        if (!click_type(card_cx(1), bcy, "-6.5 dB") || std::abs(ysfx_slider_get_value(p,1)-(-6.5))>1e-3) {
            std::cerr<<"Failure line "<<__LINE__<<" click-type Threshold -6.5 dB\n"; return 1;
        }
        if (!click_type(card_cx(1), bcy, "off") || std::abs(ysfx_slider_get_value(p,1)-28.0)>1e-3) {
            std::cerr<<"Failure line "<<__LINE__<<" click-type Threshold off\n"; return 1;
        }
        if (!click_type(card_cx(2), bcy, "75%") || std::abs(ysfx_slider_get_value(p,2)-75.0)>1e-3) {
            std::cerr<<"Failure line "<<__LINE__<<" click-type Speed 75%\n"; return 1;
        }
        if (!click_type(card_cx(3), bcy, "12 dB") || std::abs(ysfx_slider_get_value(p,13)-12.0)>1e-3) {
            std::cerr<<"Failure line "<<__LINE__<<" click-type Max cut 12 dB\n"; return 1;
        }
        // Sharpness: "51%" and "51" -> 51% display (internal 76.5)
        if (!click_type(card_cx(4), bcy, "51%") || std::abs(ysfx_slider_get_value(p,7)-76.5)>1e-3) {
            std::cerr<<"Failure line "<<__LINE__<<" click-type Sharpness 51%: "<<ysfx_slider_get_value(p,7)<<"\n"; return 1;
        }
        // Clicking again within 200 ms AFTER Enter must open typing again (not accidental double-click reset!)
        now_s+=.18;
        move(card_cx(4), bcy); move(card_cx(4), bcy, 1); move(card_cx(4), bcy, 0);
        if (int(var("entry"))!=8) {
            std::cerr<<"Failure line "<<__LINE__<<" post-Enter click did not reopen entry: "<<var("entry")<<"\n"; return 1;
        }
        // Clicking inside entry box keeps it open; typing "99" + Esc cancels and keeps 76.5
        const int in_ex=int(var("entry_bx")+var("entry_bw")/2), in_ey=int(var("entry_by")+var("entry_bh")/2);
        move(in_ex, in_ey, 1); move(in_ex, in_ey, 0);
        if (int(var("entry"))!=8) {
            std::cerr<<"Failure line "<<__LINE__<<" click inside entry closed it\n"; return 1;
        }
        type_str("99", 27);
        if (int(var("entry"))!=0 || std::abs(ysfx_slider_get_value(p,7)-76.5)>1e-3) {
            std::cerr<<"Failure line "<<__LINE__<<" Esc cancel failed: "<<ysfx_slider_get_value(p,7)<<"\n"; return 1;
        }
        // Invalid inputs ("abc", "51xyz") keep old value 76.5
        if (!click_type(card_cx(4), bcy, "abc") || std::abs(ysfx_slider_get_value(p,7)-76.5)>1e-3) {
            std::cerr<<"Failure line "<<__LINE__<<" invalid abc mutated value: "<<ysfx_slider_get_value(p,7)<<"\n"; return 1;
        }
        if (!click_type(card_cx(4), bcy, "51xyz") || std::abs(ysfx_slider_get_value(p,7)-76.5)>1e-3) {
            std::cerr<<"Failure line "<<__LINE__<<" invalid 51xyz mutated value: "<<ysfx_slider_get_value(p,7)<<"\n"; return 1;
        }
        // Out-of-range clamps cleanly (500% -> 100% == 150.0, -20 -> 0%)
        if (!click_type(card_cx(4), bcy, "500%") || std::abs(ysfx_slider_get_value(p,7)-150.0)>1e-3) {
            std::cerr<<"Failure line "<<__LINE__<<" out-of-range 500% clamp failed: "<<ysfx_slider_get_value(p,7)<<"\n"; return 1;
        }
        if (!click_type(card_cx(4), bcy, "51") || std::abs(ysfx_slider_get_value(p,7)-76.5)>1e-3) {
            std::cerr<<"Failure line "<<__LINE__<<" plain 51 failed: "<<ysfx_slider_get_value(p,7)<<"\n"; return 1;
        }
        // Knee, Mix, Output
        if (!click_type(card_cx(5), bcy, "4.5 dB") || std::abs(ysfx_slider_get_value(p,12)-4.5)>1e-3) {
            std::cerr<<"Failure line "<<__LINE__<<" click-type Knee 4.5 dB\n"; return 1;
        }
        if (!click_type(card_cx(6), bcy, "80%") || std::abs(ysfx_slider_get_value(p,4)-80.0)>1e-3) {
            std::cerr<<"Failure line "<<__LINE__<<" click-type Mix 80%\n"; return 1;
        }
        if (!click_type(card_cx(7), bcy, "-3.5 dB") || std::abs(ysfx_slider_get_value(p,5)-(-3.5))>1e-3) {
            std::cerr<<"Failure line "<<__LINE__<<" click-type Output -3.5 dB\n"; return 1;
        }

        // 2. All numeric cells in the per-point top strip: FREQ, THRESH, Q, Steepness, SHARP, DEPTH, MAX CUT
        if (!click_type(strip_cx(0), tcy, "3k") || std::abs(ysfx_slider_get_value(p,24+4*ps)-3000.0)>1e-2) {
            std::cerr<<"Failure line "<<__LINE__<<" strip FREQ 3k: "<<ysfx_slider_get_value(p,24+4*ps)<<"\n"; return 1;
        }
        if (!click_type(strip_cx(0), tcy, "3.2 kHz") || std::abs(ysfx_slider_get_value(p,24+4*ps)-3200.0)>1e-2) {
            std::cerr<<"Failure line "<<__LINE__<<" strip FREQ 3.2 kHz: "<<ysfx_slider_get_value(p,24+4*ps)<<"\n"; return 1;
        }
        if (!click_type(strip_cx(0), tcy, "A4") || std::abs(ysfx_slider_get_value(p,24+4*ps)-440.0)>1e-2) {
            std::cerr<<"Failure line "<<__LINE__<<" strip FREQ A4: "<<ysfx_slider_get_value(p,24+4*ps)<<"\n"; return 1;
        }
        if (!click_type(strip_cx(1), tcy, "-20") || std::abs(ysfx_slider_get_value(p,25+4*ps)-(-20.0))>1e-3) {
            std::cerr<<"Failure line "<<__LINE__<<" strip THRESH -20: "<<ysfx_slider_get_value(p,25+4*ps)<<"\n"; return 1;
        }
        // Threshold goes on below -36 dB: typed, dragged on the graph, undone, saved and opened again.
        {
            const int undo=int(var("undo_x")+var("undo_w")/2);
            auto thr=[&](){ return ysfx_slider_get_value(p,25+4*ps)-arr("pt_thr_ext",ps); };
            auto is=[&](const char* what,double v){ if (std::abs(thr()-v)<.01) return true; std::cerr<<"Threshold below -36: "<<what<<" gives "<<thr()<<", not "<<v<<"\n"; return false; };
            bool ok=click_type(strip_cx(1), tcy, "-60") && is("-60 typed",-60);
            click(undo,ty); ok=ok && is("undo",-20);
            ok=ok && click_type(strip_cx(1), tcy, "-47.5") && is("-47.5 typed",-47.5);
            auto* st=ysfx_save_state(p); click_type(strip_cx(1), tcy, "-10"); ok=ok && is("-10 typed",-10);
            ysfx_load_state(p,st); ysfx_state_free(st); move(5,5); move(6,5); ok=ok && is("opened again",-47.5);
            click_type(strip_cx(1), tcy, "-36"); move(5,5); move(6,5);
            const int hx=int(arr("hx",ps)), hy=int(arr("hy",ps)), end=int(var("bottom"))-10;
            now_s+=.55; move(hx,hy); move(hx,hy,1); for (int i=1;i<=20;++i) move(hx,hy+(end-hy)*i/20,1); move(hx,end); move(5,5);
            if (thr()>-50) { std::cerr<<"Threshold below -36: a drag to the bottom gives "<<thr()<<"\n"; ok=false; }
            click(undo,ty); ok=ok && is("undo of the drag",-36);
            if (!ok || !click_type(strip_cx(1), tcy, "-20")) { std::cerr<<"Failure line "<<__LINE__<<" Threshold below -36 dB\n"; return 1; }
            std::cout<<"Threshold down to -60 dB: typed, dragged, undo, saved OK\n";
        }
        if (!click_type(strip_cx(2), tcy, "4.5") || std::abs(ysfx_slider_get_value(p,26+4*ps)-4.5)>1e-3) {
            std::cerr<<"Failure line "<<__LINE__<<" strip Q 4.5: "<<ysfx_slider_get_value(p,26+4*ps)<<"\n"; return 1;
        }
        // Listens to lives in the point's right-click menu: entries 18-22.
        {
            const int px=int(arr("hx",ps)), py=int(arr("hy",ps));
            auto listens=[&](int item){
                menu_item=item; now_s+=.55; move(px,py); move(px,py,ysfx_button_right); move(px,py,0); menu_item=0;
                return double(ysfx_slider_get_value(p,218+ps));
            };
            for (auto [item,oct] : {std::pair{20,1.0},{21,2.0},{22,3.0},{19,0.0}})
                if (std::abs(listens(item)-oct)>1e-3) { std::cerr<<"Failure line "<<__LINE__<<" Listens to menu "<<item<<": "<<ysfx_slider_get_value(p,218+ps)<<"\n"; return 1; }
            for (auto [text,oct] : {std::pair{"2.5 oct",2.5},{"off",0.0}}) {
                listens(18);
                if (int(var("entry"))!=219+ps) { std::cerr<<"Failure line "<<__LINE__<<" Listens to typing did not open: "<<var("entry")<<"\n"; return 1; }
                type_str(text,13);
                if (std::abs(ysfx_slider_get_value(p,218+ps)-oct)>1e-3) { std::cerr<<"Failure line "<<__LINE__<<" Listens to typed "<<text<<": "<<ysfx_slider_get_value(p,218+ps)<<"\n"; return 1; }
            }
        }
        // A new shelf starts at 12 dB/oct, and the bell made from it keeps that number.
        {
            const double before=ysfx_slider_get_value(p,186+ps);
            const int undo=int(var("undo_x")+var("undo_w")/2);
            auto val=[&](){ return double(ysfx_slider_get_value(p,186+ps)); };
            auto put=[&](double v){ ysfx_slider_set_value(p,186+ps,v); move(5,5); move(6,5); };
            auto pick=[&](int item,int x,int y){ menu_item=item; now_s+=.55; move(x,y); move(x,y,ysfx_button_right); move(x,y,0); menu_item=0; move(5,5); };
            auto want=[&](const char* what,double v){ if (std::abs(val()-v)<1e-9) return true; std::cerr<<"Shelf start: "<<what<<" gives "<<val()<<", not "<<v<<"\n"; return false; };
            const double at12=.422+1e-6*(181*100+12), at24=.422+1e-6*(181*100+36), new12=.463+1e-6*(181*100+12), new24=.463+1e-6*(181*100+36), steep=.02+.001*301;
            bool ok=true;
            for (int sh : {1,2}) {
                put(0); click(shapeX(sh),tcy); ok=ok&&want("bell to shelf",sh+new12);
                click(undo,ty); ok=ok&&want("undo",0);
                click(shapeX(sh),tcy); click(shapeX(3-sh),tcy); ok=ok&&want("other shelf",3-sh+new12);
                click(shapeX(0),tcy); ok=ok&&want("back to a bell",at12);
                click(shapeX(sh),tcy); pick(3,strip_cx(12),cellY(12)); click(shapeX(0),tcy); ok=ok&&want("12 by hand on a shelf, then a bell",at12);
                click(shapeX(sh),tcy); click(shapeX(0),tcy); ok=ok&&want("12 by hand on a bell",at12);
                put(at24); click(shapeX(sh),tcy); ok=ok&&want("24 on a bell",sh+new24); click(shapeX(0),tcy); ok=ok&&want("24 back",at24);
                put(steep); click(shapeX(sh),tcy); ok=ok&&want("steep bell",sh+new24);
                // Double-click gives a shelf 12 dB/oct again
                put(sh+new24); pick(2,strip_cx(12),cellY(12)); ok=ok&&want("6 from the list",sh+.463+1e-6*(181*100));
                // The same two slopes in the point menu
                { const int hx=int(arr("hx",ps)), hy=int(arr("hy",ps)); pick(16,hx,hy); ok=ok&&want("24 from the point menu",sh+new24); pick(15,hx,hy); ok=ok&&want("12 from the point menu",sh+new12); }
            }
            if (!ok) { std::cerr<<"Failure line "<<__LINE__<<" new shelf Steepness\n"; return 1; }
            put(before);
            std::cout<<"New shelves start at 12 dB/oct OK\n";
        }
        // A right-click on Steepness opens its list. Q and Steepness are two sliders: a drag on one leaves the other alone.
        {
            const double before=ysfx_slider_get_value(p,186+ps);
            const int sx=strip_cx(12), sy=cellY(12);
            const std::pair<int,double> list[]={{2,6},{3,12},{4,24},{5,48},{6,96}};
            for (auto [item,slope] : list) {
                menu_item=item; now_s+=.55; move(sx,sy); move(sx,sy,ysfx_button_right); move(sx,sy,0); menu_item=0;
                const double v=ysfx_slider_get_value(p,186+ps), a=std::abs(v-std::round(v));
                const double read=(int(std::lround((a-(a>.4629?.463:.422))*1e6))%181)*.5+6;
                if (a<.42 || std::abs(read-slope)>1e-9) { std::cerr<<"Failure line "<<__LINE__<<" Steepness list "<<item<<" stored "<<v<<" reads "<<read<<"\n"; return 1; }
            }
            for (int shape : {0,1,2}) {
                click(shapeX(shape),tcy); menu_item=3; now_s+=.55; move(sx,sy); move(sx,sy,ysfx_button_right); move(sx,sy,0); menu_item=0;
                const auto q=[&]{ return double(ysfx_slider_get_value(p,26+4*ps)); }; const auto code=[&]{ return double(ysfx_slider_get_value(p,186+ps)); };
                const double q0=q(), c0=code();
                now_s+=.55; move(sx,sy); move(sx,sy,1); move(sx+24,sy,1); move(sx+24,sy,0);
                const double c1=code(), q1=q();
                now_s+=.55; move(strip_cx(2),tcy); move(strip_cx(2),tcy,1); move(strip_cx(2)+24,tcy,1); move(strip_cx(2)+24,tcy,0);
                if (c1==c0 || q1!=q0 || q()==q1 || code()!=c1) { std::cerr<<"Failure line "<<__LINE__<<" Q and Steepness on shape "<<shape<<": code "<<c0<<" "<<c1<<" "<<code()<<", Q "<<q0<<" "<<q1<<" "<<q()<<"\n"; return 1; }
                ysfx_slider_set_value(p,26+4*ps,q0);
            }
            ysfx_slider_set_value(p,186+ps,before); move(5,5);
        }
        if (!click_type(strip_cx(4), tcy, "51%")) {
            std::cerr<<"Failure line "<<__LINE__<<" strip SHARP 51% open failed\n"; return 1;
        }
        {
            const double sv=ysfx_slider_get_value(p,186+ps), sa=std::abs(sv-std::round(sv));
            const double sp_raw=sa<.01?0.0:double((int(std::lround((sa-.02)/.001))%201)-100);
            if (std::abs((sp_raw+100.0)*0.5 - 51.0) > 1e-3) {
                std::cerr<<"Failure line "<<__LINE__<<" strip SHARP 51%: "<<(sp_raw+100.0)*0.5<<"\n"; return 1;
            }
        }
        // A half-dB edit must retain Sharpness and the rounded shape, even
        // though its stored increment is smaller than the usual EEL epsilon.
        const double base=std::round(ysfx_slider_get_value(p,186+ps));
        for(auto v:{std::pair{"48.5",85},std::pair{"49",86},std::pair{"100",180},std::pair{"3",0}}) {
            const double tag=.422+1e-6*(181*102+v.second);
            if(!click_type(strip_cx(12), cellY(12), v.first) ||
               std::abs(ysfx_slider_get_value(p,186+ps)-(base+(base==8?-tag:tag)))>5e-7) {
                std::cerr<<"Steepness edit failed "<<v.first<<"\n"; return 1;
            }
        }
        if (!click_type(strip_cx(5), tcy, "135%") || std::abs(ysfx_slider_get_value(p,153+ps)-135.0)>1e-3) {
            std::cerr<<"Failure line "<<__LINE__<<" strip DEPTH 135%: "<<ysfx_slider_get_value(p,153+ps)<<"\n"; return 1;
        }
        if (!click_type(strip_cx(6), tcy, "3.5 dB") || std::abs(arr("pt_max_cut",ps)-3.5)>1e-3) {
            std::cerr<<"Failure line "<<__LINE__<<" strip MAX CUT 3.5 dB: "<<arr("pt_max_cut",ps)<<"\n"; return 1;
        }
        if (!click_type(strip_cx(6), tcy, "50") || std::abs(arr("pt_max_cut",ps)-24.0)>1e-3) {
            std::cerr<<"Failure line "<<__LINE__<<" strip MAX CUT clamp 50->24: "<<arr("pt_max_cut",ps)<<"\n"; return 1;
        }
        if (!click_type(strip_cx(6), tcy, "0") || std::abs(arr("pt_max_cut",ps)-0.0)>1e-3) {
            std::cerr<<"Failure line "<<__LINE__<<" strip MAX CUT 0: "<<arr("pt_max_cut",ps)<<"\n"; return 1;
        }
        if (!click_type(strip_cx(6), tcy, "off") || arr("pt_max_cut",ps)<=24.05) {
            std::cerr<<"Failure line "<<__LINE__<<" strip MAX CUT off: "<<arr("pt_max_cut",ps)<<"\n"; return 1;
        }
        // Tab steps FREQ -> THRESH -> Q cleanly
        if (!click_type(strip_cx(0), tcy, "1.5 kHz", 9)) {
            std::cerr<<"Failure line "<<__LINE__<<" strip Tab from FREQ failed\n"; return 1;
        }
        if (std::abs(ysfx_slider_get_value(p,24+4*ps)-1500.0)>1e-2 || int(var("entry"))!=26+4*ps) {
            std::cerr<<"Failure line "<<__LINE__<<" strip Tab did not advance to THRESH: entry="<<var("entry")<<"\n"; return 1;
        }
        type_str("-9", 13);
        if (std::abs(ysfx_slider_get_value(p,25+4*ps)-(-9.0))>1e-3 || int(var("entry"))!=0) {
            std::cerr<<"Failure line "<<__LINE__<<" strip Tab THRESH commit failed\n"; return 1;
        }
        // Double-click still resets cleanly and leaves entry == 0
        now_s+=.55; move(card_cx(4), bcy, 1); move(card_cx(4), bcy, 0);
        now_s+=.12; move(card_cx(4)+2, bcy+1, 1); move(card_cx(4)+2, bcy+1, 0);
        if (int(var("entry"))!=0 || std::abs(ysfx_slider_get_value(p,7)-50.0)>1e-3) {
            std::cerr<<"Failure line "<<__LINE__<<" double-click after click-type failed entry="<<var("entry")<<" v="<<ysfx_slider_get_value(p,7)<<"\n"; return 1;
        }
        std::cout<<"Click-to-type across all strip cells & main bar cards (units, clamping, invalid, Esc, Tab, reset) OK\n";
    }

    // Verify smooth display fade after transport stop (and Freeze holds across stop)
    {
        ysfx_slider_set_value(p,0,60); // Depth 60%
        ysfx_slider_set_value(p,1,0);  // Threshold 0 dB
        // Heron cuts at the points, and the curve shows what is heard: put a bell on the tone.
        ysfx_slider_set_value(p,23,1); ysfx_slider_set_value(p,24,1000); ysfx_slider_set_value(p,25,0); ysfx_slider_set_value(p,26,1);
        ysfx_time_info_t playing_t{120,1,0,0,{4,4}};
        ysfx_set_time_info(p,&playing_t);
        std::vector<double> chL(512), chR(512);
        double* chs[2]={chL.data(), chR.data()};
        auto feed=[&](double secs, bool sig){
            long blocks=std::max(1L,long(secs*48000/512));
            for (long b=0;b<blocks;++b) {
                for (int i=0;i<512;++i) {
                    const double t=(b*512+i)/48000.0;
                    const double s=sig ? (0.35*std::sin(2*M_PI*1000*t)+0.25*std::sin(2*M_PI*3200*t)) : 0.0;
                    chL[i]=chR[i]=s;
                }
                ysfx_process_double(p,chs,chs,2,2,512);
                now_s+=512.0/48000.0;
                if ((b%4)==0) { ysfx_gfx_update_mouse(p,0,-1,-1,0,0,0); ysfx_gfx_run(p); }
            }
        };
        auto max_arr=[&](const char* n){ double m=-1e9; for(int i=0;i<240;++i) m=std::max(m,arr(n,i)); return m; };
        auto min_arr=[&](const char* n){ double m=1e9;  for(int i=0;i<240;++i) m=std::min(m,arr(n,i)); return m; };
        feed(0.5, true);
        const double b0=max_arr("bars"), p0=max_arr("peaks"), c0=min_arr("cuts"), cp0=min_arr("cut_peaks"), h0=var("held_cut");
        if (b0<-40 || p0<-40 || c0>-1.0 || cp0>-1.0 || h0>-1.0) {
            std::cerr<<"Failure line "<<__LINE__<<" meter active "<<b0<<" "<<p0<<" "<<c0<<" "<<cp0<<" "<<h0<<"\n"; return 1;
        }
        ysfx_set_time_info(p,&stopped);
        // Mid-fade (~0.28 s): smoothly decaying, neither frozen nor snapped instantly
        for (int f=0;f<7;++f) { now_s+=.04; ysfx_gfx_update_mouse(p,0,-1,-1,0,0,0); ysfx_gfx_run(p); }
        const double bm=max_arr("bars"), cm=min_arr("cuts"), hm=var("held_cut");
        if (!(bm<b0-8.0 && bm>-84.0 && cm>c0*0.7 && cm<0.0 && hm>h0*0.85 && hm<0.0)) {
            std::cerr<<"Failure line "<<__LINE__<<" mid-fade "<<bm<<"/"<<b0<<" "<<cm<<"/"<<c0<<" "<<hm<<"/"<<h0<<"\n"; return 1;
        }
        // Full settle (~1.2 s more): completely empty
        for (int f=0;f<32;++f) { now_s+=.04; ysfx_gfx_update_mouse(p,0,-1,-1,0,0,0); ysfx_gfx_run(p); }
        const double b1=max_arr("bars"), p1=max_arr("peaks"), c1=min_arr("cuts"), cp1=min_arr("cut_peaks"), h1=var("held_cut");
        if (b1>-83.99 || p1>-119.9 || c1<-1e-6 || cp1<-1e-6 || h1<-1e-6 || var("meter_fading")!=0) {
            std::cerr<<"Failure line "<<__LINE__<<" settled "<<b1<<" "<<p1<<" "<<c1<<" "<<cp1<<" "<<h1<<" f="<<var("meter_fading")<<"\n"; return 1;
        }
        // Freeze preserves display across stop
        ysfx_set_time_info(p,&playing_t);
        feed(0.4, true);
        *ysfx_find_var(p,"freeze")=1;
        ysfx_set_time_info(p,&stopped);
        for (int f=0;f<35;++f) { now_s+=.04; ysfx_gfx_update_mouse(p,0,-1,-1,0,0,0); ysfx_gfx_run(p); }
        if (max_arr("bars")<-40 || min_arr("cuts")>-1.0) {
            std::cerr<<"Failure line "<<__LINE__<<" freeze across stop\n"; return 1;
        }
        // Double-click on a held peak adds a point there, also right after a drag. The peak line is still on screen here.
        {
            int k=1; for (int i=1;i<239;++i) if (arr("peaks",i)>arr("peaks",k)) k=i;
            const int px=int(arr("band_x",k)); int py=-1;
            for (int y=int(var("top"))+4;y<int(var("bottom")) && py<0;++y) { move(px,y); if (var("grab")>=0) py=y+3; }
            auto points=[&](){ int n=0; for (int i=0;i<32;++i) n+=ysfx_slider_get_value(p,23+4*i)>.5; return n; };
            const int sx=int(arr("card_x",0)+arr("card_w",0)/2); const double depth=ysfx_slider_get_value(p,0);
            now_s+=.55; move(sx,bcy,1); move(sx+20,bcy,1); move(sx+20,bcy,0);
            const int before=points();
            now_s+=.55; move(px,py); move(px,py,1); move(px,py,0); now_s+=.12; move(px,py,1); move(px,py,0);
            if (py<0 || ysfx_slider_get_value(p,0)==depth || points()!=before+1) {
                std::cerr<<"Failure line "<<__LINE__<<" double-click on a held peak after a drag: y "<<py<<", points "<<before<<" to "<<points()<<"\n"; return 1;
            }
            std::cout<<"Double-click on a held peak after a drag adds a point OK\n";
        }
        std::cout<<"Display fade after stop and freeze hold OK\n";
    }

    // v1 checks: 3-type menu (Heron/Canopy/Swallow) and Knee range 0..24 dB
    {
        if (int(var("ft_cur_ui"))!=0) { std::cerr<<"Failure line "<<__LINE__<<" default ft_cur_ui="<<var("ft_cur_ui")<<"\n"; return 1; }
        ysfx_slider_set_value(p,ysfx_slider_exists(p,282)?282:250,1); ysfx_gfx_run(p);
        if (int(var("ft_cur_ui"))!=4) { std::cerr<<"Failure line "<<__LINE__<<" Canopy ft_cur_ui="<<var("ft_cur_ui")<<"\n"; return 1; }
        ysfx_slider_set_value(p,ysfx_slider_exists(p,282)?282:250,2); ysfx_gfx_run(p);
        if (int(var("ft_cur_ui"))!=7) { std::cerr<<"Failure line "<<__LINE__<<" Swallow ft_cur_ui="<<var("ft_cur_ui")<<"\n"; return 1; }
        ysfx_slider_set_value(p,ysfx_slider_exists(p,282)?282:250,0); ysfx_gfx_run(p);
        if (int(var("ft_cur_ui"))!=0) { std::cerr<<"Failure line "<<__LINE__<<" Heron restore ft_cur_ui="<<var("ft_cur_ui")<<"\n"; return 1; }
        ysfx_slider_range_t kr{}; ysfx_slider_get_range(p,12,&kr);
        if (kr.min!=0 || kr.max!=24 || std::abs(kr.def-6.0)>1e-6) {
            std::cerr<<"Failure line "<<__LINE__<<" Knee range "<<kr.min<<".."<<kr.max<<" def="<<kr.def<<"\n"; return 1;
        }
        if (ysfx_slider_get_enum_size(p,ysfx_slider_exists(p,282)?282:250)!=3) {
            std::cerr<<"Failure line "<<__LINE__<<" Filter type enum count="<<ysfx_slider_get_enum_size(p,ysfx_slider_exists(p,282)?282:250)<<"\n"; return 1;
        }
        std::cout<<"v1 defaults (Heron, Tilt 50% in Advanced, Knee 6 dB 0..24, 3-type menu Heron/Canopy/Swallow) OK\n";
    }
    // A deep point follows the hand up, and the arrows do not offer an edit the host has taken back
    {
        *ysfx_find_var(p,"freeze")=0;
        const float low[][2]={{1,-10},{23,1},{24,1000},{25,-34},{26,1.5f},{186,0},{27,0},{31,0},{35,0},{152,0}};
        for (auto& v:low) ysfx_slider_set_value(p,uint32_t(v[0]),v[1]);
        for (int f=0;f<30;++f) move(5,5);
        const int x=int(arr("hx",0)+.5), y=int(arr("hy",0)+.5);
        const double before=ysfx_slider_get_value(p,25), lo=var("guard_lo");
        now_s+=.55; move(x,y); move(x,y,1);
        double away=0;
        for (int d=5;d<=60;d+=5) { move(x,y-d,1); move(x,y-d,1); away=std::max(away,std::abs(arr("hy",0)-(y-d))); }
        const double after=ysfx_slider_get_value(p,25);
        move(x,y-60);
        for (int f=0;f<40;++f) move(5,5);
        if (lo>-40 || away>3 || after<before+3 || std::abs(var("guard_lo")-std::min(-30.0,-10+after-6))>.5) {
            std::cerr<<"Failure line "<<__LINE__<<" point left the hand by "<<away<<" px, "<<before<<" to "<<after<<" dB, scale "<<lo<<" to "<<var("guard_lo")<<"\n"; return 1;
        }
        const double head=var("head");
        ysfx_slider_set_value(p,24,ysfx_real(1000)); ysfx_slider_set_value(p,25,ysfx_real(before));
        move(5,5); move(5,5);
        if (head<1 || var("head")!=head-1 || var("end_hist")!=head-1) {
            std::cerr<<"Failure line "<<__LINE__<<" after the host took the drag back, undo steps "<<head<<" to "<<var("head")<<", redo to "<<var("end_hist")<<"\n"; return 1;
        }
        // A plain change from the host, like automation, keeps the list. So do on and off by hand.
        const int dx=int(var("del_x")+var("del_w")/2);
        click(dx,ty); click(dx,ty);
        const double steps=var("head");
        ysfx_slider_set_value(p,0,ysfx_real(61)); move(5,5); move(5,5);
        if (steps<2 || var("head")!=steps) { std::cerr<<"Failure line "<<__LINE__<<" undo steps "<<steps<<" to "<<var("head")<<"\n"; return 1; }
        std::cout<<"Deep point follows the hand, arrows follow the host's undo OK\n";
    }
    // The hand still moves when the button goes up: the last position counts. A flick between two pictures counts too.
    {
        const float one[][2]={{1,22},{23,1},{24,1000},{25,-10},{26,1.5f},{27,0},{31,0},{35,0},{152,0}};
        auto start=[&](){ for (auto& v:one) ysfx_slider_set_value(p,uint32_t(v[0]),v[1]); ysfx_slider_set_value(p,0,50); for (int f=0;f<30;++f) move(5,5); };
        start(); click(int(arr("hx",0)+.5),int(arr("hy",0)+.5)); move(5,5);
        for (int what=0;what<3;++what) for (int flick=0;flick<2;++flick) {
            start();
            const int x=what==0?int(arr("hx",0)+.5):what==1?int(var("pt_lst_x")+var("pt_lst_w")/2):int(arr("card_x",0)+arr("card_w",0)/2);
            const int y=what==0?int(arr("hy",0)+.5):what==1?int(var("pt_lst_y")+var("pt_lst_h")/2):int(var("bar_y_top"))+40;
            const int id=what==2?0:24;
            now_s+=.55; move(x,y); move(x,y,1);
            if (!flick) move(x+25,y,1);
            move(x+50,y);
            const double got=ysfx_slider_get_value(p,id), solo=var("solo_slot");
            start(); now_s+=.55; move(x,y); move(x,y,1); move(x+25,y,1); move(x+50,y,1); move(x+50,y,1); move(x+50,y);
            const double rested=ysfx_slider_get_value(p,id);
            if (std::abs(got-rested)>1e-3 || rested==(what==2?50:1000) || (what==1 && solo>=0)) {
                std::cerr<<"Failure line "<<__LINE__<<" released while moving, "<<(what==0?"point":what==1?"headphones":"slider")<<(flick?" flick":"")<<": "<<got<<" instead of "<<rested<<", Listen "<<solo<<"\n"; return 1;
            }
        }
        std::cout<<"Release while moving and flick: point, headphones, slider OK\n";
    }
    // A point from a project before 1.6 keeps its plain shapes until a shelf is picked for it here. The other points stay as they were.
    {
        const float two[][2]={{23,1},{24,1000},{25,-10},{27,1},{28,4000},{29,-10},{31,0},{35,0},{152,0},{186,0},{187,0}};
        for (auto& v:two) ysfx_slider_set_value(p,uint32_t(v[0]),v[1]);
        const double all=4294967295.0;
        *ysfx_find_var(p,"old_shapes")=all;
        for (int f=0;f<30;++f) move(5,5);
        click(int(arr("hx",0)+.5),int(arr("hy",0)+.5)); move(5,5);
        ysfx_slider_set_value(p,186,ysfx_real(1.47f)); move(5,5); move(5,5);
        const double kept=var("old_shapes");
        ysfx_slider_set_value(p,186,0); move(5,5); move(5,5);
        now_s+=1; click(int(arr("strip_x",7)+2+1.5*var("shape_w")),int(var("chip_y")+var("chip_h")/2)); move(5,5);
        const double shape=ysfx_slider_get_value(p,186);
        if (kept!=all || shape<1.463 || shape>1.4995 || var("old_shapes")!=all-1) {
            std::cerr<<"Failure line "<<__LINE__<<" shape "<<shape<<", marks "<<kept<<" to "<<var("old_shapes")<<"\n"; return 1;
        }
        // Undo, redo and the A/B banks carry the mark with the shape.
        const auto mark=[&](int x,double want,const char* what){ now_s+=1; click(x,ty); move(5,5); move(5,5); const double s=ysfx_slider_get_value(p,186), m=var("old_shapes");
            if (m!=want || (s>1.4)!=(want==all-1)) { std::cerr<<"after "<<what<<": shape "<<s<<", marks "<<m<<" instead of "<<want<<"\n"; return false; } return true; };
        const int undo=int(var("undo_x")+var("undo_w")/2), redo=int(var("redo_x")+var("undo_w")/2), copy=int(var("copy_x")+var("copy_w")/2);
        const double on_b=var("bank_b"); const int here=int(var("ab_x")+var("ab_w")*(on_b?.75:.25)), other=int(var("ab_x")+var("ab_w")*(on_b?.25:.75));
        if (!mark(undo,all,"undo") || !mark(redo,all-1,"redo") || !mark(copy,all-1,"Copy to the other bank") || !mark(undo,all,"a second undo") || !mark(other,all-1,"the other bank") || !mark(here,all,"the first bank")) { std::cerr<<"Failure line "<<__LINE__<<"\n"; return 1; }
        *ysfx_find_var(p,"old_shapes")=0;
        std::cout<<"Old points keep plain shapes until a shelf is picked OK\n";
    }
    // Every slider of the strip follows the mouse: the value moves by the same part of the track as the pointer.
    {
        bool good=true;
        for (auto [w,h] : {std::pair{1120,680},{720,440},{2240,1360}}) {
            std::vector<uint8_t> px(size_t(w)*h*4);
            gc.pixels=px.data(); gc.pixel_width=w; gc.pixel_height=h; ysfx_gfx_setup(p,&gc);
            for (int shape : {0,1,2}) {
                for (int i=0;i<32;++i) ysfx_slider_set_value(p,23+4*i,i==0);
                ysfx_slider_set_value(p,24,1000); ysfx_slider_set_value(p,25,0); ysfx_slider_set_value(p,26,1);
                ysfx_slider_set_value(p,186,shape ? shape+.463+1e-6*(181*100+36) : 0); ysfx_slider_set_value(p,153,100);
                *ysfx_find_var(p,"sel_count")=0; *ysfx_find_var(p,"selected")=-1; now_s+=1; move(5,5); move(6,5);
                click(int(arr("hx",0)),int(arr("hy",0))); now_s+=1; move(5,5); move(6,5);
                if (int(var("selected"))!=0) { std::cerr<<"Failure line "<<__LINE__<<" no point selected at "<<w<<"\n"; return 1; }
                const int y=int(var("tray_y")+var("tray_h")/2);
                const auto part=[&](int cell) {   // where the knob stands, 0 to 1
                    if (cell==3) return ysfx_slider_exists(p,283) ? ysfx_slider_get_value(p,283)*.01 : arr("pt_edge",0);
                    if (cell==4) { const double v=ysfx_slider_get_value(p,186), a=v-shape; const int code=int(std::lround(shape ? (a-.463)*1e6 : (a-.02)*1e3)); return a<.01 ? .5 : (shape ? code/181 : code%201)/200.; }
                    if (cell==5) return ysfx_slider_get_value(p,153)/200.;
                    const double v=ysfx_slider_exists(p,282) ? ysfx_slider_get_value(p,250) : arr("pt_max_cut",0);
                    return v>24.05 ? 0. : .03+.97*std::pow(std::clamp((v-.5)/23.5,0.,1.),1/1.5); };
                for (int cell=shape?3:4; cell<=6; ++cell) {
                    const double pad=var("sl_pad"), mark=cell==3 && !var("strip_stack") ? std::floor(3*var("k")+.5) : 0;
                    const double x0=arr("strip_x",cell)+pad+mark, track=arr("strip_w",cell)-2*pad-mark;
                    for (double to : {.75,.30,.90}) {
                        const double from=part(cell); const int a=int(std::lround(x0+from*track)), b=int(std::lround(x0+to*track));
                        now_s+=1; move(a,y); move(a,y,1); move((a+b)/2,y,1); move(b,y,1); move(b,y); now_s+=1; move(5,5);
                        const double off=std::abs(x0+part(cell)*track-b);   // pixels between the knob and the mouse
                        if (off>2+track/200) { std::cerr<<"slider "<<cell<<" shape "<<shape<<" window "<<w<<": the mouse goes to "<<to<<", the knob to "<<part(cell)<<" ("<<off<<" px apart)\n"; good=false; }
                    }
                }
            }
        }
        gc.pixels=pixels.data(); gc.pixel_width=1120; gc.pixel_height=680; ysfx_gfx_setup(p,&gc); move(5,5); move(6,5);
        {   // An older Dynamic Shelf without its own Max cut shows 3 dB. The drag starts there, not at Off.
            const int mc=int(arr("strip_x",6)+arr("strip_w",6)/2), my=int(var("tray_y")+var("tray_h")/2); now_s+=1;   // Alt+click: Off
            ysfx_gfx_update_mouse(p,ysfx_mod_alt,mc,my,1,0,0); ysfx_gfx_run(p); ysfx_gfx_update_mouse(p,ysfx_mod_alt,mc,my,0,0,0); ysfx_gfx_run(p);
            ysfx_slider_set_value(p,186,1.46);
            now_s+=1; move(5,5); move(6,5);
            const double pad=var("sl_pad"), track=arr("strip_w",6)-2*pad, x0=arr("strip_x",6)+pad, shown=.03+.97*std::pow(2.5/23.5,1/1.5);
            const int y=int(var("tray_y")+var("tray_h")/2), a=int(std::lround(x0+shown*track)), b=a+int(track*.3);
            now_s+=1; move(a,y); move(a,y,1); move(b,y,1); move(b,int(var("bar_y_top")+var("bar_h")/2),1); move(b,y);
            const double v=ysfx_slider_exists(p,282) ? ysfx_slider_get_value(p,250) : arr("pt_max_cut",0), at=x0+(.03+.97*std::pow(std::clamp((v-.5)/23.5,0.,1.),1/1.5))*track;
            if (std::abs(at-b)>2) { std::cerr<<"Max cut of an old Dynamic Shelf: the knob is "<<std::abs(at-b)<<" px from the mouse\n"; good=false; }
        }
        if (!good) { std::cerr<<"Failure line "<<__LINE__<<" a slider does not follow the mouse\n"; return 1; }
        std::cout<<"Edge, Sharp, Depth and Max cut follow the mouse at three window sizes OK\n";
    }
    // The main bar and Advanced: the same promise.
    {
        struct Range { int id; double low,high; bool octaves; };
        const std::vector<Range> ranges={{1,0,100},{2,-12,28},{3,0,100},{14,0,24},{8,0,150},{13,0,24},{5,0,100},{6,-12,12},
            {7,0,100},{4,0,100},{9,.1,1000,true},{10,1,5000,true},{11,0,100},{12,0,100},{186,0,40},{15,0,100},{16,-100,100},{19,100,5000,true},{20,20,4000,true}};
        bool good=true; const double was=var("more");
        for (auto [w,h] : {std::pair{1120,680},{720,440},{2240,1360}}) {
            std::vector<uint8_t> px(size_t(w)*h*4);
            gc.pixels=px.data(); gc.pixel_width=w; gc.pixel_height=h; ysfx_gfx_setup(p,&gc);
            *ysfx_find_var(p,"more")=1; now_s+=1; for (int f=0;f<3;++f) move(5,5);
            std::set<int> done;
            for (int i=0;i<21;++i) {
                const bool bar=i<8; const int id=bar ? std::vector<int>{1,2,3,14,8,13,5,6}[i] : int(arr("more_id_arr",i-8));
                if (id==17 || id==18) continue;
                const auto r=*std::find_if(ranges.begin(),ranges.end(),[&](const Range& x){ return x.id==id; }); done.insert(id);
                const double k=var("k"), x0=bar ? arr("card_x",i)+std::floor(12*k) : arr("more_x",i-8), track=bar ? arr("card_w",i)-std::floor(24*k) : arr("more_w",i-8);
                const int y=int(bar ? var("bar_y_top")+var("bar_h")/2 : arr("more_y",i-8)+var("m_row_h")/2);
                const auto part=[&]{ const double v=ysfx_slider_get_value(p,id-1); return r.octaves ? std::log(v/r.low)/std::log(r.high/r.low) : (v-r.low)/(r.high-r.low); };
                for (double to : {.75,.35,.90}) {
                    const int a=int(std::lround(x0+.5*track)), b=int(std::lround(a+(to-part())*track));   // pressed anywhere: the drag is relative
                    if (std::abs(b-a)<8) continue;   // that is a click, it opens typing
                    now_s+=1; move(a,y); move(a,y,1); move((a+b)/2,y,1); move(b,y,1); move(b,y); now_s+=1; move(5,5);
                    const double off=std::abs(part()-to)*track;
                    if (off>2+track/200) { std::cerr<<"slider "<<id<<(bar?" main bar":" Advanced")<<" window "<<w<<": dragged to "<<to<<", it stands at "<<part()<<" ("<<off<<" px apart)\n"; good=false; }
                }
            }
            if (done.size()!=ranges.size()) { std::cerr<<"Failure line "<<__LINE__<<" "<<done.size()<<" sliders dragged\n"; return 1; }
        }
        *ysfx_find_var(p,"more")=was; gc.pixels=pixels.data(); gc.pixel_width=1120; gc.pixel_height=680; ysfx_gfx_setup(p,&gc); move(5,5); move(6,5);
        if (!good) { std::cerr<<"Failure line "<<__LINE__<<" a slider does not follow the mouse\n"; return 1; }
        std::cout<<"19 sliders of the main bar and Advanced follow the mouse at three window sizes OK\n";
    }
    // Undo, Redo and both banks keep the Filter type too, and a saved project keeps it in the other bank.
    {
        auto* start=ysfx_save_state(p);
        const int ft=ysfx_slider_exists(p,282)?282:250;
        auto filter=[&](){ return int(std::lround(ysfx_slider_get_value(p,ft))); };
        auto at=[&](const char* x,const char* w,double part){ click(int(var(x)+part*var(w)),ty); };
        auto pick=[&](int item){ menu_item=item; at("ft_x","ft_w",.5); menu_item=0; move(5,5); };
        auto want=[&](const char* what,int v){ if (filter()==v) return true; std::cerr<<"Filter type: "<<what<<" gives "<<filter()<<", not "<<v<<"\n"; return false; };
        at("ab_x","ab_w",.25); pick(1);
        bool ok=want("Heron from the menu",0);
        pick(3); ok=ok&&want("Swallow from the menu",2);
        at("undo_x","undo_w",.5); ok=ok&&want("undo",0);
        at("redo_x","undo_w",.5); ok=ok&&want("redo",2);
        at("copy_x","copy_w",.5); pick(2);
        at("ab_x","ab_w",.75); ok=ok&&want("bank B",2);
        at("ab_x","ab_w",.25); ok=ok&&want("bank A",1);
        auto* saved=ysfx_save_state(p);
        at("ab_x","ab_w",.75); pick(1); at("ab_x","ab_w",.25);
        now_s+=1; ysfx_load_state(p,saved); ysfx_state_free(saved); move(5,5); move(6,5);
        ok=ok&&want("bank A opened again",1);
        at("ab_x","ab_w",.75); ok=ok&&want("bank B opened again",2);
        // An early undo in REAPER also takes back the A/B click before the edit, and its state holds both banks of that moment.
        at("ab_x","ab_w",.25); pick(1); at("copy_x","copy_w",.5); pick(2); now_s+=1; move(5,5);
        auto* early=ysfx_save_state(p);
        at("ab_x","ab_w",.75); ok=ok&&want("bank B before an early undo",0); now_s+=1; move(5,5);
        pick(3); now_s+=.1; ysfx_load_state(p,early); ysfx_state_free(early); move(5,5); move(6,5);
        ok=ok&&want("an early undo in bank B",0);
        at("ab_x","ab_w",.25); ok=ok&&want("bank A after an early undo in bank B",1);
        now_s+=1; ysfx_load_state(p,start); ysfx_state_free(start); move(5,5); move(6,5);
        if (!ok) { std::cerr<<"Failure line "<<__LINE__<<" Filter type in undo and A/B\n"; return 1; }
        std::cout<<"Undo, Redo, A/B and a saved project keep the Filter type OK\n";
    }
    // Every menu ticks what is on
    {
        static std::string last; menu_item=0;
        gc.show_menu=[](void*,const char* text,int32_t,int32_t)->int32_t { last=text; return 0; };
        ysfx_gfx_setup(p,&gc);
        click(int(var("ft_x")+var("ft_w")/2),ty);
        for (int f=0;f<3;++f) move(5,5);
        if (last!="!Heron|Canopy|Swallow") { std::cerr<<"Failure line "<<__LINE__<<" filter menu "<<last<<"\n"; return 1; }
        std::cout<<"Filter menu words OK\n";
    }
    ysfx_free(p);
    std::cout<<seen.size()<<" distinct help targets, top strip, More drawer and toggles verified\n";
    return ok ? 0 : 1;
}
