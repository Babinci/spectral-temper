// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <juce_core/juce_core.h>
#include <juce_cryptography/juce_cryptography.h>
#include <cstdio>
#include <optional>
#include "EngineLoader.h"
#include "Version.h"

// Versioned engine shared libraries installed by Update, so every open VST3 and
// CLAP instance can swap DSP + native kernels + UI live in place without
// restarting the DAW.
namespace sfs {

enum class Os { Linux, Mac, Windows };
#if JUCE_MAC
constexpr Os thisOs = Os::Mac;
#elif JUCE_WINDOWS
constexpr Os thisOs = Os::Windows;
#else
constexpr Os thisOs = Os::Linux;
#endif

inline juce::String engineAssetFor(Os os) {
    switch (os) {
        case Os::Linux:   return "Spectral-Temper-engine-Linux-x86_64.so";
        case Os::Mac:     return "Spectral-Temper-engine-macOS-universal.dylib";
        case Os::Windows: return "Spectral-Temper-engine-Windows-x64.dll";
    }
    return {};
}

inline juce::String engineExtFor(Os os) {
    switch (os) {
        case Os::Linux:   return ".so";
        case Os::Mac:     return ".dylib";
        case Os::Windows: return ".dll";
    }
    return {};
}

// Engine changes go to the host's stderr with the wall-clock time (REAPER: its log/terminal).
inline void log(const juce::String& text) {
    const auto now = juce::Time::getCurrentTime();
    std::fprintf(stderr, "Spectral Temper %s.%03d: %s\n", now.formatted("%H:%M:%S").toRawUTF8(),
                 now.getMilliseconds(), text.toRawUTF8());
}

// <user data>/Spectral Temper/engines/<version>/engine-<version>.<ext> plus current.json,
// which names the active library, its shim ABI and its SHA-256 from SHA256SUMS.
class EngineStore {
public:
    explicit EngineStore(juce::File folder = defaultFolder()) : dir(std::move(folder)) {}

    // Beside the updater's settings (updates.json).
    static juce::File defaultFolder() {
        auto d = juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory);
#if JUCE_MAC
        d = d.getChildFile("Application Support");
#endif
        return d.getChildFile(product).getChildFile("engines");
    }
    juce::File folder() const { return dir; }
    juce::File manifest() const { return dir.getChildFile("current.json"); }

    // A change to the manifest (a few hundred bytes, read whole: time stamps can be
    // a second coarse) is how other plug-in modules (VST3 next to CLAP) and other
    // processes learn that a new engine library is in place.
    juce::String stamp() const { return manifest().loadFileAsString(); }

    struct Loaded {
        Version version;
        uint32_t shimAbi = 0;
        juce::File file;
        juce::String sha256;
    };

    struct InstallOutcome {
        juce::Result result = juce::Result::ok();
        uint32_t shimAbi = 0;
        bool abiMismatch = false;
        Version version;
    };

    // Verifies checksum and probes the shared library's C ABI entry point (when os == thisOs),
    // writes it into its own versioned directory, and atomically updates current.json.
    InstallOutcome install(const juce::MemoryBlock& data,
                           const juce::String& sha256,
                           uint32_t expectedShimAbi = SFS_SHIM_ABI,
                           Os os = thisOs,
                           const juce::String& fallbackVersion = {}) const {
        InstallOutcome out;
        if (data.getSize() < 1024) {
            out.result = juce::Result::fail("Engine file is truncated");
            return out;
        }
        if (juce::SHA256(data).toHexString() != sha256) {
            out.result = juce::Result::fail("Engine checksum mismatch");
            return out;
        }
        if (!dir.createDirectory()) {
            out.result = juce::Result::fail("Cannot create the engine folder");
            return out;
        }
        const auto ext = engineExtFor(os);
        const auto tmp = dir.getChildFile("probe-" + juce::String::toHexString(juce::Random::getSystemRandom().nextInt64()) + ext);
        if (!writeWhole(tmp, data.getData(), data.getSize())) {
            out.result = juce::Result::fail("Cannot write the engine file. Check the free space and that the folder can be written");
            return out;
        }
        tmp.setExecutePermission(true);

        std::optional<Version> ver;
        uint32_t abi = expectedShimAbi;
        if (os == thisOs) {
            juce::String why;
            auto probed = probeEngineLib(tmp, &why);
            if (!probed) {
                tmp.deleteFile();
                out.result = juce::Result::fail(why.isNotEmpty() ? why : "Not a Spectral Temper engine library");
                return out;
            }
            abi = probed->shimAbi;
            ver = probed->version;
            out.shimAbi = abi;
            out.version = *ver;
            if (expectedShimAbi > 0 && abi != expectedShimAbi) {
                tmp.deleteFile();
                out.abiMismatch = true;
                out.result = juce::Result::fail("Engine requires shim ABI " + juce::String((int)abi));
                return out;
            }
            if (probed->paramCount != SFS_PARAM_COUNT) {
                tmp.deleteFile();
                out.abiMismatch = true;
                out.result = juce::Result::fail("Engine parameter count does not match this plug-in");
                return out;
            }
        } else {
            ver = Version::parse(fallbackVersion);
            if (!ver) {
                tmp.deleteFile();
                out.result = juce::Result::fail("Invalid engine version");
                return out;
            }
            out.shimAbi = abi;
            out.version = *ver;
        }

        const auto safeVer = ver->text.replaceCharacter('+', '_');
        const auto previous = juce::JSON::parse(manifest())["file"].toString().upToFirstOccurrenceOf("/", false, false);
        const auto versionDir = dir.getChildFile(safeVer);
        if (!versionDir.createDirectory()) {
            tmp.deleteFile();
            out.result = juce::Result::fail("Cannot create the engine version folder");
            return out;
        }
        const auto libName = "engine-" + safeVer + ext;
        const auto target = versionDir.getChildFile(libName);
        if (!replaceInOneStep(tmp, target)) {
            // If target already exists with identical content (e.g. re-installing same version), keep it.
            juce::MemoryBlock existing;
            if (!(target.existsAsFile() && target.loadFileAsData(existing)
                  && juce::SHA256(existing).toHexString() == sha256)) {
                tmp.deleteFile();
                out.result = juce::Result::fail("Cannot move engine library into place");
                return out;
            }
            tmp.deleteFile();
        }
        target.setExecutePermission(true);

        auto* m = new juce::DynamicObject();
        m->setProperty("version", ver->text);
        m->setProperty("shimAbi", (int)abi);
        m->setProperty("sha256", sha256);
        m->setProperty("file", safeVer + "/" + libName);
        const auto jsonText = juce::JSON::toString(juce::var(m));
        const auto tmpManifest = dir.getChildFile("current.json." + juce::String::toHexString(juce::Random::getSystemRandom().nextInt64()) + ".tmp");
        if (!writeWhole(tmpManifest, jsonText.toRawUTF8(), jsonText.getNumBytesAsUTF8()) || !replaceInOneStep(tmpManifest, manifest())) {
            tmpManifest.deleteFile();
            out.result = juce::Result::fail("Cannot write the engine manifest");
            return out;
        }

        // Keep active engine, the previous one for rollback, and any bundled-* fallback caches.
        for (auto& old : dir.findChildFiles(juce::File::findDirectories, false)) {
            const auto name = old.getFileName();
            if (old != versionDir && name != previous && !name.startsWith("bundled-"))
                old.deleteRecursively();
        }
        return out;
    }

    // The active engine library if it fits this shim ABI and still matches its recorded SHA-256.
    std::optional<Loaded> load(uint32_t shimAbi, juce::String* why = nullptr) const {
        auto reason = [&](const juce::String& w) { if (why) *why = w; return std::nullopt; };
        const auto m = juce::JSON::parse(manifest());
        if (!m.isObject()) return reason({});
        const uint32_t mAbi = (uint32_t)(int)m["shimAbi"];
        if (mAbi != shimAbi) return reason("engine " + m["version"].toString() + " needs a newer plug-in");
        const auto ver = Version::parse(m["version"].toString());
        if (!ver) return reason("bad engine manifest version");
        const auto rel = m["file"].toString();
        if (rel.isEmpty() || rel.contains("..") || rel.startsWithChar('/') || rel.contains(":"))
            return reason("bad engine manifest");
        const auto file = dir.getChildFile(rel);
        juce::MemoryBlock data;
        if (!file.loadFileAsData(data) || data.getSize() < 1024) return reason("engine file missing");
        const auto sha = juce::SHA256(data).toHexString();
        if (sha != m["sha256"].toString()) return reason("engine file damaged (checksum)");
        return Loaded{*ver, mAbi, file, sha};
    }

private:
    juce::File dir;
};

}  // namespace sfs
