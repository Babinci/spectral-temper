// SPDX-License-Identifier: GPL-3.0-or-later
// Two instances of the built VST3 in one process, processing synthetic audio in
// real time, while an engine is installed the way Update installs it. Used by
// swap_host.py, which compares the outputs with a run without the update.
//
// usage: sfs_swap_host <bundle> <out dir> <seconds> [<engine file> <install at s> [<stop at s>]]
// Writes out/a.f64, out/b.f64 (interleaved stereo doubles), out/run.json.
//        sfs_swap_host moved <bundle> [<engine file>]
// Adds a copy after a full install moved <bundle> away; with an engine file the first copy runs that engine by then.
#include <juce_audio_processors/juce_audio_processors.h>
#include "EngineStore.h"
#include <atomic>
#include <cmath>
#include <iostream>
#include <thread>

namespace {
constexpr double rate = 48000;
constexpr int block = 256;

struct Head final : juce::AudioPlayHead {
    std::atomic<bool> playing{true};
    std::atomic<int64_t> sample{0};
    juce::Optional<PositionInfo> getPosition() const override {
        PositionInfo p;
        p.setIsPlaying(playing.load());
        p.setTimeInSamples(sample.load());
        p.setTimeInSeconds((double)sample.load() / rate);
        p.setBpm(120.0);
        return p;
    }
};

// Kick, bass, a harsh 3-5 kHz burst and a slow sweep: synthetic, no recordings.
struct Source {
    uint32_t seed = 12345;
    double phase = 0, sweep = 0;
    double noise() { seed = seed * 1664525u + 1013904223u; return (double)(seed >> 8) / 8388608.0 - 1.0; }
    double bp = 0, bp2 = 0;
    void next(int64_t n, double& l, double& r) {
        const double t = (double)n / rate, beat = std::fmod(t, 0.5);
        const double kick = beat < 0.25 ? 0.6 * std::exp(-beat * 18) * std::sin(2 * M_PI * (50 + 90 * std::exp(-beat * 40)) * beat) : 0;
        phase += 55.0 / rate;
        const double bass = 0.2 * (2 * (phase - std::floor(phase)) - 1);
        // Two one-pole stages around 4 kHz on noise, gated every 0.75 s.
        const double x = noise();
        bp += 0.45 * (x - bp);
        bp2 += 0.45 * (bp - bp2);
        const double harsh = std::fmod(t, 0.75) < 0.2 ? 0.35 * (bp - bp2) : 0.0;
        sweep += 2 * M_PI * (300 + 2000 * (0.5 + 0.5 * std::sin(t * 0.7))) / rate;
        const double tone = 0.1 * std::sin(sweep);
        l = kick + bass + harsh + tone;
        r = kick + 0.8 * bass - harsh * 0.6 + tone;
    }
};

float get(juce::AudioPluginInstance& p, int n) { return p.getParameters()[n - 1]->getValue(); }
}  // namespace

int moved(const juce::File& bundle, const juce::File& engine) {
    if (engine != juce::File{}) {
        juce::MemoryBlock data;
        engine.loadFileAsData(data);
        if (sfs::EngineStore().install(data, juce::SHA256(data).toHexString()).result.failed()) return 1;
    }
    juce::VST3PluginFormat format;
    juce::OwnedArray<juce::PluginDescription> found;
    format.findAllTypesForFile(found, bundle.getFullPathName());
    if (found.isEmpty()) return 1;
    juce::String error;
    auto first = format.createInstanceFromDescription(*found[0], rate, block, error);
    // A folder stays at the old path, as after a real install, or the host refuses before it asks the plug-in.
    if (!first || !bundle.moveFileTo(bundle.getSiblingFile("previous")) || bundle.createDirectory().failed()) return 1;
    for (int n = 0; n < 2; ++n) {
        auto next = format.createInstanceFromDescription(*found[0], rate, block, error);
        if (!next || next->getParameters().size() < 300) { std::cerr << "copy " << n << " refused: " << error << "\n"; return 1; }
        // The host may keep the module after the last copy is gone; the second round starts without any.
        next.reset();
        first.reset();
    }
    std::cout << "done\n";
    return 0;
}

int main(int argc, char** argv) {
    if (argc < 3) return 2;
    juce::ScopedJuceInitialiser_GUI init;
    if (juce::String(argv[1]) == "moved")
        return moved(juce::File(juce::String::fromUTF8(argv[2])), argc > 3 ? juce::File(juce::String::fromUTF8(argv[3])) : juce::File());
    if (argc < 4) return 2;
    const juce::File out(juce::String::fromUTF8(argv[2]));
    out.createDirectory();
    const double seconds = juce::String(argv[3]).getDoubleValue();
    const juce::File engineFile(argc > 4 ? juce::String::fromUTF8(argv[4]) : juce::String());
    const double installAt = argc > 5 ? juce::String(argv[5]).getDoubleValue() : 1e9;
    const double stopAt = argc > 6 ? juce::String(argv[6]).getDoubleValue() : 1e9;

    // SFS_PRECISION=float: 32-bit buffers (REAPER's default for VST3), else 64-bit.
    const bool single = juce::SystemStats::getEnvironmentVariable("SFS_PRECISION", {}) == "float";
    // SFS_BENCH=1: run as fast as possible and print each instance's processBlock seconds (CPU comparisons).
    const bool bench = juce::SystemStats::getEnvironmentVariable("SFS_BENCH", {}) == "1";
    double spent[2] = {0, 0};
    // SFS_AUTOMATION=0: no Threshold ramp (to tell automation from swap effects apart).
    const bool still = juce::SystemStats::getEnvironmentVariable("SFS_AUTOMATION", {}) == "0";
    juce::VST3PluginFormat format;
    juce::OwnedArray<juce::PluginDescription> found;
    format.findAllTypesForFile(found, juce::String::fromUTF8(argv[1]));
    if (found.isEmpty()) { std::cerr << "no plug-in\n"; return 1; }
    juce::String error;
    std::unique_ptr<juce::AudioPluginInstance> inst[2];
    for (auto& p : inst) {
        p = format.createInstanceFromDescription(*found[0], rate, block, error);
        if (!p) { std::cerr << "load failed: " << error << "\n"; return 1; }
        p->setProcessingPrecision(single ? juce::AudioProcessor::singlePrecision : juce::AudioProcessor::doublePrecision);
    }
    Head head;
    // Normalised values: hosted VST3 parameters are 0..1. A: Live, a few points; B: Efficient, High resolution.
    auto norm = [&](juce::AudioPluginInstance& p, int n, double value, double lo, double hi) {
        p.getParameters()[n - 1]->setValue((float)((value - lo) / (hi - lo)));
    };
    norm(*inst[0], 152, 0, 0, 1);        // Live
    norm(*inst[0], 1, 60, 0, 100);       // Depth
    norm(*inst[0], 24, 1, 0, 2);         // P01 Active
    norm(*inst[0], 25, 4000, 20, 20000);
    norm(*inst[0], 26, -6, -36, 36);
    norm(*inst[1], 152, 1, 0, 1);        // Efficient
    norm(*inst[1], 18, 2, 0, 2);         // High
    norm(*inst[1], 1, 45, 0, 100);
    norm(*inst[1], 2, 3, -12, 28);       // Threshold +3 dB so B actively compresses during the swap
    norm(*inst[1], 16, 40, -100, 100);   // Mid/Side weight
    for (auto& p : inst) {
        p->setPlayHead(&head);
        p->prepareToPlay(rate, block);
    }
    // Flush JUCE VST3 host latency-change notifications from prepareToPlay before block 0.
    juce::MessageManager::getInstance()->runDispatchLoopUntil(50);

    const int64_t total = (int64_t)(seconds * rate) / block * block;
    std::vector<double> rec[2];
    for (auto& r : rec) r.reserve((size_t)total * 2);
    std::vector<int> delays[2];
    std::atomic<int64_t> done{0};
    std::thread audio([&] {
        Source src[2];
        juce::AudioBuffer<double> buf(2, block);
        juce::AudioBuffer<float> fbuf(2, block);
        auto next = std::chrono::steady_clock::now();
        for (int64_t at = 0; at < total; at += block) {
            head.sample = at;
            head.playing = (double)at / rate < stopAt;
            // Automation: A's Threshold ramps from -8 to +4 dB between 1.5 s and 4.5 s.
            const double t = (double)at / rate, thr = -8 + 12 * juce::jlimit(0.0, 1.0, (t - 1.5) / 3.0);
            if (!still) norm(*inst[0], 2, thr, -12, 28);
            for (int k = 0; k < 2; ++k) {
                for (int i = 0; i < block; ++i) src[k].next(at + i, *buf.getWritePointer(0, i), *buf.getWritePointer(1, i));
                juce::MidiBuffer midi;
                const auto t0 = std::chrono::steady_clock::now();
                if (single) {
                    for (int c = 0; c < 2; ++c)
                        for (int i = 0; i < block; ++i) fbuf.setSample(c, i, (float)buf.getSample(c, i));
                    inst[k]->processBlock(fbuf, midi);
                    for (int c = 0; c < 2; ++c)
                        for (int i = 0; i < block; ++i) buf.setSample(c, i, fbuf.getSample(c, i));
                } else
                    inst[k]->processBlock(buf, midi);
                spent[k] += std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
                for (int i = 0; i < block; ++i) { rec[k].push_back(buf.getSample(0, i)); rec[k].push_back(buf.getSample(1, i)); }
                delays[k].push_back(inst[k]->getLatencySamples());
            }
            done = at + block;
            if (bench) continue;
            next += std::chrono::microseconds((int64_t)(1e6 * block / rate));
            std::this_thread::sleep_until(next);
        }
    });
    int64_t installedAt = -1;
    while (done < total) {
        juce::MessageManager::getInstance()->runDispatchLoopUntil(5);
        if (installedAt < 0 && (double)done.load() / rate >= installAt) {
            juce::MemoryBlock data;
            engineFile.loadFileAsData(data);
            const auto r = sfs::EngineStore().install(data, juce::SHA256(data).toHexString());
            installedAt = done.load();
            std::cerr << "test: engine installed at sample " << installedAt << " (" << r.result.getErrorMessage() << ")\n";
        }
    }
    audio.join();
    if (bench) {
        std::cout << "bench " << spent[0] << " " << spent[1] << "\n";
        return 0;
    }
    juce::MessageManager::getInstance()->runDispatchLoopUntil(300);

    // Values and saved state, then a third instance as "reopen the project".
    auto* json = new juce::DynamicObject();
    json->setProperty("installed_at", (juce::int64)installedAt);
    for (int k = 0; k < 2; ++k) {
        juce::Array<juce::var> values, d;
        for (int n = 1; n <= 347; ++n) values.add(get(*inst[k], n));
        for (auto x : delays[k]) d.add(x);
        juce::MemoryBlock state;
        inst[k]->getStateInformation(state);
        json->setProperty(k ? "b_values" : "a_values", values);
        json->setProperty(k ? "b_delay" : "a_delay", d);
        json->setProperty(k ? "b_state" : "a_state", juce::String::toHexString(state.getData(), (int)state.getSize(), 0));
        out.getChildFile(k ? "b.f64" : "a.f64").replaceWithData(rec[k].data(), rec[k].size() * sizeof(double));
    }
    {
        juce::MemoryBlock state;
        inst[0]->getStateInformation(state);
        auto reopened = format.createInstanceFromDescription(*found[0], rate, block, error);
        reopened->setStateInformation(state.getData(), (int)state.getSize());
        juce::Array<juce::var> values;
        for (int n = 1; n <= 347; ++n) values.add(get(*reopened, n));
        json->setProperty("reopened_values", values);
    }
    for (auto& p : inst) p.reset();
    out.getChildFile("run.json").replaceWithText(juce::JSON::toString(juce::var(json)));
    std::cout << "done\n";
    return 0;
}
