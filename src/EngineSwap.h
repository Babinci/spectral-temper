// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <juce_core/juce_core.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <memory>
#include <vector>

// Changing the sound engine of a running instance without a click.
//
// A new engine is compiled and initialised off the audio thread, then fed the
// newest input this instance heard (the history ring), so its detectors and
// filters are already settled. The audio thread picks it up at a block start,
// feeds it the few samples that arrived since, runs both engines for a 50 ms
// raised-cosine crossfade, and hands the old one back for the message thread to
// free. If the new engine reports a different delay while the host plays, the
// change waits until playback stops, like an engine switch. With no audio
// running, the message thread swaps directly.
namespace sfs {

// One running engine; the plug-in wraps a compiled ysfx instance, tests use fakes.
// `in` has numIn channels (main L/R, key L/R); `out` has two and may alias in[0..1].
struct SwapCore {
    virtual ~SwapCore() = default;
    virtual void process(const float* const* in, float* const* out, int numIn, int frames) = 0;
    virtual void process(const double* const* in, double* const* out, int numIn, int frames) = 0;
    virtual int latency() = 0;
    // Position in the engine's 16384-sample ring, if it has one (-1: none). A new engine's
    // pre-roll starts where this position puts its ring and hops in line with the running one.
    virtual int64_t phase() { return -1; }
};

class EngineSwap {
public:
    static constexpr int maxIn = 4;
    static constexpr double prerollSeconds = 1.5, fadeSeconds = 0.05;
    // The engine's ring length. The running engine may restart its ring after @init (a
    // Resolution or engine change), so the audio thread records its position after every
    // block and the pre-roll starts on the matching sample.
    static constexpr int64_t prerollAlign = 16384;

    enum class Event { none, started, swapped, stale };

    // Message thread, while the host is not processing (prepareToPlay). Drops a
    // pending engine: it was set up for the previous rate.
    void prepare(double sampleRate, int maxBlockSize, std::unique_ptr<SwapCore> active = {}) {
        const juce::SpinLock::ScopedLockType hold(lock);
        gen.fetch_add(1);
        rate = sampleRate;
        block = std::max(1, maxBlockSize);
        retired.reserve(8);
        size_t n = 1;
        while (n < (size_t)((prerollSeconds + 2.0) * rate) + (size_t)block * 4) n <<= 1;
        if (n != ringSize) {
            ringSize = n;
            for (auto& r : ring) r.assign(n, 0.0f);
        }
        written.store(0, std::memory_order_release);  // counts from the active engine's @init
        anchor = 0;
        anchorRing = -1;
        for (auto& s : scratchF) s.assign((size_t)block, 0.0f);
        for (auto& s : scratchD) s.assign((size_t)block, 0.0);
        fadeLength = std::max(1, (int)std::lround(fadeSeconds * rate));
        catchUpLimit = std::max(4096, block * 2);
        if (active) { retire(std::move(current)); current = std::move(active); }
        if (offer.core) retire(std::move(offer.core));
        if (incoming) retire(std::move(incoming));
    }

    // ---- audio thread ------------------------------------------------------
    // `sync(core)` brings a core's parameters and transport up to date before it runs.
    // Returns the delay the active engine reports after this block.
    template <class T, class Sync>
    int process(T* const* io, int numIn, int frames, bool playing, Sync&& sync) {
        const juce::SpinLock::ScopedLockType hold(lock);
        lastBlockMs.store(juce::Time::getMillisecondCounter(), std::memory_order_relaxed);
        hostPlaying.store(playing, std::memory_order_relaxed);
        numIn = std::min(numIn, maxIn);
        for (int done = 0; done < frames;) {
            const int n = std::min(block, frames - done);
            T* chunk[maxIn];
            for (int c = 0; c < maxIn; ++c) chunk[c] = c < numIn ? io[c] + done : nullptr;
            run(chunk, numIn, n, playing, sync);
            done += n;
        }
        return current->latency();
    }

    SwapCore* active() const { return current.get(); }       // under the audio callback
    SwapCore* fadingIn() const { return incoming.get(); }    // during a crossfade

    // ---- worker thread -----------------------------------------------------
    // Feeds `core` the newest input, then whatever arrived meanwhile. Returns the
    // history position fed up to, or -1 if the history moved on under it.
    template <class Sync>
    int64_t preroll(SwapCore& core, Sync&& sync) const {
        int64_t end, anchorAt, anchorPhase;
        {
            const juce::SpinLock::ScopedLockType hold(lock);
            end = written.load(std::memory_order_acquire);
            anchorAt = anchor;
            anchorPhase = anchorRing;
        }
        // Started at `fed`, the new engine is at ring position (t - fed) mod 16384 at history position t;
        // the running one is at anchorPhase + (t - anchorAt). Without a reading, count from @init.
        const int64_t zero = anchorPhase >= 0 ? anchorAt - anchorPhase : 0;
        const int64_t want = std::max<int64_t>(0, end - (int64_t)(prerollSeconds * rate));
        int64_t fed = zero + (want - zero) / prerollAlign * prerollAlign;
        if (fed > want) fed -= prerollAlign;
        while (fed < 0 || end - fed > (int64_t)ringSize - 2 * block) fed += prerollAlign;
        for (int pass = 0; pass < 8; ++pass) {
            const int64_t to = written.load(std::memory_order_acquire);
            if (to - fed < 64 && pass > 0) break;
            if (!feed(core, fed, to, sync)) return -1;
            fed = to;
        }
        return fed;
    }

    // Changes with every prepare(); an engine built before it no longer fits.
    int generation() const { return gen.load(); }

    // Hands a prepared engine to the audio thread, replacing an older offer.
    // Refused (the core is freed) when the host re-prepared since `generation`.
    bool offerCore(std::unique_ptr<SwapCore> core, int64_t fedTo, int generation) {
        const juce::SpinLock::ScopedLockType hold(lock);
        if (generation != gen.load()) { retire(std::move(core)); return false; }
        if (offer.core) retire(std::move(offer.core));
        offer = {std::move(core), fedTo};
        offeredMs = juce::Time::getMillisecondCounter();
        heldForLatency = false;
        return true;
    }

    // ---- message thread ----------------------------------------------------
    // Frees what the audio thread set aside, swaps directly when no audio runs,
    // and reports a pending engine that went stale (needs a fresh pre-roll).
    struct Service {
        Event event = Event::none;
        SwapCore* ui = nullptr;  // the engine the editor should draw
        bool held = false;       // waiting for playback to stop (delay differs)
        bool direct = false;     // swapped here, with no audio running: report `latency` to the host
        int latency = 0;
    };
    Service service() {
        std::vector<std::unique_ptr<SwapCore>> dead;
        Service s;
        {
            const juce::SpinLock::ScopedLockType hold(lock);
            const auto now = juce::Time::getMillisecondCounter();
            const bool idle = now - lastBlockMs.load(std::memory_order_relaxed) > 300;
            // A host that stalls while playing still gets a delay change only after it stops.
            if (offer.core && idle && now - offeredMs > 100
                && (!hostPlaying.load(std::memory_order_relaxed) || offer.core->latency() == current->latency())) {
                retire(std::move(current));
                current = std::move(offer.core);
                s.event = Event::swapped;
                s.direct = true;
            } else if (offer.core && !heldForLatency
                       && written.load(std::memory_order_relaxed) - offer.fedTo > catchUpLimit) {
                retire(std::move(offer.core));
                s.event = Event::stale;
            } else if (offer.core && heldForLatency && !hostPlaying.load(std::memory_order_relaxed)) {
                retire(std::move(offer.core));  // fed long ago: build it again from fresh input
                s.event = Event::stale;
            }
            if (s.event == Event::none && finishedFade) s.event = Event::swapped;
            if (s.event == Event::none && startedFade) s.event = Event::started;
            startedFade = finishedFade = false;
            s.ui = incoming ? incoming.get() : current.get();
            s.held = offer.core && heldForLatency;
            s.latency = current->latency();
            dead.swap(retired);
            retired.reserve(8);
        }
        return s;  // `dead` is freed here, outside the lock
    }

    bool pending() const {
        const juce::SpinLock::ScopedLockType hold(lock);
        return offer.core != nullptr || incoming != nullptr;
    }

private:
    struct Offer {
        std::unique_ptr<SwapCore> core;
        int64_t fedTo = 0;
    };

    mutable juce::SpinLock lock;  // held by the audio callback; others take it briefly
    std::unique_ptr<SwapCore> current, incoming;
    Offer offer;
    std::vector<std::unique_ptr<SwapCore>> retired;
    double rate = 44100;
    int block = 512, fadeLength = 2205, fadePos = 0, catchUpLimit = 4096;
    size_t ringSize = 0;
    std::vector<float> ring[maxIn];
    std::atomic<int64_t> written{0};
    std::vector<float> scratchF[maxIn + 2];
    std::vector<double> scratchD[maxIn + 2];
    std::atomic<juce::uint32> lastBlockMs{0};
    std::atomic<int> gen{0};
    int64_t anchor = 0, anchorRing = -1;  // history position after the last block, and the engine's ring position there
    std::atomic<bool> hostPlaying{false};
    juce::uint32 offeredMs = 0;
    bool heldForLatency = false, startedFade = false, finishedFade = false;

    void retire(std::unique_ptr<SwapCore> c) {
        if (c) retired.push_back(std::move(c));  // capacity reserved: no allocation here
    }

    std::vector<float>* scratch(float*) { return scratchF; }
    std::vector<double>* scratch(double*) { return scratchD; }

    // Runs `core` over history [from, to) and discards its output.
    template <class Sync>
    bool feed(SwapCore& core, int64_t from, int64_t to, Sync&& sync) const {
        std::vector<double> buf[maxIn + 2];
        const int chunk = block;  // the host's block size, as the running engine saw it
        for (auto& b : buf) b.assign(chunk, 0.0);
        for (int64_t at = from; at < to;) {
            const int n = (int)std::min<int64_t>(chunk, to - at);
            for (int c = 0; c < maxIn; ++c)
                for (int i = 0; i < n; ++i) buf[c][(size_t)i] = ring[c][(size_t)(at + i) & (ringSize - 1)];
            if (written.load(std::memory_order_acquire) - at > (int64_t)ringSize) return false;  // overwritten
            sync(core);
            const double* in[maxIn] = {buf[0].data(), buf[1].data(), buf[2].data(), buf[3].data()};
            double* out[2] = {buf[4].data(), buf[5].data()};
            core.process(in, out, maxIn, n);
            at += n;
        }
        return true;
    }

    template <class T, class Sync>
    void run(T* const* io, int numIn, int n, bool playing, Sync& sync) {
        auto* s = scratch((T*)nullptr);
        if (!incoming && offer.core) take(playing, sync);
        // One damaged sample from another plug-in (not a number, infinite, above +120 dBFS) would stay in the
        // filters and detectors until playback restarts. It counts as silence.
        for (int c = 0; c < numIn; ++c)
            for (int i = 0; i < n; ++i)
                if (!(std::abs(io[c][i]) <= (T)1e6)) io[c][i] = 0;
        // History: the input before this block runs (the buffer is processed in place).
        const int64_t at = written.load(std::memory_order_relaxed);
        for (int c = 0; c < maxIn; ++c) {
            auto& r = ring[c];
            for (int i = 0; i < n; ++i) r[(size_t)(at + i) & (ringSize - 1)] = c < numIn ? (float)io[c][i] : 0.0f;
        }
        written.store(at + n, std::memory_order_release);

        if (!incoming) {
            sync(*current);
            current->process(io, io, numIn, n);
            anchor = at + n;
            anchorRing = current->phase();
            return;
        }
        for (int c = 0; c < numIn; ++c) std::copy(io[c], io[c] + n, s[c].data());
        const T* in[maxIn] = {s[0].data(), s[1].data(), s[2].data(), s[3].data()};
        T* out[2] = {s[4].data(), s[5].data()};
        sync(*current);
        current->process(io, io, numIn, n);
        sync(*incoming);
        incoming->process(in, out, numIn, n);
        for (int i = 0; i < n; ++i) {
            const double x = std::min(1.0, (fadePos + i + 1) / (double)fadeLength);
            const T g = (T)(0.5 - 0.5 * std::cos(juce::MathConstants<double>::pi * x));
            for (int c = 0; c < 2; ++c) io[c][i] = io[c][i] + g * (out[c][i] - io[c][i]);
        }
        fadePos += n;
        if (fadePos >= fadeLength) {
            retire(std::move(current));
            current = std::move(incoming);
            finishedFade = true;
        }
        anchor = at + n;
        anchorRing = current->phase();
    }

    // Takes the offer at a block start if its delay fits, after feeding it what it missed.
    template <class Sync>
    void take(bool playing, Sync& sync) {
        using T = double;
        if (offer.core->latency() != current->latency() && playing) { heldForLatency = true; return; }
        const int64_t now = written.load(std::memory_order_relaxed);
        if (now - offer.fedTo > catchUpLimit) return;  // too far behind: service() rebuilds it
        auto* s = scratch((T*)nullptr);
        for (int64_t at = offer.fedTo; at < now;) {
            const int n = (int)std::min<int64_t>(block, now - at);
            for (int c = 0; c < maxIn; ++c)
                for (int i = 0; i < n; ++i) s[c][(size_t)i] = (T)ring[c][(size_t)(at + i) & (ringSize - 1)];
            const T* in[maxIn] = {s[0].data(), s[1].data(), s[2].data(), s[3].data()};
            T* out[2] = {s[4].data(), s[5].data()};
            sync(*offer.core);
            offer.core->process(in, out, maxIn, n);
            at += n;
        }
        incoming = std::move(offer.core);
        fadePos = 0;
        heldForLatency = false;
        startedFade = true;
    }
};

}  // namespace sfs
