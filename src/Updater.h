// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <juce_core/juce_core.h>
#include <juce_cryptography/juce_cryptography.h>
#include "EngineStore.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <climits>
#include <cstring>
#include <functional>
#include <optional>

// One-click updates for the native formats. Nothing touches the network until
// the user clicks (or turns on "check when the plugin opens"). An update is
// downloaded and checked against the release's SHA256SUMS. Its versioned engine
// shared library is installed in the user data folder and every open VST3 and
// CLAP instance swaps to it live in place without restarting the DAW. Only if a
// future release changes the host shim ABI (or ships no engine library) does
// Update install the full plug-in binary and ask to restart the DAW.
namespace sfs {

inline const juce::String releasesApi =
    "https://api.github.com/repos/Babinci/spectral-temper/releases?per_page=50";
inline const juce::String releasesPage = "https://github.com/Babinci/spectral-temper/releases";

inline juce::String assetFor(Os os) {
    switch (os) {
        case Os::Linux:   return "Spectral-Temper-Linux-x86_64.tar.gz";
        case Os::Mac:     return "Spectral-Temper-macOS-universal.zip";
        case Os::Windows: return "Spectral-Temper-Windows-x64.exe";
    }
    return {};
}

inline std::array<juce::String, 2> legacyAssetsFor(Os os) {
    switch (os) {
        case Os::Linux:   return {{ "Spectral-Flex-Linux-x86_64.tar.gz", "Spectral-Flex-Shaper-Linux-x86_64.tar.gz" }};
        case Os::Mac:     return {{ "Spectral-Flex-macOS-universal.zip", "Spectral-Flex-Shaper-macOS-universal.zip" }};
        case Os::Windows: return {{ "Spectral-Flex-Windows-x64.exe", "Spectral-Flex-Shaper-Windows-x64.exe" }};
    }
    return {};
}

enum class Format { vst3, clap };
inline juce::String bundleName(Format f) { return product + (f == Format::vst3 ? ".vst3" : ".clap"); }

// The user plug-in folders. Windows updates run the release installer instead,
// which writes to Common Files\VST3 and Common Files\CLAP.
inline juce::File userFolder(Os os, Format f, const juce::File& home) {
    const bool vst = f == Format::vst3;
    switch (os) {
        case Os::Linux: return home.getChildFile(vst ? ".vst3" : ".clap");
        case Os::Mac:   return home.getChildFile("Library/Audio/Plug-Ins").getChildFile(vst ? "VST3" : "CLAP");
        case Os::Windows:
            return home.getChildFile("AppData/Local/Programs/Common").getChildFile(vst ? "VST3" : "CLAP");
    }
    return {};
}

// The installed copy that contains this binary: X.vst3 (a folder) or X.clap.
inline std::optional<std::pair<Format,juce::File>> runningBundle(const juce::File& binary) {
    for (auto f = binary; f != f.getParentDirectory(); f = f.getParentDirectory()) {
        if (f.getFileName().endsWithIgnoreCase(".vst3")) return std::pair{Format::vst3, f};
        if (f.getFileName().endsWithIgnoreCase(".clap")) return std::pair{Format::clap, f};
    }
    return std::nullopt;
}

struct Release {
    Version version;
    juce::String page, asset, assetName, sums, engine;  // engine: platform engine shared library (optional on legacy releases)
};

// The highest non-draft release that carries this system's engine or package and SHA256SUMS.
// Stable sees stable tags (vX.Y.Z); Beta also sees beta pre-releases (vX.Y.Z-beta.N);
// Latest also sees rolling builds from main (main-YYYYMMDD-<sha>).
enum class Channel { stable, beta, latest };

inline Channel defaultChannel(const juce::String& current) {
    return current.containsIgnoreCase("-beta.") ? Channel::beta : Channel::stable;
}

inline juce::String channelKey(Channel c) {
    switch (c) {
        case Channel::stable: return "stable";
        case Channel::beta:   return "beta";
        case Channel::latest: return "latest";
    }
    return "stable";
}

inline juce::String channelLabel(Channel c) {
    switch (c) {
        case Channel::stable: return "Stable releases";
        case Channel::beta:   return "Beta releases";
        case Channel::latest: return "Latest (builds from main)";
    }
    return "Stable releases";
}

inline std::optional<Version> releaseVersion(const juce::var& r, Channel channel) {
    const auto tag = r["tag_name"].toString();
    if (tag.startsWith("v")) {
        auto v = Version::parse(tag);
        if (!v) return std::nullopt;
        const bool isBeta = v->parts[3] != INT_MAX;
        if (channel == Channel::stable && isBeta) return std::nullopt;
        return v;
    }
    if (channel == Channel::latest && tag.startsWith("main-") && (bool)r["prerelease"]) {
        auto v = Version::parse(r["name"].toString().fromLastOccurrenceOf(" ", false, false));
        if (v && v->parts[4] > 0) return v;
    }
    return std::nullopt;
}

inline std::optional<Release> newestRelease(const juce::var& list, Os os, Channel channel = Channel::beta) {
    std::optional<Release> best;
    const auto engAsset = engineAssetFor(os);
    const auto wantAsset = assetFor(os);
    const auto oldAssets = legacyAssetsFor(os);
    if (auto* releases = list.getArray()) {
        for (auto& r : *releases) {
            if ((bool)r["draft"]) continue;
            auto version = releaseVersion(r, channel);
            if (!version || (best && !(best->version < *version))) continue;
            Release candidate{*version, r["html_url"].toString(), {}, {}, {}, {}};
            if (auto* assets = r["assets"].getArray())
                for (auto& a : *assets) {
                    const auto name = a["name"].toString();
                    if (name == wantAsset) {
                        candidate.asset = a["browser_download_url"].toString();
                        candidate.assetName = name;
                    } else if (candidate.asset.isEmpty() && (name == oldAssets[0] || name == oldAssets[1])) {
                        candidate.asset = a["browser_download_url"].toString();
                        candidate.assetName = name;
                    }
                    if (name == "SHA256SUMS") candidate.sums = a["browser_download_url"].toString();
                    if (name == engAsset) candidate.engine = a["browser_download_url"].toString();
                }
            if ((candidate.asset.isNotEmpty() || candidate.engine.isNotEmpty()) && candidate.sums.isNotEmpty())
                best = candidate;
        }
    }
    return best;
}

// The lowercase SHA-256 listed for a file in `sha256sum` output, if any.
inline std::optional<juce::String> checksumFor(const juce::String& sums, const juce::String& file) {
    for (auto line : juce::StringArray::fromLines(sums)) {
        line = line.trim();
        const auto hash = line.upToFirstOccurrenceOf(" ", false, false).toLowerCase();
        auto name = line.fromFirstOccurrenceOf(" ", false, false).trimStart();
        if (name.startsWithChar('*')) name = name.substring(1);
        if (name == file && hash.length() == 64 && hash.containsOnly("0123456789abcdef")) return hash;
    }
    return std::nullopt;
}

// Plain https, or http only to this machine (the test server).
inline bool allowedUrl(const juce::URL& url) {
    const auto s = url.toString(false);
    if (s.startsWith("https://")) return true;
    return s.startsWith("http://127.0.0.1:") || s.startsWith("http://localhost:");
}

// Downloads a URL into memory, following up to five redirects that stay allowed.
// `cancel` aborts a running transfer from another thread.
class Fetch {
    juce::CriticalSection lock;
    juce::WebInputStream* live = nullptr;
    std::atomic<bool> stopped{false};
public:
    int timeoutMs = 8000;

    void cancel() {
        stopped = true;
        const juce::ScopedLock guard(lock);
        if (live) live->cancel();
    }

    juce::Result get(juce::URL url, juce::MemoryBlock& out, juce::int64 limit, const juce::String& accept) {
        for (int hop = 0; hop < 6; ++hop) {
            if (!allowedUrl(url)) return juce::Result::fail("Refused a non-https address");
            juce::WebInputStream stream(url, false);
            stream.withExtraHeaders("User-Agent: Spectral-Temper\r\nAccept: " + accept)
                  .withConnectionTimeout(timeoutMs).withNumRedirectsToFollow(0);
            {
                const juce::ScopedLock guard(lock);
                if (stopped) return juce::Result::fail("Cancelled");
                live = &stream;
            }
            struct Clear { Fetch& f; ~Clear() { const juce::ScopedLock g(f.lock); f.live = nullptr; } } clear{*this};
            const bool connected = stream.connect(nullptr);
            const int code = stream.getStatusCode();
            if (!connected || code == 0) return juce::Result::fail(stopped ? "Cancelled" : "No connection");
            if (code >= 300 && code < 400) {
                const auto next = stream.getResponseHeaders()["Location"].trim();
                if (next.isEmpty()) return juce::Result::fail("Bad redirect");
                url = juce::URL(next);
                continue;
            }
            if (code != 200) return juce::Result::fail("Server answered " + juce::String(code));
            if (stream.getTotalLength() > limit) return juce::Result::fail("Download too large");
            out.reset();
            juce::MemoryOutputStream sink(out, false);
            char buffer[65536];
            for (;;) {
                const int got = stream.read(buffer, (int)sizeof(buffer));
                if (got <= 0) break;
                if (sink.getDataSize() + (size_t)got > (size_t)limit)
                    return juce::Result::fail("Download too large");
                sink.write(buffer, (size_t)got);
            }
            sink.flush();
            if (stopped) return juce::Result::fail("Cancelled");
            if (stream.isError() || (stream.getTotalLength() >= 0 && (juce::int64)out.getSize() != stream.getTotalLength()))
                return juce::Result::fail("Download interrupted");
            return juce::Result::ok();
        }
        return juce::Result::fail("Too many redirects");
    }
};

// Where one format is being installed: the live copy, the unpacked new copy and
// the copy the swap set aside.
struct Slot {
    Format format;
    juce::File live;
    juce::File incoming() const { return live.getSiblingFile(live.getFileName() + ".incoming"); }
    juce::File previous() const { return live.getSiblingFile(live.getFileName() + ".previous"); }
};

// Archive members named "Spectral Temper.vst3/..." or "Spectral Temper.clap[/...]"
// go to that slot's incoming path. Everything else (Documentation) is skipped.
class Unpacker {
    const std::vector<Slot>& slots;
public:
    explicit Unpacker(const std::vector<Slot>& s) : slots(s) {}

    // Empty file for skipped members; fails on absolute or "..".
    juce::Result place(juce::String path, juce::File& target) const {
        target = juce::File();
        path = path.replaceCharacter('\\', '/');
        while (path.startsWith("./")) path = path.substring(2);
        if (path.startsWithChar('/') || path.contains(":")) return juce::Result::fail("Unsafe archive path");
        for (auto& part : juce::StringArray::fromTokens(path, "/", ""))
            if (part == "..") return juce::Result::fail("Unsafe archive path");
        for (auto& slot : slots) {
            const auto name = bundleName(slot.format);
            if (path == name || path == name + "/") { target = slot.incoming(); return juce::Result::ok(); }
            if (path.startsWith(name + "/")) {
                target = slot.incoming().getChildFile(path.substring(name.length() + 1));
                if (!target.isAChildOf(slot.incoming())) return juce::Result::fail("Unsafe archive path");
                return juce::Result::ok();
            }
        }
        return juce::Result::ok();
    }

    static juce::Result write(const juce::File& target, juce::InputStream& in, juce::int64 size, int mode) {
        if (!target.getParentDirectory().createDirectory()) return juce::Result::fail("Cannot create folder");
        juce::FileOutputStream out(target);
        if (out.failedToOpen() || !out.setPosition(0) || !out.truncate().wasOk())
            return juce::Result::fail("Cannot write " + target.getFileName());
        if (out.writeFromInputStream(in, size) != size) return juce::Result::fail("Archive is truncated");
        out.flush();
        if (out.getStatus().failed()) return juce::Result::fail("Cannot write " + target.getFileName());
        if (mode & 0111) target.setExecutePermission(true);
        return juce::Result::ok();
    }

    // ustar or GNU tar, gzip-compressed (the Linux package).
    juce::Result tarGz(const juce::MemoryBlock& data) const {
        juce::MemoryInputStream raw(data, false);
        juce::GZIPDecompressorInputStream in(&raw, false, juce::GZIPDecompressorInputStream::gzipFormat);
        juce::String longName;
        for (;;) {
            char h[512];
            if (in.read(h, 512) != 512) return juce::Result::fail("Archive is truncated");
            if (std::all_of(h, h + 512, [](char c) { return c == 0; })) return juce::Result::ok();
            auto field = [&](int at, int n) { return juce::String(juce::CharPointer_UTF8(h + at), juce::CharPointer_UTF8(h + at + strnlen(h + at, (size_t)n))); };
            const auto octal = [&](int at, int n) {
                juce::int64 v = 0;
                for (auto c : field(at, n).trim()) {
                    if (c < '0' || c > '7') return (juce::int64)-1;
                    v = v * 8 + (c - '0');
                }
                return v;
            };
            const auto size = octal(124, 12);
            const int mode = (int)octal(100, 8);
            const char type = h[156];
            if (size < 0 || mode < 0) return juce::Result::fail("Damaged archive header");
            const auto padded = (size + 511) / 512 * 512;
            auto name = field(0, 100);
            if (std::memcmp(h + 257, "ustar", 5) == 0 && h[345]) name = field(345, 155) + "/" + name;
            if (longName.isNotEmpty()) { name = longName; longName = {}; }
            if (type == 'L' || type == 'x') {
                if (size > 65536) return juce::Result::fail("Damaged archive header");
                juce::MemoryBlock meta;
                if (in.readIntoMemoryBlock(meta, (juce::pointer_sized_int) padded) != (size_t)padded) return juce::Result::fail("Archive is truncated");
                const auto text = juce::String::fromUTF8((const char*)meta.getData(), (int)size);
                if (type == 'L') longName = text.trimCharactersAtEnd(juce::String::charToString(0));
                else
                    for (auto& record : juce::StringArray::fromLines(text))
                        if (record.fromFirstOccurrenceOf(" ", false, false).startsWith("path="))
                            longName = record.fromFirstOccurrenceOf("path=", false, false);
                continue;
            }
            juce::File target;
            if (auto r = place(name, target); r.failed()) return r;
            if (target != juce::File{} && type != '0' && type != 0 && type != '5')
                return juce::Result::fail("Links are not allowed in the package");
            if (target != juce::File{} && type == '5') {
                if (auto r = target.createDirectory(); r.failed()) return r;
            } else if (target != juce::File{} && (type == '0' || type == 0)) {
                if (auto r = write(target, in, size, mode); r.failed()) return r;
                in.skipNextBytes(padded - size);
                continue;
            }
            in.skipNextBytes(padded);
        }
    }

    // The macOS package, made by `ditto -c -k --sequesterRsrc`.
    juce::Result zip(const juce::MemoryBlock& data) const {
        juce::MemoryInputStream raw(data, false);
        juce::ZipFile archive(raw);
        if (archive.getNumEntries() == 0) return juce::Result::fail("Archive is empty or damaged");
        for (int i = 0; i < archive.getNumEntries(); ++i) {
            auto* e = archive.getEntry(i);
            if (e->filename.startsWith("__MACOSX/")) continue;
            juce::File target;
            if (auto r = place(e->filename, target); r.failed()) return r;
            if (target == juce::File{}) continue;
            if (e->isSymbolicLink) return juce::Result::fail("Links are not allowed in the package");
            if (e->filename.endsWithChar('/')) {
                if (auto r = target.createDirectory(); r.failed()) return r;
                continue;
            }
            std::unique_ptr<juce::InputStream> in(archive.createStreamForEntry(i));
            if (!in) return juce::Result::fail("Archive is damaged");
            if (auto r = write(target, *in, e->uncompressedSize, (int)(e->externalFileAttributes >> 16)); r.failed())
                return r;
        }
        return juce::Result::ok();
    }
};

// The binary inside an unpacked bundle that proves it is complete.
inline juce::File binaryIn(Os os, const Slot& s, const juce::File& bundle) {
    if (os == Os::Mac) return bundle.getChildFile("Contents/MacOS/" + product);
    if (s.format == Format::clap) return bundle;
    return bundle.getChildFile("Contents/x86_64-linux/" + product + ".so");
}

class Updater : private juce::Thread {
public:
    enum class State { idle, checking, current, available, installing, installed, failed };
    struct Options {
        juce::String api = releasesApi;
        juce::String current;
        Os os = thisOs;
        juce::File home = juce::File::getSpecialLocation(juce::File::userHomeDirectory);
        juce::File settings;  // remembers the opt-in and the pending swap
        juce::File binary = juce::File::getSpecialLocation(juce::File::currentExecutableFile);
        juce::File downloads = juce::File::getSpecialLocation(juce::File::tempDirectory);
        int timeoutMs = 8000;
        bool launchInstaller = true;  // Windows: open the verified installer
        uint32_t shimAbi = SFS_SHIM_ABI;  // 0 = never install engine libraries
        juce::String host = "your DAW";
        juce::File engines = EngineStore::defaultFolder();
        std::function<void()> engineInstalled;  // called on the worker thread
    };
    struct Snapshot { State state; juce::String text; std::optional<Release> release; bool restart = false; juce::String hint{}; };

    explicit Updater(Options o) : Thread("Shaper updates"), opt(std::move(o)) {
        fetch.timeoutMs = opt.timeoutMs;
        if (opt.settings == juce::File{}) opt.settings = defaultSettings();
        finishPendingSwap();
    }
    ~Updater() override {
        signalThreadShouldExit();
        fetch.cancel();
        stopThread(-1);
    }

    static juce::File defaultSettings() {
        auto dir = juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory);
        if (thisOs == Os::Mac) dir = dir.getChildFile("Application Support");
        return dir.getChildFile(product).getChildFile("updates.json");
    }

    bool checkOnOpen() const { return (bool)readSettings()["checkOnOpen"]; }
    void setCheckOnOpen(bool on) { auto s = readSettings(); setProperty(s, "checkOnOpen", on); writeSettings(s); }
    Channel channel() const {
        const auto s = readSettings();
        const auto saved = s["channel"].toString();
        if (saved == "latest") return Channel::latest;
        if (saved == "beta") {
            // There are no public beta versions. A choice stored before 1.6.1 goes back to Stable releases.
            if ((int)s["channelSchema"] < 3 && defaultChannel(opt.current) == Channel::stable)
                return Channel::stable;
            return Channel::beta;
        }
        if (saved == "stable") {
            // Earlier beta builds had no "beta" channel option; migrate their default cleanly.
            if ((int)s["channelSchema"] < 2 && defaultChannel(opt.current) == Channel::beta)
                return Channel::beta;
            return Channel::stable;
        }
        return defaultChannel(opt.current);
    }
    void setChannel(Channel c) {
        auto s = readSettings();
        setProperty(s, "channel", channelKey(c));
        setProperty(s, "channelSchema", 3);
        writeSettings(s);
        if (!isThreadRunning()) set(State::idle, {});
    }

    void check() { start(Job::check); }
    void install() { start(Job::install); }

    Snapshot snapshot() const {
        const juce::ScopedLock guard(lock);
        return {state, text, release, restart, hint};
    }

    // The newer of this binary and the engine library installed for it.
    juce::String current() const {
        auto best = Version::parse(opt.current);
        if (opt.shimAbi > 0)
            if (auto e = EngineStore(opt.engines).load(opt.shimAbi); e && (!best || *best < e->version))
                best = e->version;
        return best ? best->text : opt.current;
    }

    // Synchronous steps, used by the worker thread and by the tests.
    void runCheck() {
        set(State::checking, "Checking...");
        juce::MemoryBlock body;
        if (auto r = fetch.get(juce::URL(opt.api), body, 4 << 20, "application/vnd.github+json"); r.failed())
            return fail("Check failed: " + r.getErrorMessage());
        const auto ch = channel();
        const auto list = juce::JSON::parse(body.toString());
        if (!list.isArray()) return fail("Check failed: the answer is not a list of releases");
        if (list.size() == 0) return fail("Check failed: the server sent an empty list. Try again later");
        const auto found = newestRelease(list, opt.os, ch);
        const auto newestPublic = newestRelease(list, opt.os, Channel::stable);
        const auto current = Version::parse(this->current());
        if (!current) return fail("Check failed: invalid version");
        if (!found && ch != Channel::stable) return fail("Check failed: no release for this system");
        const juce::ScopedLock guard(lock);
        release = found;
        if (found && *current < found->version) {
            state = State::available;
            text = found->version.text + " available";
            hint = {};
            return;
        }
        state = State::current;
        text = current->text + " is installed. "
             + (newestPublic ? "The newest public version is " + newestPublic->version.text + "."
                             : juce::String("There is no public version yet."));
        hint = ch == Channel::stable
            ? "Test versions are under Beta releases. To get one, choose it in the Channel list below and check again."
            : "Test versions are included in this check. There is none newer than yours.";
    }

    void runInstall() {
        const auto r = snapshot().release;
        if (!r) return fail("Check for updates first");
        set(State::installing, "Downloading " + r->version.text + "...");
        juce::MemoryBlock sums, package, engine;
        if (auto e = fetch.get(juce::URL(r->sums), sums, 1 << 20, "application/octet-stream"); e.failed())
            return fail("Download failed: " + e.getErrorMessage());

        // Prefer the versioned engine shared library: when its shim ABI matches,
        // install it into the engine store and swap live in every open instance without restarting.
        if (r->engine.isNotEmpty() && opt.shimAbi > 0) {
            const auto engName = engineAssetFor(opt.os);
            const auto engineSum = checksumFor(sums.toString(), engName);
            if (!engineSum) return fail("Release has no checksum for the engine");
            if (auto e = fetch.get(juce::URL(r->engine), engine, 64 << 20, "application/octet-stream"); e.failed())
                return fail("Download failed: " + e.getErrorMessage());
            if (juce::SHA256(engine).toHexString() != *engineSum)
                return fail("Checksum mismatch, nothing was installed");
            const auto outcome = EngineStore(opt.engines).install(engine, *engineSum, opt.shimAbi, opt.os, r->version.text);
            if (outcome.result.wasOk()) {
                if (opt.engineInstalled) opt.engineInstalled();
                const juce::ScopedLock guard(lock);
                state = State::installed;
                restart = false;
                text = "Updated to " + r->version.text + " live in every open instance";
                return;
            }
            if (!outcome.abiMismatch)
                return fail("Install failed: " + outcome.result.getErrorMessage());
            // Shim ABI changed: fall through to full plug-in binary install + restart.
        }

        if (r->asset.isEmpty())
            return fail("Release needs a newer plug-in binary for this system");
        const auto expected = checksumFor(sums.toString(), r->assetName.isNotEmpty() ? r->assetName : assetFor(opt.os));
        if (!expected) return fail("Release has no checksum for this system");
        if (auto e = fetch.get(juce::URL(r->asset), package, 256 << 20, "application/octet-stream"); e.failed())
            return fail("Download failed: " + e.getErrorMessage());
        if (juce::SHA256(package).toHexString() != *expected)
            return fail("Checksum mismatch, nothing was installed");
        if (opt.os == Os::Windows) return runInstaller(package, *r);
        set(State::installing, "Installing " + r->version.text + "...");
        if (auto e = stage(package, r->version); e.failed()) return fail("Install failed: " + e.getErrorMessage());
        const juce::ScopedLock guard(lock);
        state = State::installed;
        restart = true;
        text = r->version.text + " installed. Restart " + opt.host + " to finish";
    }

    // Which installed copies to replace: every format already in the user folder,
    // plus the one this binary belongs to.
    std::vector<Slot> slots() const {
        std::vector<Slot> out;
        const auto running = runningBundle(opt.binary);
        for (auto f : {Format::vst3, Format::clap}) {
            const auto live = userFolder(opt.os, f, opt.home).getChildFile(bundleName(f));
            if (live.exists() || (running && running->first == f)) out.push_back({f, live});
        }
        return out;
    }

    // Unpack beside each live copy, then swap by rename. The loaded binary is
    // never opened for writing: its file moves to *.previous until the next start.
    juce::Result stage(const juce::MemoryBlock& package, const Version& version) {
        const auto list = slots();
        if (list.empty()) return juce::Result::fail("No installed copy found");
        for (auto& s : list) {
            s.incoming().deleteRecursively();
            if (!s.live.getParentDirectory().createDirectory()) return juce::Result::fail("Cannot create plug-in folder");
        }
        Unpacker unpack(list);
        auto r = opt.os == Os::Mac ? unpack.zip(package) : unpack.tarGz(package);
        for (auto& s : list)
            if (r.wasOk() && binaryIn(opt.os, s, s.incoming()).getSize() == 0)
                r = juce::Result::fail("Package lacks " + bundleName(s.format));
        if (r.failed()) {
            for (auto& s : list) s.incoming().deleteRecursively();
            return r;
        }
        auto settings = readSettings();
        juce::Array<juce::var> swapped;
        for (auto& s : list) {
            s.previous().deleteRecursively();
            if (s.live.exists() && !s.live.moveFileTo(s.previous())) r = juce::Result::fail("Cannot move the old copy aside");
            else if (!s.incoming().moveFileTo(s.live)) {
                s.previous().moveFileTo(s.live);
                r = juce::Result::fail("Cannot put the new copy in place");
            } else swapped.add(s.live.getFullPathName());
            if (r.failed()) break;
        }
        for (auto& s : list) s.incoming().deleteRecursively();
        if (swapped.isEmpty()) return r;
        auto pending = new juce::DynamicObject();
        pending->setProperty("version", version.text);
        pending->setProperty("paths", swapped);
        setProperty(settings, "pending", juce::var(pending));
        writeSettings(settings);
        return r;
    }

    // At start-up: repair a swap that stopped half-way, and once this binary is
    // the installed version, remove the copies that were set aside.
    void finishPendingSwap() {
        auto settings = readSettings();
        const auto pending = settings["pending"];
        if (!pending.isObject()) return;
        const bool done = pending["version"].toString() == opt.current;
        if (auto* paths = pending["paths"].getArray())
            for (auto& p : *paths) {
                const Slot s{Format::vst3, juce::File(p.toString())};
                if (!s.live.exists() && s.previous().exists()) s.previous().moveFileTo(s.live);
                if (done) s.previous().deleteRecursively();
            }
        if (!done) return;
        setProperty(settings, "pending", {});
        writeSettings(settings);
        set(State::current, "Updated to " + opt.current);
    }

private:
    enum class Job { check, install };
    Options opt;
    Fetch fetch;
    mutable juce::CriticalSection lock;
    State state = State::idle;
    juce::String text, hint;
    bool restart = false;
    std::optional<Release> release;
    Job job = Job::check;

    void start(Job j) {
        if (isThreadRunning()) return;
        if (j == Job::install && snapshot().state != State::available) return;
        job = j;
        set(j == Job::check ? State::checking : State::installing, j == Job::check ? "Checking..." : "Downloading...");
        startThread();
    }
    void run() override { job == Job::check ? runCheck() : runInstall(); }

    void set(State s, juce::String t) {
        const juce::ScopedLock guard(lock);
        state = s;
        text = std::move(t);
        hint = {};
        restart = false;
    }
    void fail(const juce::String& why) { set(State::failed, why); }

    void runInstaller(const juce::MemoryBlock& package, const Release& r) {
        const auto file = opt.downloads.getChildFile("Spectral-Temper-" + r.version.text + "-setup.exe");
        if (!file.replaceWithData(package.getData(), package.getSize())) return fail("Cannot save the installer");
        if (opt.launchInstaller && !file.startAsProcess()) return fail("Cannot open the installer");
        set(State::installed, "Installer opened. It asks to close " + opt.host + ", then restart it");
        const juce::ScopedLock guard(lock);
        restart = true;
    }

    juce::var readSettings() const {
        auto v = juce::JSON::parse(opt.settings);
        return v.isObject() ? v : juce::var(new juce::DynamicObject());
    }
    void writeSettings(const juce::var& v) const {
        opt.settings.getParentDirectory().createDirectory();
        opt.settings.replaceWithText(juce::JSON::toString(v));
    }
    static void setProperty(juce::var& v, const juce::Identifier& key, const juce::var& value) {
        if (auto* o = v.getDynamicObject()) {
            if (value.isVoid()) o->removeProperty(key);
            else o->setProperty(key, value);
        }
    }
};

}  // namespace sfs
