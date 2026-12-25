// SPDX-License-Identifier: GPL-3.0-or-later
// Thin, stable VST3/CLAP host shim for Spectral Temper.
//
// Owns the permanent host-facing interface (plugin IDs, 347 parameters, state
// chunk, DAW window, and Update/Feedback panels) and loads the DSP + native kernels + UI
// from a versioned engine shared library (engine-<version>.so/.dll/.dylib)
// behind the C ABI in EngineApi.h. When Update installs a newer engine library,
// every open instance swaps to it live in place without restarting the DAW.
#include <juce_audio_processors/juce_audio_processors.h>
#include <pluginterfaces/vst/ivsteditcontroller.h>
#include <clap-juce-extensions/clap-juce-extensions.h>
#if JUCE_LINUX
#include <juce_events/native/juce_EventLoopInternal_linux.h>
#include <sys/socket.h>
#endif
#include <array>
#include <cmath>
#include <mutex>
#include <stdexcept>
#include "sfs_shell.h"
#include "EngineApi.h"
#include "EngineLoader.h"
#include "EngineHub.h"
#include "EngineSwap.h"
#include "FeedbackPanel.h"
#include "HostUndo.h"
#include "SfsLookAndFeel.h"
#include "UpdatePanel.h"

static_assert(SFS_SHIM_ABI == SFS_SHIM_ABI_CHECK, "EngineApi.h SFS_SHIM_ABI differs from src/native/engine-abi.txt");

extern "C" {
extern const char sfs_bundled_engine_name[];
extern const char sfs_bundled_engine_sha256[];
extern const unsigned char sfs_bundled_engine_gz[];
extern const size_t sfs_bundled_engine_gz_size;
}

namespace {
constexpr int count = (int)SFS_PARAM_COUNT;
// The UI lays itself out for any size (compact below 900 x 540); REAPER's JS
// window is resizable, and the native window follows the same rule.
constexpr int defaultW = 1120, defaultH = 680, minW = 720, minH = 440, maxW = 3840, maxH = 2160;

using sfs::log;

#if JUCE_LINUX
// While a window draws, Xlib can take a mouse event off the connection and keep it. Nothing is left to read there then,
// so the host does not call the event loop, and a click waited for the next mouse move. This handles what was kept.
void handleKeptEvents() {
    for (const int fd : juce::LinuxEventLoopInternal::getRegisteredFds()) {
        sockaddr_storage peer{};
        socklen_t size = sizeof peer;   // JUCE's own message queue is a socket pair without a name: only the X server has one
        if (getpeername(fd, reinterpret_cast<sockaddr*>(&peer), &size) == 0 && size > sizeof peer.ss_family)
            juce::LinuxEventLoopInternal::invokeEventLoopCallbackForFd(fd);
    }
}
#endif

void engineLogBridge(void*, const char* text) {
    if (text) log(juce::String::fromUTF8(text));
}

// Configure the process-wide EngineHub defaults once on first plugin creation
// (never during DllMain / static init).
void configureHub() {
    static std::once_flag once;
    std::call_once(once, [] {
        auto& o = sfs::EngineHub::defaults();
        o.shimAbi = SFS_SHIM_ABI;
        o.bundledVersion = SFS_VERSION;
        juce::String why;
        o.bundledFile = sfs::resolveBundledEngineFile(
            juce::File::getSpecialLocation(juce::File::currentExecutableFile),
            o.store,
            sfs_bundled_engine_name,
            sfs_bundled_engine_gz,
            sfs_bundled_engine_gz_size,
            sfs_bundled_engine_sha256,
            &why);
        if (o.bundledFile == juce::File{} && why.isNotEmpty())
            log("bundled engine unavailable: " + why);
#if !JUCE_WINDOWS  // there the installer replaces the files, and it asks to close the host first
        o.bundledLib = sfs::loadEngineLib(o.bundledFile, "bundled", o.shimAbi, &why);
#endif
    });
}

// One running instance inside a versioned engine shared library.
// Holds a refcounted LoadedEngineLib so the library stays mapped while this
// Core lives and unloads cleanly once all Cores referencing it retire.
struct Core final : sfs::SwapCore {
    std::shared_ptr<sfs::LoadedEngineLib> lib;
    sfs_engine_handle* handle = nullptr;
    std::array<float, count> sent{};
    int sentSpeedCurve = -1, sentSharpCurve = -1, sentDepthCurve = -1;
    juce::uint32 sentOldShapes = 0;
    juce::String version, id;
    bool isBundled = true;

    ~Core() override {
        if (handle && lib && lib->api) lib->api->destroy(handle);
        handle = nullptr;
        lib.reset();
    }
    const sfs_engine_api_v1* api() const { return lib ? lib->api : nullptr; }
    void process(const float* const* in, float* const* out, int numIn, int frames) override {
        api()->process_f32(handle, in, out, (uint32_t)numIn, 2, (uint32_t)frames);
    }
    void process(const double* const* in, double* const* out, int numIn, int frames) override {
        api()->process_f64(handle, in, out, (uint32_t)numIn, 2, (uint32_t)frames);
    }
    int latency() override { return api()->latency(handle); }
    int64_t phase() override { return api()->phase(handle); }
    bool getVarIf(const char* name, double& out) const {
        return handle && api() && api()->get_var(handle, name, &out) != 0;
    }
    void setVar(const char* name, double v) const {
        if (handle && api()) api()->set_var(handle, name, v);
    }
};

// The parameters the host sees come from the bundled engine shipped with this
// binary, so their IDs and ranges never depend on which engine was installed later.
struct Range { double min, max, def; bool isEnum; };

// Instantiates a Core from `t`. Refuses an engine whose parameters differ from
// this shim's fixed host parameter shape.
std::unique_ptr<Core> createCore(const sfs::EngineTarget& t,
                                 const std::array<Range, count>* checkShape,
                                 juce::String& why) {
    if (!t.lib || !t.lib->api) { why = "engine library not loaded"; return {}; }
    auto core = std::make_unique<Core>();
    core->lib = t.lib;
    core->version = t.version;
    core->id = t.id;
    core->isBundled = t.isBundled;
    char err[256] = {};
    core->handle = core->api()->create(&engineLogBridge, nullptr, nullptr, err, sizeof(err));
    if (!core->handle) {
        why = err[0] ? juce::String::fromUTF8(err) : "engine failed to initialize";
        return {};
    }
    if (checkShape) {
        for (int i = 0; i < count; ++i) {
            sfs_param_info info{};
            if (!core->api()->param_info(core->handle, (uint32_t)i, &info)
                || info.min_val != (*checkShape)[(size_t)i].min
                || info.max_val != (*checkShape)[(size_t)i].max
                || (info.is_enum != 0) != (*checkShape)[(size_t)i].isEnum) {
                why = "engine parameter " + juce::String(i + 1) + " differs from this plug-in";
                return {};
            }
        }
    }
    return core;
}

class Editor;

class Shaper final : public juce::AudioProcessor, public clap_juce_extensions::clap_properties, private sfs::EngineHub::Client, private juce::VST3ClientExtensions {
public:
    Shaper() : AudioProcessor(BusesProperties()
          .withInput("Input", juce::AudioChannelSet::stereo(), true)
          .withInput("Key", juce::AudioChannelSet::stereo(), false)
          .withOutput("Output", juce::AudioChannelSet::stereo(), true)) {
        defineParameters();
        auto target = hub->target();
        juce::String why;
        auto core = createCore(target, &shape, why);
        if (!core) {
            if (!target.isBundled) remember(target, why);
            juce::String bwhy;
            target = hub->bundledTarget(&bwhy);
            core = createCore(target, &shape, why);
            if (!core)
                throw std::runtime_error(("Cannot load bundled Spectral Temper engine: " + (why.isNotEmpty() ? why : bwhy)).toStdString());
        }
        running = target.id;
        runningVersion = target.version;
        runningBundled = target.isBundled;
        if (!target.isBundled) log("engine " + target.version + " loaded (installed update)");
        ui = core.get();
        initCore(*core, 44100, 512);
        lastReportedLatency = core->latency();
        setLatencySamples(lastReportedLatency);
        swap.prepare(44100, 512, std::move(core));
        hub->add(this);
        if (is_clap && reaperHost) hostUndo.connectClap();
    }
    ~Shaper() override { hub->remove(this); }

    const juce::String getName() const override { return "Spectral Temper"; }
    bool isBusesLayoutSupported(const BusesLayout& l) const override {
        const auto stereo = juce::AudioChannelSet::stereo();
        return l.getMainInputChannelSet() == stereo && l.getMainOutputChannelSet() == stereo
            && (l.inputBuses.size() < 2 || l.inputBuses[1].isDisabled() || l.inputBuses[1] == stereo);
    }
    void prepareToPlay(double newRate, int newBlock) override {
        rate = newRate;
        block = newBlock;
        // Not processing now: the active engine is ours to re-initialise. A pending one is dropped by prepare().
        swap.prepare(newRate, newBlock);
        if (auto* c = static_cast<Core*>(swap.active())) {
            initCore(*c, newRate, newBlock);
            lastReportedLatency = c->latency();
            setLatencySamples(lastReportedLatency);
        }
        if (hub->target().id != running) hub->rebuild(this);
    }
    void releaseResources() override {}

    template <class T> void run(juce::AudioBuffer<T>& b) {
        juce::ScopedNoDenormals noDenormals;
        sfs_time_info t{120.0, 0, 0.0, 0.0, {4, 4}};
        if (auto* p = getPlayHead()) {
            if (auto pos = p->getPosition()) {
                t.playback_state = pos->getIsPlaying() ? 1u : 0u;
                t.time_position = pos->getTimeInSeconds().orFallback(0.0);
                t.tempo = pos->getBpm().orFallback(120.0);
            }
        }
        playState.store((int)t.playback_state, std::memory_order_relaxed);
        lastAudioMs.store(juce::Time::getMillisecondCounterHiRes(), std::memory_order_relaxed);
        auto sync = [&](sfs::SwapCore& c) {
            auto& core = static_cast<Core&>(c);
            auto* api = core.api();
            for (int i = 0; i < count; ++i) {
                const float v = paramToEngine(i);
                if (v != core.sent[(size_t)i]) {
                    core.sent[(size_t)i] = v;
                    api->set_param(core.handle, (uint32_t)i, (double)v);
                }
            }
            const int sc = speedCurve.load(std::memory_order_relaxed);
            if (sc != core.sentSpeedCurve) { core.sentSpeedCurve = sc; core.setVar("speed_curve", (double)sc); }
            const int shc = sharpCurve.load(std::memory_order_relaxed);
            if (shc != core.sentSharpCurve) { core.sentSharpCurve = shc; core.setVar("sharp_curve", (double)shc); }
            const int dc = depthCurve.load(std::memory_order_relaxed);
            if (dc != core.sentDepthCurve) { core.sentDepthCurve = dc; core.setVar("depth_curve", (double)dc); }
            const juce::uint32 os = oldShapes.load(std::memory_order_relaxed);
            if (os != core.sentOldShapes) { core.sentOldShapes = os; core.setVar("old_shapes", (double)os); }
            api->set_time_info(core.handle, &t);
        };
        const int delay = swap.process(b.getArrayOfWritePointers(), getTotalNumInputChannels(), b.getNumSamples(),
                                       t.playback_state != 0, sync);
        if (getLatencySamples() != delay) setLatencySamples(delay);
    }
    bool supportsDoublePrecisionProcessing() const override { return true; }
    void processBlock(juce::AudioBuffer<float>& b, juce::MidiBuffer&) override { run(b); }
    void processBlock(juce::AudioBuffer<double>& b, juce::MidiBuffer&) override { run(b); }
    bool hasEditor() const override { return true; }
    juce::AudioProcessorEditor* createEditor() override;
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0.5; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return "Init"; }
    void changeProgramName(int, const juce::String&) override {}

    // Version 1: the 347 values (older chunks had 152, 153, 186, 218, 250, 282, 283 or 315; test versions of 1.6.0 had 385),
    // followed by optional 12-byte tagged blocks:
    //   "SFSW", width, height  (resized window)
    //   "SFSC", speedCurve, sharpCurve  (beta.11+ curve versions; absent in beta.1..10 -> legacy 1)
    //   "SFSD", depthCurve, oldShapes   (beta.13+ depth curve version; absent -> legacy 1. oldShapes: one bit per point
    //           that comes from a project before 1.6, see old_shape() in the script. builds before 1.6.1 wrote 0.)
    //   "SFSV", carved, 0   (from 1.6.1, only for the Carved spectrum view; absent -> Cut curtain)
    void getStateInformation(juce::MemoryBlock& block) override {
        juce::MemoryOutputStream out(block, false);
        out.writeInt(1);
        for (auto* p : params) out.writeFloat(p->get());
        const int w = editorW.load(), h = editorH.load();
        if (w != defaultW || h != defaultH) {
            out.write("SFSW", 4);
            out.writeInt(w);
            out.writeInt(h);
        }
        const int sc = speedCurve.load(), shc = sharpCurve.load(), dc = depthCurve.load();
        out.write("SFSC", 4);
        out.writeInt(sc);
        out.writeInt(shc);
        out.write("SFSD", 4);
        out.writeInt(dc);
        out.writeInt((int)oldShapes.load());
        if (carvedView.load()) {
            out.write("SFSV", 4);
            out.writeInt(1);
            out.writeInt(0);
        }
    }
    void setStateInformation(const void* data, int bytes) override {
        juce::MemoryInputStream in(data, (size_t)bytes, false);
        const int full = 4 + 4 * count;
        const int v315 = 4 + 4 * 315;
        const int v385 = 4 + 4 * 385;   // 1.6.0 test versions: 38 more values at the end, which nothing reads any more
        const int v283 = 4 + 4 * 283;
        const int v282 = 4 + 4 * 282;
        const int v250 = 4 + 4 * 250;
        const bool knownLegacy = bytes == 4 + 4 * 152 || bytes == 4 + 4 * 153 || bytes == 4 + 4 * 186 || bytes == 4 + 4 * 218;
        const bool known250 = bytes >= v250 && (bytes - v250) % 12 == 0 && bytes <= v250 + 48;
        const bool known282 = bytes >= v282 && (bytes - v282) % 12 == 0 && bytes <= v282 + 48;
        const bool known283 = bytes >= v283 && (bytes - v283) % 12 == 0 && bytes <= v283 + 48;
        const bool known315 = bytes >= v315 && (bytes - v315) % 12 == 0 && bytes <= v315 + 48;
        const bool known385 = bytes >= v385 && (bytes - v385) % 12 == 0 && bytes <= v385 + 48;
        const bool knownFull = bytes >= full && (bytes - full) % 12 == 0 && bytes <= full + 48;
        if ((!knownLegacy && !known250 && !known282 && !known283 && !known315 && !known385 && !knownFull) || in.readInt() != 1) return;
        const int saved = knownFull || known385 ? count : known315 ? 315 : known283 ? 283 : (known282 ? 282 : (known250 ? 250 : (bytes - 4) / 4));
        // Edge (from 1.6) and downward threshold extension open at 0 in older projects, which had none.
        std::array<float, count> vals{};
        for (int i = 0; i < count; ++i)
            vals[(size_t)i] = i < saved ? in.readFloat()
                                        : (i >= 153 && i < 185 ? 100.0f : (i >= 250 && i < 282 ? 25.0f : 0.0f));
        if (known385) in.skipNextBytes(4 * (385 - count));
        int sc = 1, shc = 1, dc = 1;
        juce::uint32 os = saved <= 283 ? 0xffffffffu : 0u;
        bool hasSfsc = false, carved = false;
        while (in.getNumBytesRemaining() >= 12) {
            char magic[4] = {};
            in.read(magic, 4);
            const int a = in.readInt(), b = in.readInt();
            if (std::memcmp(magic, "SFSW", 4) == 0) {
                editorW = juce::jlimit(minW, maxW, a);
                editorH = juce::jlimit(minH, maxH, b);
            } else if (std::memcmp(magic, "SFSC", 4) == 0) {
                sc = (a >= 1 && a <= 3) ? a : 1;
                shc = (b >= 1 && b <= 3) ? b : 1;
                hasSfsc = true;
            } else if (std::memcmp(magic, "SFSD", 4) == 0) {
                dc = (a >= 1 && a <= 3) ? a : 1;
                if (saved > 283) os = (juce::uint32)b;
            } else if (std::memcmp(magic, "SFSV", 4) == 0) {
                carved = a == 1;
            } else {
                return;
            }
        }
        speedCurve.store(sc);
        sharpCurve.store(shc);
        depthCurve.store(dc);
        oldShapes.store(os);
        // Only the first load sets the view: the host's undo comes through here too and must not switch it.
        if (!viewLoaded.exchange(true)) carvedView.store(carved);
        for (int i = 0; i < count; ++i) {
            auto* p = params[(size_t)i];
            const float v = vals[(size_t)i];
            if (!std::isfinite(v)) continue;
            if (i == 7 && !hasSfsc)
                p->setValueNotifyingHost(juce::jlimit(0.0f, 1.0f, v / 125.0f));
            else
                p->setValueNotifyingHost(p->convertTo0to1(v));
        }
        ++stateLoads;
    }

    std::array<juce::AudioParameterFloat*, count> params{};
    std::atomic<int> editorW{defaultW}, editorH{defaultH};
    std::atomic<int> speedCurve{3}, sharpCurve{3}, depthCurve{3};
    std::atomic<juce::uint32> oldShapes{0};
    std::atomic<bool> carvedView{true}, viewLoaded{false};   // a new copy opens in Carved spectrum
    float paramToEngine(int i) const {
        if (i == 7 && sharpCurve.load() == 1)
            return static_cast<const juce::AudioProcessorParameter*>(params[7])->getValue() * 125.0f;
        return params[(size_t)i]->get();
    }

    // Message thread: active engine the editor draws and its description for Updates.
    Core* uiCore() const { return ui; }
    bool swapChangedLatency() const { return latencyChangedBySwap.load(std::memory_order_relaxed); }
    juce::String runningVersionText() const {
        const juce::ScopedLock guard(idLock);
        return runningVersion.isNotEmpty() ? runningVersion : juce::String(SFS_VERSION);
    }
    juce::String engineText() const {
        const juce::ScopedLock guard(idLock);
        auto s = "Engine " + runningVersion + (runningBundled ? juce::String() : juce::String(" (updated live in place)"));
        if (failReason.isNotEmpty()) s += ". Engine update failed: " + failReason + "; the previous engine keeps running";
        return s;
    }
    sfs::FeedbackDraft feedbackDraft() const {
        sfs::FeedbackDraft d;
        d.version = runningVersionText();
        const auto b = sfs::runningBundle(juce::File::getSpecialLocation(juce::File::currentExecutableFile));
        d.format = b ? (b->first == sfs::Format::vst3 ? "VST3" : "CLAP") : "Native";
        d.os = juce::SystemStats::getOperatingSystemName();
        d.host = detectHostName();
        d.sampleRate = juce::roundToInt(rate.load());
        d.blockSize = block.load();
        d.engineMode = paramToEngine(151) < 0.5f ? "Live" : "Efficient";

        static const char* const kShapes[3] = {"Bell", "Low shelf", "High shelf"};
        static const char* const kChans[3] = {"St", "Mid", "Side"};
        juce::String pts;
        const float thr = paramToEngine(1);
        const int res = juce::jlimit(0, 2, juce::roundToInt(paramToEngine(17)));
        static const char* const kRes[3] = {"Low", "Balanced", "High"};
        pts << "Global: Depth " << juce::String(paramToEngine(0), 0)
            << "%, Thresh " << juce::String(thr, 1)
            << " dB, Max cut " << juce::String(paramToEngine(13), 1)
            << " dB, " << d.engineMode << " / " << kRes[res] << "\n";
        int active = 0;
        for (int j = 0; j < 32; ++j) {
            const int st = juce::roundToInt(paramToEngine(23 + 4 * j));
            if (st < 1) continue;
            ++active;
            const float freq = paramToEngine(24 + 4 * j);
            const float offs = paramToEngine(25 + 4 * j) - paramToEngine(315 + j);
            const float q = paramToEngine(26 + 4 * j);
            const float depth = paramToEngine(153 + j);
            const float mc = paramToEngine(250 + j);
            const int code = juce::jlimit(0, 8, juce::roundToInt(paramToEngine(186 + j)));
            const int sh = code % 3, ch = code / 3;
            // A shelf from 1.5 keeps its Edge in the fraction of the shape number: .460, .461 or .462.
            const float tag = std::abs(paramToEngine(186 + j) - (float)code);
            const float edge = tag > .4595f && tag < .4625f ? 50.0f * (float)juce::roundToInt((tag - .46f) * 1000.0f)
                                                            : paramToEngine(283 + j);
            pts << "P" << juce::String(j + 1).paddedLeft('0', 2) << ": "
                << (freq >= 1000.0f ? juce::String(freq / 1000.0f, 2) + " kHz" : juce::String(freq, 0) + " Hz")
                << ", " << juce::String(thr + offs, 1) << " dB"
                << ", Q " << juce::String(q, 2)
                << ", Depth " << juce::String(depth, 0) << "%"
                << ", Max " << (mc > 24.05f ? juce::String("Off") : juce::String(mc, 1) + " dB")
                << ", " << kShapes[sh] << "/" << kChans[ch]
                << (sh ? ", Edge " + juce::String(edge, 0) + "%" : juce::String())
                << (st == 2 ? " [bypassed]" : "") << "\n";
        }
        if (active == 0) pts << "No active points\n";
        d.pointLayout = pts.trimEnd();
        return d;
    }

private:
    // Must initialize BEFORE updates and hub so EngineHub::defaults() has bundledFile set.
    struct HubInit { HubInit() { configureHub(); } } hubInit;
    juce::SharedResourcePointer<SharedUpdater> updates;
    juce::SharedResourcePointer<sfs::EngineHub> hub;
    sfs::EngineSwap swap;
    std::array<Range, count> shape{};
    Core* ui = nullptr;
    std::atomic<double> rate{44100};
    std::atomic<int> block{512};
    std::atomic<int> playState{0};
    std::atomic<double> lastAudioMs{0.0};
    std::atomic<bool> latencyChangedBySwap{false};
    int lastReportedLatency = 0;
    mutable juce::CriticalSection idLock;
    juce::String running, runningVersion, offered, failed, failReason;
    bool runningBundled = true;

    void defineParameters() {
        juce::String why;
        const auto bt = hub->bundledTarget(&why);
        auto core = createCore(bt, nullptr, why);
        if (!core)
            throw std::runtime_error(("Cannot inspect bundled Spectral Temper parameters: " + why).toStdString());
        auto* api = core->api();
        for (int i = 0; i < count; ++i) {
            sfs_param_info r{};
            if (!api->param_info(core->handle, (uint32_t)i, &r))
                throw std::runtime_error("Missing Spectral Temper parameter");
            const bool isEnum = r.is_enum != 0;
            shape[(size_t)i] = {r.min_val, r.max_val, r.def_val, isEnum};
            // Shape & channel (187-218) also carries the point's Sharpness and slope in its fraction,
            // so it is continuous; the other choice parameters step by 1.
            const bool packed = i >= 186 && i <= 217;
            auto range = juce::NormalisableRange<float>((float)r.min_val, (float)r.max_val, isEnum && !packed ? 1.0f : 0.0f);
            auto attributes = juce::AudioParameterFloatAttributes();
            if (isEnum) {
                // Choice parameters show their JSFX names in host lanes (e.g. "Low shelf / Mid").
                juce::StringArray names;
                for (uint32_t k = 0; k < r.enum_count; ++k)
                    names.add(juce::String::fromUTF8(api->param_enum_name(core->handle, (uint32_t)i, k)));
                const auto lo = (float)r.min_val;
                attributes = attributes
                    .withStringFromValueFunction([names, lo, packed](float v, int) {
                        const int k = juce::roundToInt(v - lo);
                        auto text = juce::isPositiveAndBelow(k, names.size()) ? names[k] : juce::String(juce::roundToInt(v));
                        const double a = std::abs((double)v - std::round((double)v));
                        if (packed && k%3) {
                            const int edge=juce::roundToInt((a-.46)*1000);
                            const auto code=k+(k==8 ? -1 : 1)*(.46+.001*edge);
                            if (edge>=0 && edge<=2 && std::abs(v-lo-code)<1e-5)
                                return text + (edge==2 ? ", Edge 100%" : edge==1 ? ", Edge 50%" : ", Edge Off");
                        }
                        if (packed && a >= .01) {
                            const int manual=juce::roundToInt((a-(a>.4629995 ? .463 : .422))*1e6);
                            if (manual>=0 && manual<=36380) {
                                const int sharp=manual/181-100;
                                if (sharp) text << ", Sharp " << (sharp>0 ? "+" : "") << sharp;
                                return text << ", " << juce::String(6+.5*(manual%181),1) << " dB/oct";
                            }
                            const int code = juce::roundToInt((a - .02) / .001), sharp = code % 201 - 100;
                            if (sharp != 0) text << ", Sharp " << (sharp > 0 ? "+" : "") << sharp;
                            if (code >= 201) text << ", steep";
                        }
                        return text;
                    })
                    .withValueFromStringFunction([names, lo, packed](const juce::String& t) {
                        if (packed && t.containsIgnoreCase(", Edge ")) {
                            const auto name=t.upToFirstOccurrenceOf(", Edge ",false,true).trim();
                            const int i=names.indexOf(name,true);
                            const float tag=t.endsWithIgnoreCase(", Edge 100%") ? .462f
                                           : t.endsWithIgnoreCase(", Edge 50%") ? .461f : .46f;
                            if (i>=0 && i%3) return lo+i+(i==8 ? -tag : tag);
                        }
                        if (packed && t.endsWithIgnoreCase(" dB/oct")) {
                            const int i=names.indexOf(t.upToFirstOccurrenceOf(",",false,false).trim(),true);
                            const int sharp=t.containsIgnoreCase(", Sharp ")
                                ? t.fromFirstOccurrenceOf(", Sharp ",false,true).getIntValue() : 0;
                            const auto slope=t.fromLastOccurrenceOf(",",false,false).trim().getDoubleValue();
                            if (i>=0 && sharp>=-100 && sharp<=100 && slope>=6 && slope<=96) {
                                const double tag=(i%3 ? .463 : .422)+1e-6*(181*(100+sharp)+juce::roundToInt(2*(slope-6)));
                                return float(lo+i+(i==8 ? -tag : tag));
                            }
                        }
                        const int k = names.indexOf(t.trim(), true);
                        return k >= 0 ? lo + (float)k : t.getFloatValue();
                    });
            }
            if (i == 7) {
                auto* scPtr = &sharpCurve;
                attributes = attributes
                    .withStringFromValueFunction([scPtr](float v, int) {
                        const float shown = scPtr->load() == 1 ? v * (125.0f / 150.0f) : v * (100.0f / 150.0f);
                        return juce::String(shown, 1);
                    })
                    .withValueFromStringFunction([scPtr](const juce::String& text) {
                        const float v = text.getFloatValue();
                        return scPtr->load() == 1 ? juce::jlimit(0.0f, 150.0f, v * (150.0f / 125.0f))
                                                  : juce::jlimit(0.0f, 150.0f, v * 1.5f);
                    });
            }
            if (i >= 250 && i < 282) {
                attributes = attributes
                    .withStringFromValueFunction([](float v, int) {
                        return v > 24.05f ? juce::String("Off") : juce::String(v, 1) + " dB";
                    })
                    .withValueFromStringFunction([](const juce::String& text) {
                        const auto t = text.trim();
                        if (t.isEmpty() || t.equalsIgnoreCase("off") || t.equalsIgnoreCase("global"))
                            return 25.0f;
                        const float v = t.getFloatValue();
                        return v > 24.05f ? 25.0f : juce::jlimit(0.0f, 24.0f, v);
                    });
            }
            if (i >= 283 && i < 315) {
                attributes = attributes
                    .withStringFromValueFunction([](float v, int) {
                        return v < .05f ? juce::String("Off") : juce::String(v, 1) + " %";
                    })
                    .withValueFromStringFunction([this, i](const juce::String& text) {
                        const auto t = text.trim();
                        if (t.equalsIgnoreCase("off")) return 0.0f;
                        if (!t.containsAnyOf("0123456789")) return params[(size_t)i]->get();  // not a number: no change
                        return juce::jlimit(0.0f, 100.0f, t.getFloatValue());
                    });
            }
            if (i >= 315 && i < 347) {
                attributes = attributes
                    .withStringFromValueFunction([](float v, int) {
                        return juce::String(v, 2) + " dB";
                    })
                    .withValueFromStringFunction([this, i](const juce::String& text) {
                        const auto t = text.trim();
                        if (t.equalsIgnoreCase("off")) return 0.0f;
                        if (!t.containsAnyOf("0123456789")) return params[(size_t)i]->get();  // not a number: no change
                        return juce::jlimit(0.0f, 24.0f, t.getFloatValue());
                    });
            }
            params[(size_t)i] = new juce::AudioParameterFloat(
                juce::ParameterID("sfs" + juce::String(i + 1), 1),
                juce::String::fromUTF8(api->param_name(core->handle, (uint32_t)i)), range, (float)r.def_val, attributes);
            addParameter(params[(size_t)i]);
        }
    }

    void initCore(Core& c, double r, int b) {
        auto* api = c.api();
        api->prepare(c.handle, r, (uint32_t)b);
        for (int i = 0; i < count; ++i) {
            c.sent[(size_t)i] = paramToEngine(i);
            api->set_param(c.handle, (uint32_t)i, (double)c.sent[(size_t)i]);
        }
        c.sentSpeedCurve = speedCurve.load();
        c.sentSharpCurve = sharpCurve.load();
        c.sentDepthCurve = depthCurve.load();
        c.sentOldShapes = oldShapes.load();
        c.setVar("speed_curve", (double)c.sentSpeedCurve);
        c.setVar("sharp_curve", (double)c.sentSharpCurve);
        c.setVar("depth_curve", (double)c.sentDepthCurve);
        c.setVar("old_shapes", (double)c.sentOldShapes);
        // The CLAP adapter calls prepareToPlay() inside activate().
        // Other @init calls (e.g. transport restart) must retain that time base.
        if (is_clap) c.setVar("clap_lock", 0.0);
        api->init(c.handle);
        if (is_clap) c.setVar("clap_lock", 1.0);
    }

    void remember(const sfs::EngineTarget& t, const juce::String& why) {
        log("engine " + t.version + " not loaded: " + why);
        const juce::ScopedLock guard(idLock);
        failed = t.id;
        failReason = why;
    }

    // ---- EngineHub::Client ----
    juce::String engineId() const override {
        const juce::ScopedLock guard(idLock);
        return offered.isNotEmpty() ? offered : running;
    }
    juce::String failedId() const override {
        const juce::ScopedLock guard(idLock);
        return failed;
    }
    void prepareEngine(const sfs::EngineTarget& t) override {
        const auto started = juce::Time::getMillisecondCounterHiRes();
        const int generation = swap.generation();
        const double r = rate;
        const int b = block;
        juce::String why;
        auto core = createCore(t, &shape, why);
        if (!core) return remember(t, why);
        initCore(*core, r, b);
        const auto compiled = juce::Time::getMillisecondCounterHiRes();
        sfs_time_info time{120.0, (uint32_t)playState.load(), 0.0, 0.0, {4, 4}};
        auto sync = [&](sfs::SwapCore& c) {
            auto& k = static_cast<Core&>(c);
            auto* api = k.api();
            for (int i = 0; i < count; ++i) {
                const float v = paramToEngine(i);
                if (v != k.sent[(size_t)i]) {
                    k.sent[(size_t)i] = v;
                    api->set_param(k.handle, (uint32_t)i, (double)v);
                }
            }
            const int sc = speedCurve.load(std::memory_order_relaxed);
            if (sc != k.sentSpeedCurve) { k.sentSpeedCurve = sc; k.setVar("speed_curve", (double)sc); }
            const int shc = sharpCurve.load(std::memory_order_relaxed);
            if (shc != k.sentSharpCurve) { k.sentSharpCurve = shc; k.setVar("sharp_curve", (double)shc); }
            const int dc = depthCurve.load(std::memory_order_relaxed);
            if (dc != k.sentDepthCurve) { k.sentDepthCurve = dc; k.setVar("depth_curve", (double)dc); }
            const juce::uint32 os = oldShapes.load(std::memory_order_relaxed);
            if (os != k.sentOldShapes) { k.sentOldShapes = os; k.setVar("old_shapes", (double)os); }
            api->set_time_info(k.handle, &time);
        };
        const auto fed = swap.preroll(*core, sync);
        if (fed < 0) return hub->rebuild(this);
        const auto version = core->version;
        if (!swap.offerCore(std::move(core), fed, generation)) return;  // the host re-prepared meanwhile
        {
            const juce::ScopedLock guard(idLock);
            offered = t.id;
            failReason = {};
            failed = {};
        }
        log("engine " + version + " ready (load " + juce::String(compiled - started, 0) + " ms, pre-roll "
            + juce::String(juce::Time::getMillisecondCounterHiRes() - compiled, 0) + " ms)");
    }
    // REAPER can cache the default delay across the first VST3 activation.
    // Confirm the real value once after insertion settles, on the message thread.
    // Audio processing still reports every change immediately via JUCE.
    using Handler = Steinberg::Vst::IComponentHandler;
    const bool reaperHost = runningInReaper();
    juce::CriticalSection handlerLock;
    Steinberg::IPtr<Handler> handler;
    inline static std::atomic<double> lastAttachMs{0};
    std::atomic<bool> pendingConfirmation{false};
    juce::VST3ClientExtensions* getVST3ClientExtensions() override { return this; }
    sfs::HostUndo hostUndo;
    std::atomic<unsigned> stateLoads{0};   // how often the host loaded a state, undo included
    void setIHostApplication(Steinberg::FUnknown* host) override { if (reaperHost) hostUndo.connectVst3(host); }
    void setIComponentHandler(Steinberg::FUnknown* value) override {
        if (!reaperHost) return;
        // Use the header-local ID so the shared CLAP target needs no VST3 wrapper symbols.
        void* raw = nullptr;
        if (value && value->queryInterface(Steinberg::Vst::IComponentHandler_iid, &raw) != Steinberg::kResultOk)
            raw = nullptr;
        auto next = Steinberg::owned(static_cast<Handler*>(raw));
        const juce::ScopedLock guard(handlerLock);
        handler = std::move(next);
        lastAttachMs.store(juce::Time::getMillisecondCounterHiRes(), std::memory_order_relaxed);
        pendingConfirmation.store(handler != nullptr, std::memory_order_release);
    }
    void confirmStoppedDelay() {
        if (!pendingConfirmation.load(std::memory_order_acquire)) return;
        // Activation of another instance may still be part of the same host transaction.
        if (juce::Time::getMillisecondCounterHiRes() - lastAttachMs.load(std::memory_order_relaxed) < 650.0)
            return;
        Steinberg::IPtr<Handler> target;
        {
            const juce::ScopedLock guard(handlerLock);
            if (!pendingConfirmation.exchange(false, std::memory_order_acq_rel)) return;
            if (!playState.load(std::memory_order_relaxed)) target = handler;
        }
        // Never hold a lock across the host callback. No transport command is issued.
        if (target) target->restartComponent(Steinberg::Vst::kLatencyChanged);
    }
    // CLAP latency.get() must remain stable until reactivation. Let the
    // bundled adapter request a restart on the message thread, once per edit.
    int pendingDelay = -1;
    double delaySinceMs = 0;
    bool restartSent = false;
    void serviceClapTiming() {
        if (!is_clap || !is_clap_active.load()) return;
        const double sr = rate.load();
        const int look10 = juce::jlimit(0, 400, (int)std::floor(10.0 * paramToEngine(185) + 0.5));
        const bool wantLive = paramToEngine(151) < 0.5f;
        const bool focus = paramToEngine(282) < 0.5f;
        // The same rule as ft_release_delay() in the script. tests/clap_delay.cpp compares the two.
        const int desired = wantLive ? 0 :
            (focus ? (sr >= 88200.0 ? 2048 : 1024) : 0)
            + juce::jmin(16383, (int)std::floor(0.001 * sr * (look10 * 0.1) + 0.5));
        if (desired == getLatencySamples()) { pendingDelay = -1; restartSent = false; return; }
        const auto now = juce::Time::getMillisecondCounterHiRes();
        if (pendingDelay != desired) {
            pendingDelay = desired;
            delaySinceMs = now;
            restartSent = false;
        }
        if (restartSent || now - delaySinceMs < 120.0) return;
        if (!wantLive && playState.load(std::memory_order_relaxed)) return;
        restartSent = true;
        updateHostDisplay(ChangeDetails().withLatencyChanged(true));
    }
    void serviceEngine() override {
        confirmStoppedDelay();
        serviceClapTiming();
        const auto s = swap.service();
        ui = static_cast<Core*>(s.ui);
        if (s.event == sfs::EngineSwap::Event::started || s.event == sfs::EngineSwap::Event::swapped) {
            const juce::ScopedLock guard(idLock);
            running = ui->id;
            runningVersion = ui->version;
            runningBundled = ui->isBundled;
            if (offered == running) offered = {};
        }
        if (s.event == sfs::EngineSwap::Event::swapped) {
            log("engine " + ui->version + " running (" + juce::String(s.direct ? "swapped while idle" : "crossfaded") + ")");
            if (s.latency != lastReportedLatency) {
                lastReportedLatency = s.latency;
                setLatencySamples(s.latency);
                updateHostDisplay(ChangeDetails().withLatencyChanged(true));
                latencyChangedBySwap.store(true, std::memory_order_relaxed);
            } else if (s.direct) {
                setLatencySamples(s.latency);
            }
        }
        if (s.event == sfs::EngineSwap::Event::stale) {
            {
                const juce::ScopedLock guard(idLock);
                offered = {};
            }
            hub->rebuild(this);
        }
    }

    friend class Editor;
};

class Editor final : public juce::AudioProcessorEditor, private juce::Timer {
    struct FontBytes {
        const void* reg = nullptr; size_t regSz = 0;
        const void* bold = nullptr; size_t boldSz = 0;
        explicit FontBytes(const Shaper& p) {
            if (auto* c = p.uiCore(); c && c->api() && c->api()->bundled_font) {
                reg = c->api()->bundled_font(0, &regSz);
                bold = c->api()->bundled_font(1, &boldSz);
            }
        }
    };
    Shaper& owner;
    FontBytes fonts;
    sfs::SfsLookAndFeel lookAndFeel;
    UpdatePanel about;
    FeedbackPanel feedback;
    juce::Image image;
    int x = -1, y = -1, mods = 0, buttons = 0;
    int updateState = 0;
    bool menuOpen = false;
    Core* lastUiCore = nullptr;
    const bool hostIsReaper = runningInReaper();
    std::array<bool, count> touching{};
    bool wasTurning = false;
    unsigned seenLoads = owner.stateLoads.load();

    void draw(double wheel = 0) {
        if (!image.isValid()) return;
        auto* core = owner.uiCore();
        if (!core || !core->handle || !core->api()) return;
        auto* api = core->api();
        juce::Image::BitmapData pixels(image, juce::Image::BitmapData::readWrite);
        sfs_gfx_cfg gc{};
        gc.user_data = this;
        gc.show_menu = [](void* context, const sfs_menu_item* items, uint32_t itemCount, int32_t mx, int32_t my) {
            auto* self = static_cast<Editor*>(context);
            if (!self || !items || itemCount == 0) return;
            if (juce::Desktop::getInstance().getDisplays().displays.isEmpty()) return;   // JUCE opens no menu without a screen, it crashes
            self->about.setVisible(false);
            self->feedback.setVisible(false);
            self->menuOpen = true;
            juce::PopupMenu menu;
            menu.setLookAndFeel(&self->lookAndFeel);
            for (uint32_t i = 0; i < itemCount; ++i) {
                const auto& item = items[i];
                if (item.opcode == SFS_MENU_SEPARATOR) menu.addSeparator();
                else if (item.opcode == SFS_MENU_ITEM)
                    menu.addItem((int)item.id, juce::String::fromUTF8(item.name ? item.name : ""),
                                 !(item.flags & SFS_MENU_FLAG_DISABLED),
                                 (item.flags & SFS_MENU_FLAG_CHECKED) != 0);
            }
            const auto anchor = self->localPointToGlobal(juce::Point<int>(
                juce::jlimit(0, juce::jmax(1, self->getWidth() - 1), (int)mx),
                juce::jlimit(0, juce::jmax(1, self->getHeight() - 1), (int)my)));
            juce::Component::SafePointer<Editor> editor(self);
            menu.showMenuAsync(juce::PopupMenu::Options()
                .withParentComponent(self)
                .withTargetComponent(self)
                .withTargetScreenArea(juce::Rectangle<int>(1, 1).withPosition(anchor)),
                [editor](int value) {
                    if (!editor) return;
                    editor->menuOpen = false;
                    if (value > 0)
                        if (auto* c = editor->owner.uiCore())
                            c->setVar("native_result", (double)value);
                    editor->draw();
                });
        };
        gc.pixels = pixels.data;
        gc.pixel_width = (uint32_t)pixels.width;
        gc.pixel_height = (uint32_t)pixels.height;
        gc.pixel_stride = (uint32_t)pixels.lineStride;
        gc.scale_factor = 1.0;

        if (core != lastUiCore) {
            lastUiCore = core;
            core->setVar("font_ready", 0.0);
            core->setVar("repaint", 1.0);
        }
        core->setVar("carved", owner.carvedView.load() ? 1.0 : 0.0);
        core->setVar("native_update_state", (double)updateState);
        core->setVar("native_update_dot", (updateState == 1 || updateState == 2) ? 1.0 : 0.0);
        core->setVar("native_host_reaper", hostIsReaper ? 1.0 : 0.0);
        core->setVar("native_about_open", (about.isVisible() || feedback.isVisible()) ? 1.0 : 0.0);
        core->setVar("native_menu_open", menuOpen ? 1.0 : 0.0);
        // The script repairs an undo in the rest after a wheel turn, and must know that the host has loaded a state in it.
        // The mark stays until the turn ends: the values of a CLAP arrive a little later than its state.
        const unsigned loads = owner.stateLoads.load();
        if (!wasTurning) core->setVar("state_read", 0.0);
        else if (loads != seenLoads) core->setVar("state_read", 1e300);
        seenLoads = loads;
        core->setVar("speed_curve", (double)owner.speedCurve.load());
        core->setVar("sharp_curve", (double)owner.sharpCurve.load());
        core->setVar("depth_curve", (double)owner.depthCurve.load());
        const juce::uint32 oldShapes = owner.oldShapes.load();
        core->setVar("old_shapes", (double)oldShapes);
        const double last = owner.lastAudioMs.load(std::memory_order_relaxed);
        core->setVar("native_audio_idle", (last > 0.0 && juce::Time::getMillisecondCounterHiRes() - last > 300.0) ? 1.0 : 0.0);

        api->gfx_setup(core->handle, &gc);
        const bool checking = menuOpen
                           || (about.isVisible() && about.isMouseOverOrDragging(true))
                           || (feedback.isVisible() && feedback.isMouseOverOrDragging(true));
        api->gfx_update_mouse(core->handle, (uint32_t)mods, checking ? -1 : x, checking ? -1 : y, (uint32_t)buttons, wheel, 0.0);
        std::array<double, count> before;
        for (int i = 0; i < count; ++i) before[(size_t)i] = api->get_param(core->handle, (uint32_t)i);
        api->gfx_run(core->handle);

        if (double sc = 0; core->getVarIf("speed_curve", sc) && (int)std::lround(sc) != owner.speedCurve.load())
            owner.speedCurve.store(juce::jlimit(1, 3, (int)std::lround(sc)));
        bool sharpUpgraded = false;
        if (double shc = 0; core->getVarIf("sharp_curve", shc)) {
            const int cur = juce::jlimit(1, 3, (int)std::lround(shc));
            if (cur != owner.sharpCurve.load()) {
                owner.sharpCurve.store(cur);
                sharpUpgraded = true;
            }
        }
        if (double dc = 0; core->getVarIf("depth_curve", dc) && (int)std::lround(dc) != owner.depthCurve.load())
            owner.depthCurve.store(juce::jlimit(1, 3, (int)std::lround(dc)));
        if (double cv = 0; core->getVarIf("carved", cv)) owner.carvedView.store(cv > .5);
        // Before the values below, so the sound never sees a new shelf on a point still marked as old.
        if (double os = 0; core->getVarIf("old_shapes", os) && os != (double)oldShapes)
            owner.oldShapes.store((juce::uint32)std::llround(os));

        bool ended = false;
        for (int i = 0; i < count; ++i) {
            auto* p = owner.params[(size_t)i];
            const float v = (float)api->get_param(core->handle, (uint32_t)i);
            const float curEng = owner.paramToEngine(i);
            if ((v != (float)before[(size_t)i] || (i == 7 && sharpUpgraded)) && v != curEng) {
                if (!touching[(size_t)i]) p->beginChangeGesture();
                touching[(size_t)i] = true;
                const float norm = (i == 7 && owner.sharpCurve.load() == 1)
                    ? juce::jlimit(0.0f, 1.0f, v / 125.0f)
                    : p->convertTo0to1(v);
                p->setValueNotifyingHost(norm);
            } else if (buttons && touching[(size_t)i]) {
                // REAPER ends an edit when nothing arrives for a moment. A rest within a drag is still the same drag.
                p->setValueNotifyingHost(p->convertTo0to1(p->get()));
            }
            if (!buttons && touching[(size_t)i]) {
                p->endChangeGesture();
                touching[(size_t)i] = false;
                ended = true;
            }
        }
        // The notches of one wheel turn stay one step, which REAPER joins by itself.
        double turning = 0;
        core->getVarIf("wheel_active", turning);
        const bool turned = std::exchange(wasTurning, turning != 0) && turning == 0;
        if ((ended && wheel == 0 && turning == 0) || (turned && owner.hostUndo.onClapTake())) owner.hostUndo.listEdit();
        if (double action = 0; core->getVarIf("native_about", action) && action != 0.0) {
            core->setVar("native_about", 0.0);
            if (menuOpen) juce::PopupMenu::dismissAllActiveMenus();
            feedback.setVisible(false);
            if (action >= 1.5) {
                about.setVisible(true);
                about.toFront(true);
                const auto st = about.updater().snapshot().state;
                using S = sfs::Updater::State;
                if (st == S::idle || st == S::current || st == S::failed)
                    about.updater().check();
            } else {
                about.setVisible(action > 0.0 ? !about.isVisible() : false);
                if (about.isVisible()) about.toFront(true);
            }
        }
        if (double sc = 0; core->getVarIf("native_scale", sc) && sc >= 0.5 && sc <= 2.5) {
            core->setVar("native_scale", 0.0);
            const int nw = juce::jlimit(minW, maxW, (int)std::lround(defaultW * sc));
            const int nh = juce::jlimit(minH, maxH, (int)std::lround(defaultH * sc));
            if (nw != getWidth() || nh != getHeight())
                setSize(nw, nh);
        }
        repaint();
    }
    void timerCallback() override {
        updateState = about.refresh();
        draw();
       #if JUCE_LINUX
        juce::MessageManager::callAsync(handleKeptEvents);   // not from here: an event may close this window
       #endif
    }
    void pointer(const juce::MouseEvent& e) {
        x = e.x; y = e.y;
        buttons = (e.mods.isLeftButtonDown() ? SFS_BTN_LEFT : 0)
                | (e.mods.isRightButtonDown() ? SFS_BTN_RIGHT : 0);
        mods = (e.mods.isShiftDown() ? SFS_MOD_SHIFT : 0) | ((e.mods.isCtrlDown() || e.mods.isCommandDown()) ? SFS_MOD_CTRL : 0)
             | (e.mods.isAltDown() ? SFS_MOD_ALT : 0);
    }
public:
    explicit Editor(Shaper& p)
        : AudioProcessorEditor(p), owner(p), fonts(p),
          lookAndFeel(fonts.reg, fonts.regSz, fonts.bold, fonts.boldSz),
          about([&p] { return p.engineText(); },
                [&p] { return p.runningVersionText(); },
                [&p] { return p.swapChangedLatency(); },
                [this] { feedback.openWith(owner.feedbackDraft()); },
                lookAndFeel),
          feedback(lookAndFeel) {
        setLookAndFeel(&lookAndFeel);
        addChildComponent(about);
        addChildComponent(feedback);
        if (about.updater().checkOnOpen() && about.updater().snapshot().state == sfs::Updater::State::idle)
            about.updater().check();
        updateState = about.refresh();
        setWantsKeyboardFocus(true);
        const int w = p.editorW.load(), h = p.editorH.load();  // resized() below records every size
        setResizable(true, true);
        setResizeLimits(minW, minH, maxW, maxH);
        setSize(w, h);
        startTimerHz(30);
    }
    ~Editor() override {
        stopTimer();
        juce::PopupMenu::dismissAllActiveMenus();
        setLookAndFeel(nullptr);
        for (int i = 0; i < count; ++i)
            if (touching[(size_t)i]) owner.params[(size_t)i]->endChangeGesture();
        if (auto* c = owner.uiCore(); c && c->handle && c->api()) {
            sfs_gfx_cfg empty{};
            c->api()->gfx_setup(c->handle, &empty);
        }
    }
    void resized() override {
        const int w = getWidth(), h = getHeight();
        owner.editorW = w;
        owner.editorH = h;
        image = juce::Image(juce::Image::ARGB, w, h, true, juce::SoftwareImageType());
        const int pw = juce::jmin(488, w - 16), ph = juce::jmin(304, h - 56);
        about.setBounds(juce::jmax(8, w - pw - 8), 46, pw, ph);
        const int fw = juce::jmin(560, w - 16), fh = juce::jmin(480, h - 52);
        feedback.setBounds((w - fw) / 2, juce::jmax(40, (h - fh) / 2), fw, fh);
        draw();
    }
    void paint(juce::Graphics& g) override {
        g.fillAll(juce::Colours::black);
        g.drawImageAt(image, 0, 0);
    }
    void mouseMove(const juce::MouseEvent& e) override { pointer(e); }
    void mouseDrag(const juce::MouseEvent& e) override { pointer(e); }
    void mouseExit(const juce::MouseEvent&) override {
        if (!buttons) { x = -1; y = -1; mods = 0; draw(); }
    }
    void mouseDown(const juce::MouseEvent& e) override {
        if (feedback.isVisible() && !feedback.getBounds().contains(e.getPosition())) {
            feedback.setVisible(false);
            pointer(e);
            buttons = 0;
            draw();
            return;
        }
        if (about.isVisible() && !about.getBounds().contains(e.getPosition())) {
            about.setVisible(false);
            pointer(e);
            buttons = 0;
            draw();
            return;
        }
        if (auto* peer = getPeer()) peer->grabFocus();
        grabKeyboardFocus();
        pointer(e);
        draw();
    }
    void mouseUp(const juce::MouseEvent& e) override {
        // JUCE reports the modifiers from immediately before release.
        pointer(e);
        buttons = 0;
        draw();
        if (auto* c = owner.uiCore()) {
            double en = 0;
            if (c->getVarIf("entry", en) && en != 0.0) {
                if (auto* peer = getPeer()) peer->grabFocus();
                grabKeyboardFocus();
            }
        }
    }
    void mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& w) override {
        pointer(e); draw(w.deltaY > 0 ? 1 : -1);
    }
    bool keyPressed(const juce::KeyPress& k) override {
        const auto m = k.getModifiers();
        const uint32_t kmod = (m.isShiftDown() ? SFS_MOD_SHIFT : 0)
                            | (m.isCtrlDown() || m.isCommandDown() ? SFS_MOD_CTRL : 0)
                            | (m.isAltDown() ? SFS_MOD_ALT : 0);
        if (k.isKeyCode(juce::KeyPress::escapeKey) && feedback.isVisible()) {
            feedback.setVisible(false);
            return true;
        }
        if (feedback.isVisible()) return false;
        if (k.isKeyCode(juce::KeyPress::escapeKey) && about.isVisible()) {
            about.setVisible(false);
            return true;
        }
        uint32_t key = 0;
        if (k.isKeyCode(juce::KeyPress::deleteKey)) key = SFS_KEY_DELETE;
        else if (k.isKeyCode(juce::KeyPress::backspaceKey)) key = SFS_KEY_BACKSPACE;
        else if (k.isKeyCode(juce::KeyPress::escapeKey)) key = SFS_KEY_ESCAPE;
        else if (k.isKeyCode(juce::KeyPress::returnKey)) key = 13;
        else if (k.isKeyCode(juce::KeyPress::tabKey)) key = 9;
        else if (k.isKeyCode(juce::KeyPress::leftKey)) key = SFS_KEY_LEFT;
        else if (k.isKeyCode(juce::KeyPress::rightKey)) key = SFS_KEY_RIGHT;
        else if (k.isKeyCode(juce::KeyPress::upKey)) key = SFS_KEY_UP;
        else if (k.isKeyCode(juce::KeyPress::downKey)) key = SFS_KEY_DOWN;
        else {
            auto ch = k.getTextCharacter();
            if (!ch) ch = k.getKeyCode();
            if (ch <= 0 || ch > 127) return false;
            key = (uint32_t)ch;
        }
        auto* c = owner.uiCore();
        double en = 0;
        const bool typing = c && c->getVarIf("entry", en) && en != 0.0;
        if (!typing && key == ' ') return false;
        if (c && c->handle && c->api()) {
            c->api()->gfx_add_key(c->handle, kmod, key, 1);
            c->api()->gfx_add_key(c->handle, kmod, key, 0);
        }
        draw();
        return true;
    }
};
juce::AudioProcessorEditor* Shaper::createEditor() { return new Editor(*this); }

// Stands in when no engine can be loaded (a full disk or a read-only settings folder at the first start): an exception
// from createPluginFilter would end the host. Sound passes unchanged and the project keeps the settings it came with.
class WithoutEngine final : public juce::AudioProcessor {
public:
    explicit WithoutEngine(juce::String reason) : AudioProcessor(BusesProperties()
          .withInput("Input", juce::AudioChannelSet::stereo(), true)
          .withInput("Key", juce::AudioChannelSet::stereo(), false)
          .withOutput("Output", juce::AudioChannelSet::stereo(), true)), why(std::move(reason)) {}

    const juce::String getName() const override { return "Spectral Temper"; }
    bool isBusesLayoutSupported(const BusesLayout& l) const override {
        const auto stereo = juce::AudioChannelSet::stereo();
        return l.getMainInputChannelSet() == stereo && l.getMainOutputChannelSet() == stereo
            && (l.inputBuses.size() < 2 || l.inputBuses[1].isDisabled() || l.inputBuses[1] == stereo);
    }
    void prepareToPlay(double, int) override {}
    void releaseResources() override {}
    bool supportsDoublePrecisionProcessing() const override { return true; }
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override {}
    void processBlock(juce::AudioBuffer<double>&, juce::MidiBuffer&) override {}
    bool hasEditor() const override { return true; }
    juce::AudioProcessorEditor* createEditor() override {
        struct Message final : juce::AudioProcessorEditor {
            juce::String text;
            Message(juce::AudioProcessor& p, juce::String t) : AudioProcessorEditor(p), text(std::move(t)) { setSize(560, 200); }
            void paint(juce::Graphics& g) override {
                g.fillAll(juce::Colours::black);
                g.setColour(juce::Colours::white);
                g.drawFittedText(text, getLocalBounds().reduced(24), juce::Justification::centred, 8);
            }
        };
        return new Message(*this, "Spectral Temper could not start its engine, so the sound passes unchanged. The settings of this project are kept.\n\n"
                                  "Make room on the disk, check that your settings folder can be written, and restart the host.\n\n" + why);
    }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return "Init"; }
    void changeProgramName(int, const juce::String&) override {}
    void getStateInformation(juce::MemoryBlock& block) override { block = kept; }
    void setStateInformation(const void* data, int bytes) override { kept.replaceAll(data, (size_t)bytes); }

private:
    juce::String why;
    juce::MemoryBlock kept;
};

}  // namespace
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() {
    try {
        return new Shaper();
    } catch (const std::exception& e) {
        log(juce::String::fromUTF8(e.what()));
        return new WithoutEngine(juce::String::fromUTF8(e.what()));
    }
}
