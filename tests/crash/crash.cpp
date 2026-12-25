// SPDX-License-Identifier: GPL-3.0-or-later
// Looks for what a sound test does not see: crashes, races, stuck states and work the audio thread must not do.
// It drives the processor and the editor that the VST3 and CLAP ship. Every run is repeatable from its seed.
//   sfs_crash drive <seed> <seconds>         one instance: an audio thread, and a message thread that clicks, loads and opens
//   sfs_crash many  <seed> <seconds> <n>     n instances made and deleted in random order, two of them with a window
//   sfs_crash bad   <seed> <count>           not-a-number, infinity, huge, denormal, square and silent input, then normal sound
//   sfs_crash state <seed> <count>           cut, empty, long, foreign and random saved states
//   sfs_crash rt    <seed> <count>           calls the audio thread must not make (not in sanitizer builds)
//   sfs_crash hash  <seed> <count>           a hash of the sound, to compare two builds
//   sfs_crash noengine                      the first start with a full disk;
//   sfs_crash playstart <seed> <count>     time of the first block after play starts
//   sfs_crash plant <overrun|race|alloc|nan> proves that the detectors see a planted fault
#include <juce_audio_processors/juce_audio_processors.h>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <functional>
#include <limits>
#include <mutex>
#include <random>
#include <thread>
#if defined(__SANITIZE_ADDRESS__) || defined(__SANITIZE_THREAD__)
#define SFS_SANITIZED 1
#endif

// ---------------------------------------------------------------- what the audio thread calls
namespace rt {
thread_local bool audio = false;
}
#if !SFS_SANITIZED && defined(__linux__)
#include <csignal>
#include <dlfcn.h>
#include <sys/resource.h>
#include <execinfo.h>
#include <map>
#include <pthread.h>
#include <unistd.h>
#include <sys/mman.h>
namespace rt {
struct Hit { const char* what; size_t size; int depth; void* at[24]; };
Hit hits[4096];
std::atomic<int> used{0};
void note(const char* what, size_t size) {
    if (!audio) return;
    audio = false;
    const int k = used.fetch_add(1);
    if (k < 4096) { hits[k].what = what; hits[k].size = size; hits[k].depth = backtrace(hits[k].at, 24); }
    audio = true;
}
template <class F> F next(F, const char* name) { static F f = (F)dlsym(RTLD_NEXT, name); return f; }
}
extern "C" {
void* __libc_malloc(size_t); void* __libc_calloc(size_t, size_t); void* __libc_realloc(void*, size_t); void __libc_free(void*); void* __libc_memalign(size_t, size_t);
void* malloc(size_t n) { rt::note("malloc", n); return __libc_malloc(n); }
void* calloc(size_t a, size_t b) { rt::note("calloc", a * b); return __libc_calloc(a, b); }
void* realloc(void* p, size_t n) { rt::note("realloc", n); return __libc_realloc(p, n); }
void free(void* p) { if (p) rt::note("free", 0); __libc_free(p); }
void* memalign(size_t a, size_t n) { rt::note("memalign", n); return __libc_memalign(a, n); }
void* aligned_alloc(size_t a, size_t n) { rt::note("aligned_alloc", n); return __libc_memalign(a, n); }
int posix_memalign(void** p, size_t a, size_t n) { rt::note("posix_memalign", n); *p = __libc_memalign(a, n); return *p ? 0 : 12; }
int pthread_mutex_lock(pthread_mutex_t* m) { using F = int (*)(pthread_mutex_t*); static F f = (F)dlsym(RTLD_NEXT, "pthread_mutex_lock"); rt::note("mutex", 0); return f(m); }
ssize_t write(int d, const void* b, size_t n) { using F = ssize_t (*)(int, const void*, size_t); static F f = (F)dlsym(RTLD_NEXT, "write"); rt::note("write", n); return f(d, b, n); }
ssize_t read(int d, void* b, size_t n) { using F = ssize_t (*)(int, void*, size_t); static F f = (F)dlsym(RTLD_NEXT, "read"); rt::note("read", n); return f(d, b, n); }
int nanosleep(const struct timespec* a, struct timespec* b) { using F = int (*)(const struct timespec*, struct timespec*); static F f = (F)dlsym(RTLD_NEXT, "nanosleep"); rt::note("sleep", 0); return f(a, b); }
int sched_yield() noexcept { using F = int (*)(); static F f = (F)dlsym(RTLD_NEXT, "sched_yield"); rt::note("yield", 0); return f(); }
}
#endif

namespace {
using Buffer = juce::AudioBuffer<float>;
constexpr int kValues = 347;

struct Dice {
    std::mt19937 g;
    explicit Dice(uint32_t s) : g(s) {}
    int whole(int a, int b) { return std::uniform_int_distribution<int>(a, b)(g); }
    float unit() { return (float)whole(0, 1000) / 1000.0f; }
    template <class T> T pick(std::initializer_list<T> v) { return *(v.begin() + whole(0, (int)v.size() - 1)); }
};

struct Transport final : juce::AudioPlayHead {
    std::atomic<bool> playing{true};
    std::atomic<double> seconds{0};
    juce::Optional<PositionInfo> getPosition() const override {
        PositionInfo p;
        p.setIsPlaying(playing); p.setTimeInSeconds(seconds); p.setBpm(120.0);
        return p;
    }
};

// Deterministic test sound: two steady tones, a hit every 250 ms and a quiet side tone.
struct Sound {
    long at = 0;
    void fill(Buffer& b, double rate, int from, int n) {
        for (int i = 0; i < n; ++i, ++at) {
            const double t = at / rate, m = .3 * std::sin(2 * M_PI * 220 * t) + .25 * std::sin(2 * M_PI * 3100 * t) * (.3 + std::exp(-12 * std::fmod(t, .25)));
            const double s = .1 * std::sin(2 * M_PI * 7000 * t);
            for (int c = 0; c < b.getNumChannels(); ++c) b.setSample(c, from + i, c < 2 ? (float)(c ? m - s : m + s) : 0.0f);
        }
    }
};

struct Host {
    Transport transport;
    std::unique_ptr<juce::AudioProcessor> plug{createPluginFilter()};
    std::unique_ptr<juce::AudioProcessorEditor> editor;
    double rate = 48000;
    int block = 512;
    bool dbl = false;
    Sound sound;
    std::mutex callback;   // a host never prepares a plug-in while it processes it

    Host() { plug->setPlayHead(&transport); prepare(rate, block); }
    ~Host() { editor.reset(); plug->releaseResources(); }
    void prepare(double r, int b) {
        const std::lock_guard<std::mutex> hold(callback);
        rate = r; block = b;
        plug->releaseResources();
        plug->setRateAndBufferSizeDetails(r, b);
        plug->prepareToPlay(r, b);
    }
    void key(bool on) {   // the side-chain bus
        const std::lock_guard<std::mutex> hold(callback);
        plug->releaseResources();
        auto l = plug->getBusesLayout();
        l.inputBuses.getReference(1) = on ? juce::AudioChannelSet::stereo() : juce::AudioChannelSet::disabled();
        plug->setBusesLayout(l);
        plug->setRateAndBufferSizeDetails(rate, block);
        plug->prepareToPlay(rate, block);
    }
    int channels() const { return juce::jmax(plug->getTotalNumInputChannels(), plug->getTotalNumOutputChannels()); }
    void process(Buffer& b) {
        juce::MidiBuffer midi;
        rt::audio = true;
        plug->processBlock(b, midi);
        rt::audio = false;
    }
    void processDouble(Buffer& b) {
        juce::AudioBuffer<double> d;
        d.makeCopyOf(b);
        juce::MidiBuffer midi;
        rt::audio = true;
        plug->processBlock(d, midi);
        rt::audio = false;
        b.makeCopyOf(d);
    }
    void set(int i, float normal) { plug->getParameters()[i]->setValueNotifyingHost(normal); }
    void value(int i, float v) { auto* p = static_cast<juce::RangedAudioParameter*>(plug->getParameters()[i]); p->setValueNotifyingHost(p->convertTo0to1(v)); }
    juce::MemoryBlock save() { juce::MemoryBlock m; plug->getStateInformation(m); return m; }
    void load(const void* d, size_t n) { plug->setStateInformation(d, (int)n); }

    juce::MouseEvent mouse(float x, float y, int mods) {
        const auto t = juce::Time::getCurrentTime();
        const juce::Point<float> at(x, y);
        return {juce::Desktop::getInstance().getMainMouseSource(), at, juce::ModifierKeys(mods), 0, 0, 0, 0, 0, editor.get(), editor.get(), t, at, t, 1, false};
    }
    void open() { if (!editor) editor.reset(plug->createEditor()); }
};

void point(Host& h, Dice& d, int j) {
    h.set(23 + 4 * j, d.pick({0.f, .5f, .5f, .5f, 1.f}));
    h.set(24 + 4 * j, d.unit());
    h.set(25 + 4 * j, d.unit() * .6f);
    h.set(26 + 4 * j, d.unit());
    h.set(153 + j, d.unit());
    h.set(250 + j, d.unit());
    h.set(283 + j, d.unit());
    h.set(315 + j, d.pick({0.f, d.unit()}));
    h.value(186 + j, (float)d.whole(0, 8) + d.pick({0.f, 0.f, .463f + 1e-6f * (float)d.whole(0, 36380), .461f}));
}

// A setting that makes the engine work: filter, engine, a low threshold and some points.
void setting(Host& h, Dice& d) {
    h.value(1, (float)d.whole(-30, 10));
    h.value(0, (float)d.whole(20, 100));
    h.set(282, d.pick({0.f, .5f, 1.f}));
    h.set(151, d.pick({0.f, 1.f}));
    h.set(17, d.pick({0.f, .5f, 1.f}));
    h.set(7, d.unit());
    h.set(13, d.unit());
    h.set(3, d.pick({0.f, d.unit()}));       // ReTilt
    h.set(14, d.pick({1.f, d.unit()}));      // Link
    h.set(15, d.pick({.5f, d.unit()}));
    h.set(185, d.pick({0.f, d.unit()}));     // Lookahead
    for (int k = d.whole(0, 6); k-- > 0;) point(h, d, d.whole(0, 31));
}

// One random thing a user or host does. Runs on the message thread.
void act(Host& h, Dice& d) {
    switch (d.whole(0, 17)) {
        case 0: h.open(); break;
        case 1: h.editor.reset(); break;
        case 2: h.transport.playing = !h.transport.playing; break;
        case 3: h.prepare(d.pick({44100., 48000., 88200., 96000., 176400., 192000.}), d.pick({1, 7, 16, 32, 64, 127, 256, 480, 512, 1024, 4096, 8192})); break;
        case 4: { const auto m = h.save(); h.load(m.getData(), m.getSize()); break; }
        case 5: { static thread_local std::vector<juce::MemoryBlock> old; if (old.size() < 8) old.push_back(h.save()); else { auto& m = old[(size_t)d.whole(0, 7)]; h.load(m.getData(), m.getSize()); } break; }
        case 6: h.set(282, d.pick({0.f, .5f, 1.f})); break;
        case 7: h.set(151, d.pick({0.f, 1.f})); break;
        case 8: h.set(17, d.pick({0.f, .5f, 1.f})); break;
        case 9: h.set(d.whole(0, 22), d.unit()); break;
        case 10: h.set(d.whole(0, kValues - 1), d.unit()); break;
        case 11: for (int j = 0; j < 32; ++j) point(h, d, j); break;
        case 12: setting(h, d); break;
        case 13: h.key(d.whole(0, 1) != 0); break;
        case 14: h.plug->reset(); break;
        case 15: if (h.editor) h.editor->setSize(d.whole(720, 1700), d.whole(440, 1100)); break;
        case 16: if (h.editor) h.editor->keyPressed(juce::KeyPress(d.pick({juce::KeyPress::escapeKey, juce::KeyPress::deleteKey, juce::KeyPress::returnKey, juce::KeyPress::leftKey, juce::KeyPress::tabKey, (int)'5', (int)'a'}))); break;
        default:
            if (h.editor) {
                const float w = (float)h.editor->getWidth(), t = (float)h.editor->getHeight(), x = d.unit() * w, y = d.unit() * t;
                const int mods = juce::ModifierKeys::leftButtonModifier | d.pick({0, 0, 0, (int)juce::ModifierKeys::shiftModifier, (int)juce::ModifierKeys::ctrlModifier, (int)juce::ModifierKeys::altModifier});
                h.editor->mouseDown(h.mouse(x, y, mods));
                for (int k = d.whole(0, 6); k-- > 0;) h.editor->mouseDrag(h.mouse(d.unit() * w, d.unit() * t, mods));
                h.editor->mouseUp(h.mouse(x, y, mods));
                if (d.whole(0, 3) == 0) h.editor->mouseWheelMove(h.mouse(x, y, 0), {0.f, d.pick({-.2f, .2f}), false, false, false});
            }
    }
}

std::atomic<long> blocksDone{0}, notFinite{0};
void audioLoop(Host& h, uint32_t seed, std::atomic<bool>& stop) {
    Dice d(seed);
    while (!stop) {
        {
            const std::lock_guard<std::mutex> hold(h.callback);
            const int n = d.pick({h.block, h.block, h.block, d.whole(1, h.block), 1, h.block * 2});   // some hosts pass more than they announced
            Buffer b(h.channels(), n);
            h.sound.fill(b, h.rate, 0, n);
            h.transport.seconds = h.sound.at / h.rate;
            d.whole(0, 3) ? h.process(b) : h.processDouble(b);
            for (int c = 0; c < 2; ++c) for (int i = 0; i < n; ++i) if (!std::isfinite(b.getSample(c, i))) ++notFinite;
            ++blocksDone;
        }
        std::this_thread::sleep_for(std::chrono::microseconds(d.whole(20, 400)));
    }
}

// Runs `tick` on the message thread about every `ms` until it returns false.
struct Driver final : juce::Timer {
    std::function<bool()> tick;
    Driver(int ms, std::function<bool()> f) : tick(std::move(f)) { startTimer(ms); juce::MessageManager::getInstance()->runDispatchLoop(); }
    void timerCallback() override { if (!tick()) { stopTimer(); juce::MessageManager::getInstance()->stopDispatchLoop(); } }
};
double clock_s() { return juce::Time::getMillisecondCounterHiRes() / 1000.0; }

int drive(uint32_t seed, double seconds) {
    Dice d(seed);
    Host h;
    setting(h, d);
    std::atomic<bool> stop{false};
    std::thread audio([&] { audioLoop(h, seed + 1, stop); });
    const double end = clock_s() + seconds;
    long acts = 0;
    // runDispatchLoop can run only once per process, so this mode is one life per process.
    Driver run(5, [&] { act(h, d); ++acts; return clock_s() < end; });
    stop = true;
    audio.join();
    std::printf("%s drive seed %u | %ld actions, %ld blocks, %ld samples not finite\n", notFinite ? "FAIL" : "PASS", seed, acts, blocksDone.load(), notFinite.load());
    return notFinite ? 1 : 0;
}

int many(uint32_t seed, double seconds, int most) {
    Dice d(seed);
    struct Live { std::unique_ptr<Host> h; std::atomic<bool> stop{false}; std::thread audio; ~Live() { stop = true; if (audio.joinable()) audio.join(); } };
    std::vector<std::unique_ptr<Live>> all;
    auto add = [&] {
        auto l = std::make_unique<Live>();
        l->h = std::make_unique<Host>();
        setting(*l->h, d);
        auto* p = l.get();
        const auto s = (uint32_t)d.whole(1, 1 << 30);
        l->audio = std::thread([p, s] { audioLoop(*p->h, s, p->stop); });
        all.push_back(std::move(l));
    };
    const double end = clock_s() + seconds;
    long made = 0, gone = 0;
    size_t top = 0;
    Driver run(5, [&] {
        const int what = d.whole(0, 9);
        if ((int)all.size() < most && (what < 4 || (int)all.size() < most / 2)) { add(); ++made; }
        else if (what == 4 && !all.empty()) { all.erase(all.begin() + d.whole(0, (int)all.size() - 1)); ++gone; }
        else if (what == 5 && d.whole(0, 40) == 0) { gone += (long)all.size(); all.clear(); }   // closing the project
        else if (!all.empty()) {
            int open = 0;
            for (auto& l : all) open += l->h->editor != nullptr;
            auto& h = *all[(size_t)d.whole(0, (int)all.size() - 1)]->h;
            if (open < 2) h.open(); else act(h, d);
        }
        top = std::max(top, all.size());
        return clock_s() < end || ((int)top < most && clock_s() < end + 300);   // a busy machine needs longer to open them all
    });
    all.clear();
    std::printf("%s many seed %u | %ld made, %ld deleted while running, %zu at once, %ld blocks, %ld samples not finite\n", notFinite || (int)top < most ? "FAIL" : "PASS", seed, made, gone, top, blocksDone.load(), notFinite.load());
    return notFinite || (int)top < most;
}

// ---------------------------------------------------------------- bad input
bool plantNan = false;
int bad(uint32_t first, int count) {
    int wrong = 0;
    static const char* const names[] = {"not a number", "infinity", "minus infinity", "1e30", "3e38", "denormals", "square at 0 dBFS", "square at +24 dBFS", "one not-a-number sample", "silence for 20 s", "+119 dBFS"};
    for (int k = 0; k < count; ++k) {
        const uint32_t seed = first + (uint32_t)k;
        Dice d(seed);
        const int kind = (int)(seed % 11), block = d.pick({64, 256, 512, 1000});
        const double rate = d.pick({44100., 48000., 96000.});
        Host a, b;   // a hears the bad input, b hears silence in its place
        for (auto* h : {&a, &b}) { Dice same(seed + 7); h->prepare(rate, block); setting(*h, same); h->value(5, 0.f); h->set(152, 0.f); }
        const auto state = a.save();
        b.load(state.getData(), state.getSize());
        a.load(state.getData(), state.getSize());
        auto play = [&](double sec, bool poison, bool compare, double& diff, double& loud) {
            for (long n = (long)(sec * rate / block); n-- > 0;) {
                Buffer x(a.channels(), block), y(b.channels(), block);
                a.sound.fill(x, rate, 0, block); b.sound.fill(y, rate, 0, block);
                if (poison) {
                    y.clear();
                    for (int c = 0; c < 2; ++c) for (int i = 0; i < block; ++i) {
                        const float s = (a.sound.at + i) / 100 % 2 ? 1.f : -1.f;
                        const float v[] = {std::numeric_limits<float>::quiet_NaN(), INFINITY, -INFINITY, 1e30f * s, 3e38f * s, 1e-40f * s, s, 15.85f * s, i == 5 && c == 0 ? NAN : x.getSample(c, i), 0.f, 9e5f * s};
                        x.setSample(c, i, v[kind]);
                    }
                }
                a.process(x); b.process(y);
                for (int c = 0; c < 2; ++c) for (int i = 0; i < block; ++i) {
                    float v = x.getSample(c, i);
                    if (plantNan && !poison && compare) v = NAN;
                    if (!std::isfinite(v)) diff = 1e9;
                    else if (compare) { diff = std::max(diff, (double)std::abs(v - y.getSample(c, i))); loud = std::max(loud, (double)std::abs(y.getSample(c, i))); }
                }
            }
        };
        double ignore = 0, loud = 0, diff = 0, l2 = 0;
        play(1, false, false, ignore, l2);
        play(kind == 9 ? 20 : .5, true, false, ignore, l2);
        play(8, false, false, ignore, l2);        // time to recover, longer than the slowest release
        play(1, false, true, diff, loud);
        const auto level = [&] { return 20 * std::log10(std::max(1e-12, diff) / std::max(1e-9, loud)); };
        const double db = level();
        const bool ok = db < -40 && ignore < 1e9;
        wrong += !ok;
        std::string after;
        if (!ok) {   // does stop and play repair it?
            double x = 0, y = 0;
            for (auto* h : {&a, &b}) h->transport.playing = false;
            play(.2, false, false, x, y);
            for (auto* h : {&a, &b}) h->transport.playing = true;
            play(3, false, false, x, y);
            diff = loud = 0;
            play(1, false, true, diff, loud);
            after = ", after stop and play " + std::to_string(level()) + " dB";
        }
        std::printf("%s bad seed %u | %s, %s, filter %d, tilt %.2f: %s%.1f dB from a clean copy 8 s later%s\n", ok ? "PASS" : "FAIL", seed, names[kind], a.plug->getParameters()[151]->getValue() < .5f ? "Live" : "Efficient",
                    juce::roundToInt(a.plug->getParameters()[282]->getValue() * 2), (double)a.plug->getParameters()[3]->getValue(), ignore >= 1e9 ? "output not finite, " : "", db, after.c_str());
    }
    return wrong != 0;
}

// ---------------------------------------------------------------- the same sound as another build
// One line per seed with a hash of every output bit; two builds that sound the same print the same lines.
int hash(uint32_t first, int count) {
    for (int k = 0; k < count; ++k) {
        const uint32_t seed = first + (uint32_t)k;
        Dice d(seed);
        Host h;
        const int block = d.pick({64, 256, 512, 1000});
        h.prepare(d.pick({44100., 48000., 96000., 192000.}), block);
        setting(h, d);
        uint64_t sum = 1469598103934665603ull;
        double loud = 0;
        const auto run = [&](int blocks) {
            for (int n = 0; n < blocks; ++n) {
                Buffer b(h.channels(), block);
                h.sound.fill(b, h.rate, 0, block);
                h.transport.seconds = h.sound.at / h.rate;
                n % 5 ? h.process(b) : h.processDouble(b);
                for (int c = 0; c < 2; ++c) for (int i = 0; i < block; ++i) {
                    uint32_t bits; const float v = b.getSample(c, i);
                    std::memcpy(&bits, &v, 4);
                    sum = (sum ^ bits) * 1099511628211ull;
                    loud = std::max(loud, (double)std::abs(v));
                }
            }
            sum = (sum ^ (uint64_t)h.plug->getLatencySamples()) * 1099511628211ull;
        };
        run(120);
        for (int n = 0; n < 12; ++n) {
            switch (n % 6) {
                case 0: h.transport.playing = false; run(6); h.transport.playing = true; break;
                case 1: h.set(282, d.pick({0.f, .5f, 1.f})); break;
                case 2: h.set(151, d.pick({0.f, 1.f})); break;
                case 3: h.set(17, d.pick({0.f, .5f, 1.f})); break;
                case 4: point(h, d, d.whole(0, 31)); break;
                default: setting(h, d);
            }
            run(60);
        }
        std::printf("hash seed %u %016llx peak %.4f\n", seed, (unsigned long long)sum, loud);
    }
    return 0;
}

// ---------------------------------------------------------------- saved states
// The window size and the view stay as they are when a project does not name them, so they are not compared.
juce::MemoryBlock sound(const juce::MemoryBlock& m) {
    const size_t values = 4 + 4 * kValues;
    juce::MemoryBlock out(m.getData(), std::min(m.getSize(), values));
    for (size_t i = values; i + 12 <= m.getSize(); i += 12) {
        const auto* tag = (const char*)m.getData() + i;
        if (std::memcmp(tag, "SFSW", 4) && std::memcmp(tag, "SFSV", 4)) out.append(tag, 12);
    }
    return out;
}
int state(uint32_t first, int count) {
    int wrong = 0;
    Host h, fresh;
    const auto good = [&] { Dice d(first); setting(h, d); h.open(); const auto m = h.save(); h.load(m.getData(), m.getSize()); return h.save(); }();
    for (int k = 0; k < count; ++k) {
        Dice d(first + (uint32_t)k);
        juce::MemoryBlock m = good;
        auto* p = (char*)m.getData();
        const int size = (int)m.getSize();
        const int kind = d.whole(0, 9);
        switch (kind) {
            case 0: m.setSize((size_t)d.whole(0, size), true); break;                                        // cut
            case 1: m.reset(); break;                                                                        // empty
            case 2: m.setSize((size_t)(size + d.whole(1, 200000)), true); break;                             // too long
            case 3: { const int v = d.pick({0, 2, 3, -1, 999}); std::memcpy(p, &v, 4); break; }              // a newer version number
            case 4: for (int i = 0; i < size; ++i) p[i] = (char)d.whole(0, 255); break;                      // random bytes, right size
            case 5: { m.setSize((size_t)d.whole(1, 5000)); for (size_t i = 0; i < m.getSize(); ++i) ((char*)m.getData())[i] = (char)d.whole(0, 255); break; }
            case 6: for (int n = d.whole(1, 40); n-- > 0;) p[d.whole(4, size - 1)] = (char)d.whole(0, 255); break;   // some damaged bytes
            case 7: for (int n = d.whole(1, 60); n-- > 0;) { const float v = d.pick({NAN, INFINITY, -INFINITY, 3e38f, -3e38f, 1e-40f, -1.f}); std::memcpy(p + 4 + 4 * d.whole(0, kValues - 1), &v, 4); } break;
            case 8: { for (int i = 0; i < 4; ++i) p[size - 12 + i] = d.pick({'X', 'Q', '\0'}); break; }      // an extra block this version does not know
            default: for (int i = 4 + 4 * kValues; i < size; ++i) if ((i - 4 - 4 * kValues) % 12 >= 4) p[i] = (char)d.whole(0, 255); break;   // damaged extra blocks
        }
        h.load(m.getData(), m.getSize());
        bool ok = true;
        for (auto* q : h.plug->getParameters()) { const float v = q->getValue(); ok = ok && std::isfinite(v) && v >= 0 && v <= 1; }
        for (int n = 0; n < 12; ++n) { Buffer b(h.channels(), 512); h.sound.fill(b, 48000, 0, 512); h.process(b); for (int c = 0; c < 2; ++c) for (int i = 0; i < 512; ++i) ok = ok && std::isfinite(b.getSample(c, i)) && std::abs(b.getSample(c, i)) < 100; }
        h.editor->mouseUp(h.mouse(-5, -5, 0));
        const auto again = h.save();
        h.load(good.getData(), good.getSize());   // an undamaged project after it opens as always
        const bool back = sound(h.save()) == sound(good);
        if (!ok || !back) { ++wrong; std::printf("FAIL state seed %u | kind %d: %s\n", first + (uint32_t)k, kind, !ok ? "a value or the sound left its range" : "the next good project loads differently"); }
    }
    std::printf("%s state | %d damaged states from seed %u\n", wrong ? "FAIL" : "PASS", count, first);
    return wrong != 0;
}

// ---------------------------------------------------------------- the audio thread
#if !SFS_SANITIZED && defined(__linux__)
double cpu_ms() { timespec t; clock_gettime(CLOCK_THREAD_CPUTIME_ID, &t); return t.tv_sec * 1e3 + t.tv_nsec / 1e6; }
// Processor time of the first block after the host starts to play, against a normal block.
int playstart(uint32_t first, int count) {
    int wrong = 0;
    for (int k = 0; k < count; ++k) {
        Dice d(first + (uint32_t)k);
        Host h;
        const double rate = d.pick({44100., 48000., 96000., 192000.});
        const int block = 512;
        h.prepare(rate, block);
        setting(h, d);
        std::vector<double> starts, normal;
        Buffer b(h.channels(), block);
        const auto one = [&](std::vector<double>* into) {
            h.sound.fill(b, rate, 0, block);
            h.transport.seconds = h.sound.at / rate;
            const double c = cpu_ms();
            h.process(b);
            if (into) into->push_back(cpu_ms() - c);
        };
        for (int n = 0; n < 10; ++n) {
            h.transport.playing = false;
            for (int i = 0; i < 40; ++i) one(nullptr);
            h.transport.playing = true;
            one(&starts);
            for (int i = 0; i < 40; ++i) one(&normal);
        }
        std::sort(starts.begin(), starts.end()); std::sort(normal.begin(), normal.end());
        const double budget = 1000.0 * block / rate;
        const bool ok = starts[5] < 10;   // the fault took 100 ms; a busy test machine must not fail this
        wrong += !ok;
        std::printf("%s playstart seed %u | %.0f Hz, %s, filter %d: first block %.2f / %.2f / %.2f ms (least, middle, most of 10), normal block %.2f ms, time for a block %.2f ms\n", ok ? "PASS" : "FAIL", first + (uint32_t)k, rate,
                    h.plug->getParameters()[151]->getValue() < .5f ? "Live" : "Efficient", juce::roundToInt(h.plug->getParameters()[282]->getValue() * 2), starts[0], starts[5], starts[9], normal[normal.size() / 2], budget);
    }
    return wrong != 0;
}
int realtime(uint32_t first, int count, bool plant) {
    void* warm[4]; backtrace(warm, 4);
    std::map<std::string, std::pair<int, std::string>> seen;
    double worst = 0; std::string worstAt; std::map<std::string, double> slow;
    for (int k = 0; k < count; ++k) {
        Dice d(first + (uint32_t)k);
        Host h;
        const double rate = d.pick({44100., 48000., 96000.});
        const int block = d.pick({64, 256, 512});
        h.prepare(rate, block);
        std::string phase = "first blocks after the plug-in is made";
        auto run = [&](double sec) {
            Buffer b(h.channels(), block);
            for (long n = (long)(sec * rate / block) + 1; n-- > 0;) {
                h.sound.fill(b, rate, 0, block);
                h.transport.seconds = h.sound.at / rate;
                const int before = rt::used;
                const double t = clock_s(), c = cpu_ms();
                juce::MidiBuffer midi;
                rt::audio = true;
                h.plug->processBlock(b, midi);
                if (plant) { void* volatile q = malloc(77); free(q); }
                rt::audio = false;
                const double ms = (clock_s() - t) * 1000, cpu = cpu_ms() - c;
                slow[phase] = std::max(slow[phase], cpu);
                if (ms > worst) { worst = ms; worstAt = phase + ", block " + std::to_string(block) + " at " + std::to_string((int)rate); }
                for (int i = before; i < std::min(rt::used.load(), 4096); ++i) {
                    auto& hit = rt::hits[i];
                    char** s = backtrace_symbols(hit.at, hit.depth);
                    std::string where;
                    for (int j = 2; j < std::min(hit.depth, 12); ++j) { std::string f = s[j]; where += "\n        " + f.substr(f.find_last_of('/') + 1); }
                    free(s);
                    auto& e = seen[std::string(hit.what) + (hit.size ? " " + std::to_string(hit.size) : "") + " | " + phase];
                    if (!e.first++) e.second = where;
                }
                rt::used = 0;
            }
        };
        run(.6);
        phase = "steady"; run(.5);
        for (int n = 0; n < 14; ++n) {
            const int what = n % 7;
            phase = std::array<const char*, 7>{"after a filter change", "after an engine change", "after a Resolution change", "after point edits", "at play start", "after lookahead", "after a state load"}[(size_t)what];
            if (what == 0) h.set(282, d.pick({0.f, .5f, 1.f}));
            if (what == 1) h.set(151, h.plug->getParameters()[151]->getValue() < .5f ? 1.f : 0.f);
            if (what == 2) h.set(17, d.pick({0.f, .5f, 1.f}));
            if (what == 3) { setting(h, d); }
            if (what == 4) { h.transport.playing = false; run(.1); h.transport.playing = true; }
            if (what == 5) h.set(185, d.unit());
            if (what == 6) { const auto m = h.save(); h.load(m.getData(), m.getSize()); }
            run(.4);
        }
    }
    for (auto& [what, e] : seen) std::printf("FAIL audio thread | %s, %d times%s\n", what.c_str(), e.first, e.second.c_str());
    for (auto& [what, ms] : slow) std::printf("slowest block %-40s %7.2f ms of processor time\n", what.c_str(), ms);
    std::printf("%s audio thread | %zu kinds of forbidden calls, slowest block %.2f ms (%s)\n", seen.empty() ? "PASS" : "FAIL", seen.size(), worst, worstAt.c_str());
    return !seen.empty();
}
#endif

#if defined(__linux__) && !SFS_SANITIZED
// The first start with a full disk (a file-size limit stands in for it): the engine cannot be unpacked.
int noEngine() {
    std::signal(SIGXFSZ, SIG_IGN);
    rlimit most{};
    getrlimit(RLIMIT_FSIZE, &most);
    most.rlim_cur = 100000;
    setrlimit(RLIMIT_FSIZE, &most);
    Host h;   // an exception here ends the host
    Buffer b(h.channels(), 512), same;
    h.sound.fill(b, 48000, 0, 512);
    same.makeCopyOf(b);
    h.process(b);
    bool ok = true;
    for (int c = 0; c < 2; ++c) ok = ok && std::memcmp(b.getReadPointer(c), same.getReadPointer(c), 512 * sizeof(float)) == 0;
    const char project[] = "the settings of a project";
    h.load(project, sizeof project);
    ok = ok && h.save() == juce::MemoryBlock(project, sizeof project);
    h.open();
    h.editor->createComponentSnapshot(h.editor->getLocalBounds());
    std::printf("%s noengine | sound passes, the project keeps its settings, the window opens\n", ok ? "PASS" : "FAIL");
    return !ok;
}
#endif
int plant(const juce::String& what) {
    if (what == "overrun") { std::vector<float> v(8); volatile int i = 8; v.data()[i] = 1; std::printf("wrote past the end: %f\n", v.data()[i]); return 0; }
    if (what == "race") { int shared = 0; std::thread a([&] { for (int i = 0; i < 100000; ++i) ++shared; }), b([&] { for (int i = 0; i < 100000; ++i) ++shared; }); a.join(); b.join(); std::printf("raced: %d\n", shared); return 0; }
    if (what == "nan") { plantNan = true; return bad(6, 1); }
#if !SFS_SANITIZED && defined(__linux__)
    if (what == "alloc") return realtime(1, 1, true);
#endif
    return 2;
}
}  // namespace

int main(int argc, char** argv) {
#if defined(__linux__)
    // A home folder of its own: never the settings of the person who runs this, and always a first start.
    char home[] = "/tmp/sfs-crash-XXXXXX";
    if (!mkdtemp(home)) return 2;
    setenv("HOME", home, 1);
    unsetenv("XDG_CONFIG_HOME");
    struct Remove { juce::File f; ~Remove() { f.deleteRecursively(); } } remove{juce::File(home)};
    setenv("DISPLAY", ":no-screen", 1);   // without a name JUCE takes :0, the desktop of the person who runs this
#endif
    juce::ScopedJuceInitialiser_GUI gui;
    setvbuf(stdout, nullptr, _IOLBF, 0);
    const juce::String mode(argc > 1 ? argv[1] : "");
    const auto num = [&](int i, double def) { return argc > i ? std::atof(argv[i]) : def; };
    if (mode == "drive") return drive((uint32_t)num(2, 1), num(3, 10));
    if (mode == "many") return many((uint32_t)num(2, 1), num(3, 20), (int)num(4, 32));
    if (mode == "bad") return bad((uint32_t)num(2, 0), (int)num(3, 10));
    if (mode == "hash") return hash((uint32_t)num(2, 1), (int)num(3, 20));
    if (mode == "state") return state((uint32_t)num(2, 1), (int)num(3, 200));
    if (mode == "plant") return plant(argc > 2 ? argv[2] : "");
#if !SFS_SANITIZED && defined(__linux__)
    if (mode == "playstart") return playstart((uint32_t)num(2, 1), (int)num(3, 12));
    if (mode == "noengine") return noEngine();
    if (mode == "rt") return realtime((uint32_t)num(2, 1), (int)num(3, 6), false);
#endif
    std::puts("FAIL usage: see the top of crash.cpp");
    return 2;
}
