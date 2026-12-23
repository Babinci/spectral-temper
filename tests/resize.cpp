// SPDX-License-Identifier: GPL-3.0-or-later
// The native window at three sizes against the JSFX drawn at the same size, the
// size limits, and the size kept in the saved state. In memory, no display.
#include <juce_audio_processors/juce_audio_processors.h>
#include <ysfx.h>
#include <cstring>
#include <fstream>
#include <iostream>
#include <regex>
#include <sstream>

static int failures = 0;
#define EXPECT(c) do { if (!(c)) { std::cerr << "Failure line " << __LINE__ << ": " #c "\n"; ++failures; } } while (0)

// The REAPER JSFX with the same host adaptations as the regression tests (tests/reference.py).
static std::string plainScript(const char* path) {
    std::ifstream f(path, std::ios::binary);
    std::stringstream ss;
    ss << f.rdbuf();
    auto s = std::regex_replace(ss.str(), std::regex(R"(slider_automate\((slider\(\w+\)),[-]?1\))"), "slider_automate($1)");
    const std::string a = "removed[i]=1;", b = "removed[i]=0;";
    for (size_t at = s.find(a); at != std::string::npos; at = s.find(a, at)) s.replace(at, a.size(), b);
    return s;
}

static juce::Image drawJs(const std::string& script, int w, int h) {
    auto* cfg = ysfx_config_new();
    auto* fx = ysfx_new(cfg);
    ysfx_config_free(cfg);
    ysfx_sfs_set_source(fx, script.c_str());
    juce::Image img(juce::Image::ARGB, w, h, true, juce::SoftwareImageType());
    if (ysfx_load_file(fx, "js.jsfx", ysfx_load_ignoring_imports) && ysfx_compile(fx, 0)) {
        ysfx_set_sample_rate(fx, 44100);
        ysfx_set_block_size(fx, 512);
        ysfx_init(fx);
        juce::Image::BitmapData px(img, juce::Image::BitmapData::readWrite);
        ysfx_gfx_config_t gc{};
        gc.pixels = px.data;
        gc.pixel_width = (uint32_t)w;
        gc.pixel_height = (uint32_t)h;
        gc.pixel_stride = (uint32_t)px.lineStride;
        gc.scale_factor = 1;
        ysfx_gfx_setup(fx, &gc);
        ysfx_gfx_update_mouse(fx, 0, -1, -1, 0, 0, 0);
        ysfx_gfx_run(fx);
        ysfx_gfx_run(fx);
        ysfx_gfx_config_t empty{};
        ysfx_gfx_setup(fx, &empty);
    } else ++failures;
    ysfx_free(fx);
    return img;
}

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    juce::ScopedJuceInitialiser_GUI init;
    const auto script = plainScript(argv[1]);
    const juce::File shots(argc > 2 ? juce::String::fromUTF8(argv[2]) : juce::String());
    std::unique_ptr<juce::AudioProcessor> p(createPluginFilter());
    p->prepareToPlay(48000, 256);
    std::unique_ptr<juce::AudioProcessorEditor> ed(p->createEditorIfNeeded());
    EXPECT(ed && ed->isResizable());
    std::cout << "opens at " << ed->getWidth() << " x " << ed->getHeight() << "\n";
    EXPECT(ed->getWidth() == 1120 && ed->getHeight() == 680);

    struct Size { int w, h; } sizes[] = {{760, 470}, {1120, 680}, {1680, 1020}};
    for (auto s : sizes) {
        ed->setSize(s.w, s.h);
        auto native = ed->createComponentSnapshot(ed->getLocalBounds(), true, 1.0f);
        // The JSFX picture as the window shows it: over black, like Editor::paint.
        auto js = juce::Image(juce::Image::ARGB, s.w, s.h, true, juce::SoftwareImageType());
        {
            juce::Graphics g(js);
            g.fillAll(juce::Colours::black);
            g.drawImageAt(drawJs(script, s.w, s.h), 0, 0);
        }
        EXPECT(native.getWidth() == s.w && native.getHeight() == s.h);
        // The native window leaves 150 px left of the status badge for About / Updates, so its tool row's
        // legend differs, and it has a resize grip in the corner; everything else is the same drawing.
        const bool small = s.w < 900 || s.h < 540;
        const int rowTop = (small ? 36 : 48) + 4, rowBottom = rowTop + (small ? 22 : 26);
        long differ = 0, total = 0;
        juce::Rectangle<int> where;
        for (int y = 0; y < s.h; ++y) {
            if (y >= rowTop && y < rowBottom) continue;
            for (int x = 0; x < s.w; ++x, ++total)
                if ((x < s.w - 18 || y < s.h - 18)  // the resize grip in the corner
                    && native.getPixelAt(x, y).getARGB() != js.getPixelAt(x, y).getARGB()) {
                    ++differ;
                    where = where.isEmpty() ? juce::Rectangle<int>(x, y, 1, 1) : where.getUnion({x, y, 1, 1});
                }
        }
        std::cout << "  differences within " << where.toString() << "\n";
        std::cout << s.w << " x " << s.h << ": " << differ << " of " << total << " pixels differ from the JSFX outside the tool row and the grip\n";
        EXPECT(differ == 0);
        // The right edge is drawn at this width (not a stretched or clipped 1120 x 680 picture).
        EXPECT(native.getPixelAt(s.w - 3, s.h / 2) == js.getPixelAt(s.w - 3, s.h / 2));
        if (shots.getFullPathName().isNotEmpty()) {
            shots.createDirectory();
            juce::PNGImageFormat png;
            for (auto [img, name] : {std::pair{native, "native"}, std::pair{js, "jsfx"}}) {
                juce::FileOutputStream out(shots.getChildFile(juce::String(name) + "-" + juce::String(s.w) + "x" + juce::String(s.h) + ".png"));
                out.setPosition(0);
                out.truncate();
                png.writeImageToStream(img, out);
            }
        }
    }
    // Limits: not below 720 x 440.
    ed->setSize(300, 200);
    if (auto* c = ed->getConstrainer()) {
        auto r = juce::Rectangle<int>(0, 0, 300, 200);
        c->checkBounds(r, ed->getBounds(), juce::Desktop::getInstance().getDisplays().getPrimaryDisplay()
                       ? juce::Desktop::getInstance().getDisplays().getPrimaryDisplay()->totalArea : juce::Rectangle<int>(0, 0, 4000, 4000),
                       false, false, true, true);
        EXPECT(r.getWidth() == 720 && r.getHeight() == 440);
    } else ++failures;

    // The size travels with the saved state alongside the SFSC/SFSD curve blocks and the view of a new copy.
    ed->setSize(1300, 800);
    juce::MemoryBlock state;
    p->getStateInformation(state);
    EXPECT(state.getSize() == 4 + 4 * 347 + 48);
    std::unique_ptr<juce::AudioProcessor> q(createPluginFilter());
    q->setStateInformation(state.getData(), (int)state.getSize());
    std::unique_ptr<juce::AudioProcessorEditor> ed2(q->createEditorIfNeeded());
    std::cout << "reopened at " << ed2->getWidth() << " x " << ed2->getHeight() << "\n";
    EXPECT(ed2->getWidth() == 1300 && ed2->getHeight() == 800);
    ed2->setSize(1120, 680);
    q->getStateInformation(state);
    EXPECT(state.getSize() == 4 + 4 * 347 + 36);
    ed2.reset();
    ed.reset();
    std::cout << (failures ? "resize checks FAILED\n" : "resize checks passed: 3 sizes match the JSFX, limits, size in state\n");
    return failures ? 1 : 0;
}
