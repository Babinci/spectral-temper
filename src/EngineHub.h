// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <juce_events/juce_events.h>
#include "EngineLoader.h"
#include "EngineStore.h"
#include <algorithm>
#include <atomic>
#include <deque>
#include <memory>
#include <vector>

// The process-wide list of open instances (one per plug-in module: VST3 and
// CLAP each have their own) and the versioned engine shared library they should
// all run: the newest of the bundled library and the one Update installed.
//
// Each open Core holds a std::shared_ptr<LoadedEngineLib>. When a newer engine
// library is installed, the hub loads the new library and drops its reference
// to the old one; once every open instance finishes its 50 ms crossfade and
// retires its old Core on the message thread, the old LoadedEngineLib refcount
// hits zero and dlclose/FreeLibrary unloads the old library cleanly.
//
// The library that came with the plug-in is the exception (Options::bundledLib):
// a full install moves its file away before the host restarts, and every new
// instance still reads its parameters from it.
namespace sfs {

struct EngineTarget {
    std::shared_ptr<LoadedEngineLib> lib;
    juce::String version, id;  // id: "bundled" or the engine library's SHA-256
    bool isBundled = true;
};

class EngineHub : private juce::Timer, private juce::Thread {
public:
    struct Client {
        virtual ~Client() = default;
        virtual juce::String engineId() const = 0;            // message thread
        virtual juce::String failedId() const = 0;            // last engine that would not load
        virtual void prepareEngine(const EngineTarget&) = 0;  // worker thread
        virtual void serviceEngine() = 0;                     // message thread, ~10 Hz
    };

    struct Options {
        uint32_t shimAbi = SFS_SHIM_ABI;
        juce::String bundledVersion;
        juce::File bundledFile;
        std::shared_ptr<LoadedEngineLib> bundledLib;  // kept open for the life of the module
        juce::File store = EngineStore::defaultFolder();
        int intervalMs = 100;
        // Optional hook for unit tests without real shared libraries.
        std::function<EngineTarget(const EngineStore::Loaded&)> customLoader;
    };

    EngineHub() : EngineHub(defaults()) {}
    explicit EngineHub(Options o) : Thread("Spectral Temper engine swap"), opt(std::move(o)) {
        reload();
        startThread();
        startTimer(opt.intervalMs);
    }
    ~EngineHub() override {
        stopTimer();
        signalThreadShouldExit();
        notify();
        stopThread(-1);
    }

    // Set before the first EngineHub of the process is made (the plug-in does,
    // from its build constants); tests pass Options instead.
    static Options& defaults() { static Options o; return o; }

    EngineTarget target() const {
        const juce::ScopedLock guard(lock);
        return wanted;
    }
    EngineTarget bundledTarget(juce::String* why = nullptr) const {
        const juce::ScopedLock guard(lock);
        if (wanted.lib && wanted.id == "bundled") return wanted;
        juce::String w;
        auto t = loadBundled(w);
        if (why) *why = w;
        return t;
    }
    juce::String loadProblem() const {
        const juce::ScopedLock guard(lock);
        return problem;
    }

    void add(Client* c) {
        const juce::ScopedLock guard(lock);
        clients.push_back(c);
    }
    // Returns once the worker no longer uses `c`.
    void remove(Client* c) {
        {
            const juce::ScopedLock guard(lock);
            clients.erase(std::remove(clients.begin(), clients.end(), c), clients.end());
            queue.erase(std::remove(queue.begin(), queue.end(), c), queue.end());
        }
        const juce::ScopedLock busy(working);
    }

    // Queue `c` for a fresh build of the current target (a stale pre-roll, a new rate).
    void rebuild(Client* c) {
        const juce::ScopedLock guard(lock);
        // The worker can ask for a plug-in that remove() has just taken off the list.
        if (std::find(clients.begin(), clients.end(), c) == clients.end()) return;
        if (std::find(queue.begin(), queue.end(), c) == queue.end()) queue.push_back(c);
        notify();
    }

    // Read the manifest at the next tick even if its time stamp looks unchanged
    // (after Update installed an engine). Any thread.
    void refresh() { forced = true; }

    void timerCallback() override {
        if (forced.exchange(false) || EngineStore(opt.store).stamp() != stamp) {
            reload();
            const auto t = target();
            const juce::ScopedLock guard(lock);
            for (auto* c : clients)
                if (c->engineId() != t.id && c->failedId() != t.id
                    && std::find(queue.begin(), queue.end(), c) == queue.end())
                    queue.push_back(c);
            notify();
        }
        std::vector<Client*> list;
        {
            const juce::ScopedLock guard(lock);
            list = clients;
        }
        for (auto* c : list) c->serviceEngine();
    }

private:
    Options opt;
    mutable juce::CriticalSection lock, working;
    std::vector<Client*> clients;
    std::deque<Client*> queue;
    EngineTarget wanted;
    juce::String stamp, problem;
    std::atomic<bool> forced{false};

    EngineTarget loadBundled(juce::String& why) const {
        if (opt.bundledFile == juce::File{})
            return {nullptr, opt.bundledVersion, "bundled", true};
        if (wanted.lib && wanted.id == "bundled") return wanted;
        auto lib = opt.bundledLib ? opt.bundledLib : loadEngineLib(opt.bundledFile, "bundled", opt.shimAbi, &why);
        if (!lib) return {nullptr, opt.bundledVersion, "bundled", true};
        const auto ver = lib->version;
        return {std::move(lib), ver, "bundled", true};
    }

    void reload() {
        EngineStore store(opt.store);
        const auto s = store.stamp();
        juce::String why;
        EngineTarget t;
        bool pickedInstalled = false;
        if (auto e = store.load(opt.shimAbi, &why)) {
            const auto built = Version::parse(opt.bundledVersion);
            if (!built || *built < e->version) {
                if (wanted.id == e->sha256 && (wanted.lib || opt.customLoader)) {
                    t = wanted;
                    pickedInstalled = true;
                } else if (opt.customLoader) {
                    t = opt.customLoader(*e);
                    pickedInstalled = true;
                } else if (auto lib = loadEngineLib(e->file, e->sha256, opt.shimAbi, &why)) {
                    t = {std::move(lib), e->version.text, e->sha256, false};
                    pickedInstalled = true;
                } else {
                    log("engine " + e->version.text + " library refused: " + why);
                }
            }
        }
        if (!pickedInstalled) {
            juce::String bwhy;
            t = loadBundled(bwhy);
            if (why.isEmpty() && bwhy.isNotEmpty()) why = bwhy;
        }
        const juce::ScopedLock guard(lock);
        stamp = s;
        wanted = std::move(t);
        problem = why;
    }

    void run() override {
        while (!threadShouldExit()) {
            wait(500);
            for (;;) {
                const juce::ScopedLock busy(working);
                Client* c = nullptr;
                EngineTarget t;
                {
                    const juce::ScopedLock guard(lock);
                    if (queue.empty() || threadShouldExit()) break;
                    c = queue.front();
                    queue.pop_front();
                    t = wanted;
                }
                c->prepareEngine(t);
            }
        }
    }
};

}  // namespace sfs
