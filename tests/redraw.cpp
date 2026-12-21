// SPDX-License-Identifier: GPL-3.0-or-later
// The native editor keeps drawing correctly after @init runs again at playback start.
// REAPER keeps the script's background cache and fonts across @init; the embedded host must too.
// Before the fix a frame after play start left old pixels behind and drew text in the fallback font.
#include <ysfx.h>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <vector>

int main() {
    constexpr int w=1120,h=680;
    constexpr uint32_t marker=0xffff00ff;
    auto* cfg=ysfx_config_new();
    auto* p=ysfx_new(cfg);
    ysfx_config_free(cfg);
    if (!ysfx_load_file(p,"ui.jsfx",ysfx_load_ignoring_imports) || !ysfx_compile(p,0)) {std::cerr<<"Failure line "<<__LINE__<<"\n"; return 1;}
    ysfx_set_sample_rate(p,48000);
    ysfx_set_block_size(p,512);
    ysfx_init(p);
    ysfx_time_info_t stopped{120,0,0,0,{4,4}};
    ysfx_set_time_info(p,&stopped);
    std::vector<uint32_t> pixels(w*h);
    ysfx_gfx_config_t gc{};
    gc.pixels=reinterpret_cast<uint8_t*>(pixels.data());
    gc.pixel_width=w; gc.pixel_height=h; gc.pixel_stride=w*4; gc.scale_factor=1;
    ysfx_gfx_setup(p,&gc);
    auto frame=[&](int x,int y) { ysfx_gfx_update_mouse(p,0,x,y,0,0,0); ysfx_gfx_run(p); };
    frame(0,0); frame(300,300); frame(310,300);
    // The title bar is static: the same pixels in every frame.
    auto title=[&]() { return std::vector<uint32_t>(pixels.begin(),pixels.begin()+w*40); };
    const auto before=title();

    int failures=0;
    for (int start=1; start<=3; ++start) {
        // Transport starts: the host runs @init again from the audio thread.
        ysfx_time_info_t playing{120,1,0,0,{4,4}};
        ysfx_set_time_info(p,&playing);
        std::vector<float> l(512),r(512);
        const float* in[2]={l.data(),r.data()};
        float* out[2]={l.data(),r.data()};
        ysfx_process_float(p,in,out,2,2,512);
        // Paint a marker over the whole frame; the next full frame must cover all of it.
        std::fill(pixels.begin(),pixels.end(),marker);
        frame(320+start,300); frame(330+start,300);
        int left=0;
        for (auto v:pixels) left+=v==marker;
        const auto after=title();
        int changed=0;
        for (int i=0;i<w*40;++i) changed+=after[i]!=before[i];
        if (left || changed) {
            std::cerr<<"Play start "<<start<<": "<<left<<" stale pixels, "<<changed<<" title pixels differ\n";
            ++failures;
        }
        ysfx_set_time_info(p,&stopped);
        ysfx_process_float(p,in,out,2,2,512);
    }
    ysfx_free(p);
    if (!failures) std::cout<<"3 play starts: every frame fully redrawn, title unchanged\n";
    return failures ? 1 : 0;
}
