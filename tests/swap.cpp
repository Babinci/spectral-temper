// SPDX-License-Identifier: GPL-3.0-or-later
// In-place engine updates without the DSP: EngineSwap with fake engines (gain and
// delay), EngineStore and the engine header, and EngineHub reaching every client.
#if defined(__linux__)
#include <csignal>
#include <sys/resource.h>
#endif
#include <juce_events/juce_events.h>
#include "EngineHub.h"
#include "EngineStore.h"
#include "EngineSwap.h"
#include <cmath>
#include <cstring>
#include <limits>
#include <iostream>
#include <thread>

using namespace sfs;
static int failures = 0;
#define EXPECT(c) do { if (!(c)) { std::cerr << "Failure line " << __LINE__ << ": " #c "\n"; ++failures; } } while (0)

// out = gain * in delayed by `delay` samples; deterministic, so two of them fed the
// same history produce the same samples.
struct Fake final : SwapCore {
    double gain;
    int delay;
    std::vector<double> line;
    size_t at = 0;
    int* alive;
    Fake(double g, int d, int* counter) : gain(g), delay(d), line((size_t)d + 1, 0.0), alive(counter) { ++*alive; }
    ~Fake() override { --*alive; }
    template <class T> void run(const T* const* in, T* const* out, int frames) {
        for (int i = 0; i < frames; ++i) {
            const double l = in[0][i];
            line[at % line.size()] = l;
            const double y = line[(at + line.size() - (size_t)delay) % line.size()];
            ++at;
            out[0][i] = out[1][i] = (T)(gain * y);
        }
    }
    void process(const float* const* in, float* const* out, int, int n) override { run(in, out, n); }
    void process(const double* const* in, double* const* out, int, int n) override { run(in, out, n); }
    int latency() override { return delay; }
};

// The history ring keeps float samples (input precision of most hosts), so a pre-rolled copy
// matches the running engine to float rounding, not bit for bit.
static double maxDiff(const std::vector<double>& a, const std::vector<double>& b) {
    double d = a.size() == b.size() ? 0 : 1e9;
    for (size_t i = 0; i < std::min(a.size(), b.size()); ++i) d = std::max(d, std::abs(a[i] - b[i]));
    return d;
}

// An engine whose sound depends on where it is in its 16384-sample ring, which it may restart
// (as the real engine does on a Resolution change). Its pre-rolled copy must line up with it.
struct Ringed final : SwapCore {
    int64_t pos = 0;
    int* alive;
    explicit Ringed(int* counter) : alive(counter) { ++*alive; }
    ~Ringed() override { --*alive; }
    template <class T> void run(const T* const* in, T* const* out, int frames) {
        for (int i = 0; i < frames; ++i, ++pos)
            out[0][i] = out[1][i] = (T)(in[0][i] * ((pos & 16383) < 8192 ? 1.0 : 0.5));
    }
    void process(const float* const* in, float* const* out, int, int n) override { run(in, out, n); }
    void process(const double* const* in, double* const* out, int, int n) override { run(in, out, n); }
    int latency() override { return 0; }
    int64_t phase() override { return pos & 16383; }
};

static double signal(int64_t n) { return 0.5 * std::sin(0.013 * (double)n) + 0.25 * std::sin(0.31 * (double)n + 1.0); }

struct Rig {
    EngineSwap swap;
    int alive = 0;
    int64_t t = 0;
    std::vector<double> out;
    Rig(double gain = 1, int delay = 64) { swap.prepare(48000, 256, std::make_unique<Fake>(gain, delay, &alive)); }
    // One host block of 256; returns the reported delay.
    int block(bool playing = true) {
        std::vector<double> l(256), r(256);
        for (int i = 0; i < 256; ++i) l[(size_t)i] = r[(size_t)i] = signal(t + i);
        double* io[2] = {l.data(), r.data()};
        const int d = swap.process(io, 2, 256, playing, [](SwapCore&) {});
        out.insert(out.end(), l.begin(), l.end());
        t += 256;
        return d;
    }
    void offer(double gain, int delay) {
        auto c = std::make_unique<Fake>(gain, delay, &alive);
        const auto fed = swap.preroll(*c, [](SwapCore&) {});
        EXPECT(fed == t);
        EXPECT(swap.offerCore(std::move(c), fed, swap.generation()));
    }
};

static void swapCases() {
    {   // Same engine again: the pre-rolled copy continues sample for sample, through the fade.
        Rig a, ref;
        for (int i = 0; i < 100; ++i) { a.block(); ref.block(); }
        a.offer(1, 64);
        for (int i = 0; i < 3; ++i) { a.block(); ref.block(); }  // it also catches up the blocks since its pre-roll
        for (int i = 0; i < 40; ++i) { a.block(); ref.block(); }
        EXPECT(maxDiff(a.out, ref.out) < 1e-7);
        EXPECT(a.swap.service().event == EngineSwap::Event::swapped);
        EXPECT(a.alive == 1);  // the old engine was handed back and freed by service()
    }
    {   // The running engine restarted its ring after @init: the new one still lines up.
        EngineSwap a, ref;
        int alive = 0;
        a.prepare(48000, 256, std::make_unique<Ringed>(&alive));
        ref.prepare(48000, 256, std::make_unique<Ringed>(&alive));
        std::vector<double> oa, oref;
        int64_t t = 0;
        auto step = [&] {
            std::vector<double> l(256), r(256), l2(256), r2(256);
            for (int i = 0; i < 256; ++i) l[(size_t)i] = r[(size_t)i] = l2[(size_t)i] = r2[(size_t)i] = signal(t + i);
            double* io[2] = {l.data(), r.data()};
            double* io2[2] = {l2.data(), r2.data()};
            a.process(io, 2, 256, true, [](SwapCore&) {});
            ref.process(io2, 2, 256, true, [](SwapCore&) {});
            oa.insert(oa.end(), l.begin(), l.end());
            oref.insert(oref.end(), l2.begin(), l2.end());
            t += 256;
        };
        for (int i = 0; i < 37; ++i) step();
        static_cast<Ringed*>(a.active())->pos = 0;    // a restart 37 blocks after @init
        static_cast<Ringed*>(ref.active())->pos = 0;
        for (int i = 0; i < 400; ++i) step();
        auto c = std::make_unique<Ringed>(&alive);
        const auto fed = a.preroll(*c, [](SwapCore&) {});
        EXPECT(a.offerCore(std::move(c), fed, a.generation()));
        for (int i = 0; i < 300; ++i) step();
        EXPECT(maxDiff(oa, oref) < 1e-7);
        EXPECT(a.service().event == EngineSwap::Event::swapped);
    }
    {   // A louder engine: a 50 ms raised-cosine crossfade, no step larger than the signal's own.
        Rig a;
        for (int i = 0; i < 50; ++i) a.block();
        const size_t from = a.out.size();
        a.offer(2, 64);
        for (int i = 0; i < 30; ++i) a.block();
        double worst = 0, own = 0;
        for (size_t i = from + 1; i < a.out.size(); ++i) worst = std::max(worst, std::abs(a.out[i] - a.out[i - 1]));
        for (int64_t n = 1; n < 20000; ++n) own = std::max(own, 2 * std::abs(signal(n - 64) - signal(n - 65)));
        EXPECT(worst <= own * 1.02);
        const size_t fade = 2400;  // 50 ms at 48 kHz
        EXPECT(std::abs(a.out[from + fade + 10] - 2 * signal((int64_t)(from + fade + 10) - 64)) < 1e-12);
        EXPECT(std::abs(a.out[from + fade / 2] - 1.5 * signal((int64_t)(from + fade / 2) - 64)) < 1e-3);
    }
    {   // A different delay waits while playing, then goes in once stopped.
        Rig a;
        for (int i = 0; i < 50; ++i) a.block();
        a.offer(1, 128);
        for (int i = 0; i < 20; ++i) EXPECT(a.block(true) == 64);
        auto s = a.swap.service();
        EXPECT(s.held && s.event == EngineSwap::Event::none);
        a.block(false);  // stopped, but its pre-roll is old: service() asks for a fresh one
        s = a.swap.service();
        EXPECT(s.event == EngineSwap::Event::stale && a.alive == 1);
        a.offer(1, 128);
        EXPECT(a.block(false) == 64);  // crossfading: the old delay until the fade ends
        for (int i = 0; i < 12; ++i) a.block(false);
        EXPECT(a.block(false) == 128);
        EXPECT(a.swap.service().event == EngineSwap::Event::swapped);
    }
    {   // No audio running after a stop: the message thread swaps directly.
        Rig a;
        for (int i = 0; i < 10; ++i) a.block();
        a.block(false);
        a.offer(3, 32);
        juce::Thread::sleep(450);
        const auto s = a.swap.service();
        EXPECT(s.event == EngineSwap::Event::swapped && s.direct && s.latency == 32);
        EXPECT(a.swap.active()->latency() == 32 && a.alive == 1);
    }
    {   // A host that stalls while playing: the same delay swaps directly, a new delay waits.
        Rig a, b;
        a.block(true);
        b.block(true);
        a.offer(3, 64);
        b.offer(3, 32);
        juce::Thread::sleep(450);
        EXPECT(a.swap.service().event == EngineSwap::Event::swapped);
        EXPECT(b.swap.service().event == EngineSwap::Event::none && b.swap.active()->latency() == 64);
    }
    {   // An engine built before the host re-prepared is refused.
        Rig a;
        a.block();
        auto c = std::make_unique<Fake>(1, 64, &a.alive);
        const int gen = a.swap.generation();
        a.swap.prepare(44100, 512);
        EXPECT(!a.swap.offerCore(std::move(c), 0, gen));
        a.swap.service();
        EXPECT(a.alive == 1);
    }
    {   // Offered while the audio thread runs flat out (worker thread as in the plug-in).
        Rig a, ref;
        std::atomic<bool> stop{false};
        int swaps = 0;
        std::thread audio([&] { while (!stop) { a.block(); juce::Thread::sleep(1); } });
        juce::Thread::sleep(30);
        for (int k = 0; k < 20; ++k) {
            auto c = std::make_unique<Fake>(1, 64, &a.alive);
            auto fed = a.swap.preroll(*c, [](SwapCore&) {});
            EXPECT(fed > 0);
            a.swap.offerCore(std::move(c), fed, a.swap.generation());
            for (int w = 0; w < 200 && a.swap.pending(); ++w) juce::Thread::sleep(2);
            if (a.swap.service().event != EngineSwap::Event::none) ++swaps;
        }
        stop = true;
        audio.join();
        while ((int64_t)ref.out.size() < (int64_t)a.out.size()) ref.block();
        const double d = maxDiff(a.out, ref.out);
        EXPECT(d < 1e-7);
        EXPECT(swaps >= 18);
        std::cout << "threaded: " << swaps << " swaps in " << a.out.size() << " samples, largest difference from no swap "
                  << (d > 0 ? 20 * std::log10(d) : -400.0) << " dBFS\n";
    }
}

static void storeCases(const juce::File& baseLib, const juce::File& newLib, const juce::File& badAbiLib,
                       const juce::String& baseVer, const juce::String& newVer) {
    const auto dir = juce::File::createTempFile("sfs-engines");
    EngineStore store(dir);

    juce::MemoryBlock baseData, newData, badAbiData;
    EXPECT(baseLib.loadFileAsData(baseData) && baseData.getSize() > 100000);
    EXPECT(newLib.loadFileAsData(newData) && newData.getSize() > 100000);
    EXPECT(badAbiLib.loadFileAsData(badAbiData) && badAbiData.getSize() > 100000);
    const auto baseSha = juce::SHA256(baseData).toHexString();
    const auto newSha = juce::SHA256(newData).toHexString();
    const auto badAbiSha = juce::SHA256(badAbiData).toHexString();

    EXPECT(!store.load(SFS_SHIM_ABI));
    EXPECT(store.install(baseData, "00" + baseSha.substring(2)).result.failed());
    juce::MemoryBlock junk(2048, true);
    EXPECT(store.install(junk, juce::SHA256(junk).toHexString()).result.failed());
    // Wrong shim ABI is rejected with abiMismatch = true so Updater falls back to full package.
    const auto badRes = store.install(badAbiData, badAbiSha, SFS_SHIM_ABI);
    EXPECT(badRes.result.failed() && badRes.abiMismatch && badRes.shimAbi == 99);

    const auto before = store.stamp();
    const auto okBase = store.install(baseData, baseSha, SFS_SHIM_ABI);
    EXPECT(okBase.result.wasOk() && okBase.version.text == baseVer);
    EXPECT(store.stamp() != before);
    auto got = store.load(SFS_SHIM_ABI);
    EXPECT(got && got->version.text == baseVer && got->sha256 == baseSha && got->file.existsAsFile());
    juce::String why;
    EXPECT(!store.load(SFS_SHIM_ABI + 1, &why) && why.contains("newer plug-in"));
    got->file.appendText("x");
    EXPECT(!store.load(SFS_SHIM_ABI, &why) && why.contains("damaged"));

    // Installing a newer real shared library keeps current + previous and loads cleanly.
    EXPECT(store.install(baseData, baseSha, SFS_SHIM_ABI).result.wasOk());
    const auto okNew = store.install(newData, newSha, SFS_SHIM_ABI);
    EXPECT(okNew.result.wasOk() && okNew.version.text == newVer);
    auto gotNew = store.load(SFS_SHIM_ABI);
    EXPECT(gotNew && gotNew->version.text == newVer && gotNew->sha256 == newSha);
    EXPECT(dir.getChildFile(baseVer.replaceCharacter('+', '_')).isDirectory());

    // Installing three versions (using cross-OS metadata path) prunes older than previous.
    const Os otherOs = (thisOs == Os::Windows) ? Os::Linux : Os::Windows;
    for (auto v : {"1.0.0-beta.20", "1.0.0-beta.21", "1.0.0-beta.22"}) {
        juce::MemoryBlock blob(4096, true);
        blob.copyFrom(v, 0, std::strlen(v));
        const auto res = store.install(blob, juce::SHA256(blob).toHexString(), SFS_SHIM_ABI, otherOs, v);
        EXPECT(res.result.wasOk());
    }
    EXPECT(store.load(SFS_SHIM_ABI)->version.text == "1.0.0-beta.22");
    EXPECT(dir.getChildFile("1.0.0-beta.21").isDirectory() && !dir.getChildFile("1.0.0-beta.20").exists());
    dir.deleteRecursively();
}

// A full disk: the write stops half-way. A file-size limit gives the same short write without filling a disk.
#if JUCE_LINUX
struct SmallDisk {
    rlimit was{};
    explicit SmallDisk(size_t bytes) {
        std::signal(SIGXFSZ, SIG_IGN);
        getrlimit(RLIMIT_FSIZE, &was);
        rlimit now{(rlim_t)bytes, was.rlim_max};
        setrlimit(RLIMIT_FSIZE, &now);
    }
    ~SmallDisk() { setrlimit(RLIMIT_FSIZE, &was); }
};
static void fullDiskCases(const juce::File& baseLib, const juce::File& newLib) {
    const auto dir = juce::File::createTempFile("sfs-full");
    EngineStore store(dir);
    juce::MemoryBlock base, next;
    EXPECT(baseLib.loadFileAsData(base) && newLib.loadFileAsData(next));
    EXPECT(store.install(base, juce::SHA256(base).toHexString()).result.wasOk());
    const auto before = store.stamp();
    for (size_t room : {(size_t)0, (size_t)100, next.getSize() / 4, next.getSize() / 2, next.getSize() - 4096}) {
        const SmallDisk small(room);
        const auto out = store.install(next, juce::SHA256(next).toHexString());
        EXPECT(out.result.failed() && !out.abiMismatch && out.result.getErrorMessage().contains("write"));
        EXPECT(store.stamp() == before && store.load(SFS_SHIM_ABI).has_value());
        EXPECT(dir.findChildFiles(juce::File::findFiles, false, "probe-*").isEmpty());
    }
    // The CLAP unpacks its own engine at the first start.
    juce::MemoryOutputStream gz;
    {
        juce::GZIPCompressorOutputStream z(gz, 1, juce::GZIPCompressorOutputStream::windowBitsGZIP);
        z.write(base.getData(), base.getSize());
    }
    const auto sha = juce::SHA256(base).toHexString();
    const auto fresh = dir.getChildFile("fresh");
    const auto unpack = [&](juce::String& why) {
        return resolveBundledEngineFile(dir.getChildFile("nowhere/x.clap"), fresh, "engine-test.so",
                                        (const unsigned char*)gz.getData(), gz.getDataSize(), sha.toRawUTF8(), &why);
    };
    for (size_t room : {(size_t)100, base.getSize() / 2, base.getSize() - 4096}) {
        const SmallDisk small(room);
        juce::String why;
        const auto file = unpack(why);
        if (file != juce::File{}) loadEngineLib(file, "bundled", SFS_SHIM_ABI, &why);   // what the plug-in does next
        EXPECT(file == juce::File{} && why.contains("write"));
    }
    juce::String why;
    EXPECT(unpack(why).getSize() == (juce::int64)base.getSize());   // room again: it works without a repair
    dir.deleteRecursively();
}
#endif

struct Ear final : SwapCore {
    std::vector<double> heard;
    template <class T> void hear(const T* const* in, int numIn, int n) { for (int c = 0; c < numIn; ++c) heard.insert(heard.end(), in[c], in[c] + n); }
    void process(const float* const* in, float* const*, int numIn, int n) override { hear(in, numIn, n); }
    void process(const double* const* in, double* const*, int numIn, int n) override { hear(in, numIn, n); }
    int latency() override { return 0; }
};
// Damaged input never reaches an engine; everything else does, bit for bit.
template <class T> static void damagedInput() {
    EngineSwap swap;
    auto core = std::make_unique<Ear>();
    auto* ear = core.get();
    swap.prepare(48000, 8, std::move(core));
    const T nan = std::numeric_limits<T>::quiet_NaN(), inf = std::numeric_limits<T>::infinity(), big = std::numeric_limits<T>::max();
    T data[4][8] = {{1, nan, (T).1, inf, -inf, big, -big, (T)-1e6}, {0, (T)-0.0, (T)1e-40, (T)1e6, (T)1.1e6, 15, -15, 1}, {nan, 1, 1, 1, 1, 1, 1, 1}, {1, 1, 1, 1, 1, 1, 1, nan}};
    const std::vector<T> want{1, 0, (T).1, 0, 0, 0, 0, (T)-1e6, 0, (T)-0.0, (T)1e-40, (T)1e6, 0, 15, -15, 1, 0, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 0};
    T* io[4] = {data[0], data[1], data[2], data[3]};
    swap.process(io, 4, 8, true, [](SwapCore&) {});
    const std::vector<double> bits(want.begin(), want.end());
    EXPECT(ear->heard.size() == bits.size() && std::memcmp(ear->heard.data(), bits.data(), bits.size() * sizeof(double)) == 0);
}

// A plug-in is deleted while the worker prepares its engine and asks for another try.
static void removedWhileBuilding() {
    struct Slow final : EngineHub::Client {
        EngineHub& hub;
        juce::WaitableEvent begun;
        std::atomic<int> builds{0};
        explicit Slow(EngineHub& h) : hub(h) {}
        juce::String engineId() const override { return {}; }
        juce::String failedId() const override { return {}; }
        void prepareEngine(const EngineTarget&) override {
            ++builds;
            begun.signal();
            juce::Thread::sleep(100);   // remove() is waiting by now
            hub.rebuild(this);
        }
        void serviceEngine() override {}
    };
    EngineHub::Options o;
    o.store = juce::File::createTempFile("sfs-hub");
    EngineHub hub(o);
    Slow plug(hub);
    hub.add(&plug);
    hub.rebuild(&plug);
    EXPECT(plug.begun.wait(5000));
    hub.remove(&plug);
    const int before = plug.builds;
    juce::Thread::sleep(700);
    EXPECT(plug.builds == before);   // a real plug-in is gone by now
}

// Every open plug-in reads the manifest ten times a second, also while another one installs.
static void manifestAlwaysThere(const juce::File& baseLib, const juce::File& newLib) {
    const auto dir = juce::File::createTempFile("sfs-gap");
    EngineStore store(dir);
    juce::MemoryBlock lib[2];
    EXPECT(baseLib.loadFileAsData(lib[0]) && newLib.loadFileAsData(lib[1]));
    const juce::String sha[2] = {juce::SHA256(lib[0]).toHexString(), juce::SHA256(lib[1]).toHexString()};
    EXPECT(store.install(lib[0], sha[0]).result.wasOk());
    std::atomic<bool> done{false};
    std::atomic<int> missing{0};
    std::thread reader([&] { while (!done) if (store.stamp().isEmpty()) ++missing; });
    for (int i = 1; i <= 60; ++i) EXPECT(store.install(lib[i % 2], sha[i % 2]).result.wasOk());
    done = true;
    reader.join();
    EXPECT(missing == 0);
    dir.deleteRecursively();
}

struct Client final : EngineHub::Client {
    juce::String id = "bundled", failed;
    std::atomic<int> prepared{0};
    juce::String lastTarget;
    bool refuse = false;
    juce::CriticalSection lock;
    juce::String engineId() const override { return id; }
    juce::String failedId() const override { return failed; }
    void prepareEngine(const EngineTarget& t) override {
        const juce::ScopedLock g(lock);
        lastTarget = t.version;
        if (refuse) failed = t.id; else id = t.id;
        ++prepared;
    }
    void serviceEngine() override {}
};

static void hubCases(const juce::File& baseLib, const juce::File& newLib,
                     const juce::String& baseVer, const juce::String& newVer) {
    const auto dir = juce::File::createTempFile("sfs-hub");
    EngineHub::Options o;
    o.shimAbi = SFS_SHIM_ABI;
    o.bundledVersion = baseVer;
    o.bundledFile = baseLib;
    o.store = dir;
    o.intervalMs = 50;
    EngineHub hub(o);
    Client a, b, c;
    c.refuse = true;
    hub.add(&a); hub.add(&b); hub.add(&c);
    auto pump = [](int ms) { juce::MessageManager::getInstance()->runDispatchLoopUntil(ms); };
    pump(200);
    EXPECT(a.prepared == 0 && hub.target().id == "bundled" && hub.target().lib != nullptr);

    // Same or older than bundled: ignored.
    EngineStore store(dir);
    juce::MemoryBlock baseData, newData;
    EXPECT(baseLib.loadFileAsData(baseData) && newLib.loadFileAsData(newData));
    EXPECT(store.install(baseData, juce::SHA256(baseData).toHexString(), SFS_SHIM_ABI).result.wasOk());
    hub.refresh();
    pump(300);
    EXPECT(a.prepared == 0 && hub.target().id == "bundled");

    // Newer engine shared library: loaded via dlopen and delivered to every open client.
    const auto t0 = juce::Time::getMillisecondCounter();
    EXPECT(store.install(newData, juce::SHA256(newData).toHexString(), SFS_SHIM_ABI).result.wasOk());
    while ((a.prepared == 0 || b.prepared == 0) && juce::Time::getMillisecondCounter() - t0 < 2000) pump(20);
    const auto took = juce::Time::getMillisecondCounter() - t0;
    EXPECT(a.prepared == 1 && b.prepared == 1 && a.lastTarget == newVer && took < 1000);
    EXPECT(hub.target().lib != nullptr && !hub.target().isBundled && hub.target().version == newVer);
    pump(300);
    EXPECT(a.prepared == 1 && c.prepared == 1);  // no repeats, and the refusing client is not retried
    hub.remove(&a); hub.remove(&b); hub.remove(&c);
    std::cout << "hub: both clients got the new engine library " << took << " ms after it was installed\n";
    dir.deleteRecursively();
}

int main(int argc, char** argv) {
    if (argc < 6) {
        std::cerr << "usage: sfs_swap <base engine> <new engine> <bad-abi engine> <base ver> <new ver>\n";
        return 2;
    }
    juce::ScopedJuceInitialiser_GUI init;
    swapCases();
    storeCases(juce::File(argv[1]), juce::File(argv[2]), juce::File(argv[3]), argv[4], argv[5]);
    hubCases(juce::File(argv[1]), juce::File(argv[2]), argv[4], argv[5]);
    damagedInput<float>();
    damagedInput<double>();
    removedWhileBuilding();
    manifestAlwaysThere(juce::File(argv[1]), juce::File(argv[2]));
#if JUCE_LINUX
    fullDiskCases(juce::File(argv[1]), juce::File(argv[2]));
#endif
    std::cout << (failures ? "engine swap checks FAILED\n" : "engine swap checks passed: continuity, crossfade, delay waits for stop, idle swap, re-prepare, threaded offers, shared-lib store, hub\n");
    return failures ? 1 : 0;
}
