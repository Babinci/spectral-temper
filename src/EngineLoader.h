// SPDX-License-Identifier: GPL-3.0-or-later
// Cross-platform refcounted loader for versioned Spectral Temper engine shared
// libraries (engine-<version>.so / .dll / .dylib). Uses JUCE's DynamicLibrary
// (dlopen RTLD_LOCAL|RTLD_NOW on POSIX, LoadLibraryW on Windows) so old engine
// binaries unload cleanly once every active Core and Editor reference drops.
#pragma once
#include <juce_core/juce_core.h>
#include <juce_cryptography/juce_cryptography.h>
#include "EngineApi.h"
#include "Version.h"
#include <cstdio>
#include <filesystem>
#include <memory>

namespace sfs {

inline juce::String engineLibExt() {
#if JUCE_WINDOWS
    return ".dll";
#elif JUCE_MAC
    return ".dylib";
#else
    return ".so";
#endif
}

inline juce::String engineLibFilename(const juce::String& version) {
    return "engine-" + version.replaceCharacter('+', '_') + engineLibExt();
}

// File::replaceWithData reports success when the disk is full. A cut library crashes the host as soon as it is opened,
// so nothing is opened or named in the manifest unless every byte is in the file.
inline bool writeWhole(const juce::File& file, const void* data, size_t size) {
    bool ok = false;
    {
        juce::FileOutputStream out(file);
        if (out.openedOk() && out.setPosition(0) && out.truncate().wasOk() && out.write(data, size)) {
            out.flush();
            ok = out.getStatus().wasOk();
        }
    }
    ok = ok && file.getSize() == (juce::int64)size;
    if (!ok) file.deleteFile();
    return ok;
}

// File::createDirectory fails when another host makes the same folder at the same moment.
inline bool makeFolder(const juce::File& folder) {
    for (int i = 0; i < 5 && !folder.isDirectory(); ++i) folder.createDirectory();
    return folder.isDirectory();
}

// Replaces `target` in one step, so another instance always finds the old file or the new one.
// File::moveFileTo deletes the target first.
inline bool replaceInOneStep(const juce::File& from, const juce::File& target) {
    std::error_code moved;
#if JUCE_WINDOWS
    std::filesystem::rename(from.getFullPathName().toWideCharPointer(), target.getFullPathName().toWideCharPointer(), moved);
#else
    std::filesystem::rename(from.getFullPathName().toRawUTF8(), target.getFullPathName().toRawUTF8(), moved);
#endif
    return !moved;
}

struct ProbedEngine {
    uint32_t shimAbi = 0;
    uint32_t paramCount = 0;
    Version version;
};

struct LoadedEngineLib {
    juce::DynamicLibrary dyn;
    const sfs_engine_api_v1* api = nullptr;
    juce::File path;
    juce::String id;       // "bundled" or SHA-256
    juce::String version;

    ~LoadedEngineLib() {
        const bool had = api != nullptr;
        const auto ver = version;
        api = nullptr;
        dyn.close();
        if (had) {
            const auto now = juce::Time::getCurrentTime();
            std::fprintf(stderr, "Spectral Temper %s.%03d: unloaded engine library %s\n",
                         now.formatted("%H:%M:%S").toRawUTF8(), now.getMilliseconds(), ver.toRawUTF8());
        }
    }
};

// Loads a shared library and verifies its C ABI entry point, shim ABI, parameter count and version.
inline std::shared_ptr<LoadedEngineLib> loadEngineLib(const juce::File& file,
                                                      const juce::String& id,
                                                      uint32_t expectedShimAbi,
                                                      juce::String* why = nullptr) {
    auto fail = [&](const juce::String& msg) -> std::shared_ptr<LoadedEngineLib> {
        if (why) *why = msg;
        return {};
    };
    if (!file.existsAsFile()) return fail("engine library file missing: " + file.getFileName());
    auto lib = std::make_shared<LoadedEngineLib>();
    lib->path = file;
    lib->id = id;
    if (!lib->dyn.open(file.getFullPathName()))
        return fail("cannot load engine library " + file.getFileName());
    auto* fn = reinterpret_cast<sfs_engine_entry_fn>(lib->dyn.getFunction(SFS_ENGINE_ENTRY_SYMBOL));
    if (!fn) return fail("engine library lacks " + juce::String(SFS_ENGINE_ENTRY_SYMBOL));
    const auto* api = fn();
    if (!api || api->struct_size < sizeof(sfs_engine_api_v1))
        return fail("engine library ABI table is incomplete");
    if (api->shim_abi != expectedShimAbi)
        return fail("engine needs shim ABI " + juce::String((int)api->shim_abi)
                    + " (this plug-in has " + juce::String((int)expectedShimAbi) + ")");
    if (api->param_count != SFS_PARAM_COUNT)
        return fail("engine parameter count mismatch");
    if (!api->version || !*api->version) return fail("engine library has no version");
    const auto ver = Version::parse(juce::String::fromUTF8(api->version));
    if (!ver) return fail("engine library has invalid version");
    lib->api = api;
    lib->version = ver->text;
    return lib;
}

// Probes an engine shared library on disk (validates entry point & metadata, then unloads immediately).
inline std::optional<ProbedEngine> probeEngineLib(const juce::File& file, juce::String* why = nullptr) {
    auto fail = [&](const juce::String& msg) -> std::optional<ProbedEngine> {
        if (why) *why = msg;
        return std::nullopt;
    };
    if (!file.existsAsFile()) return fail("engine file missing");
    juce::DynamicLibrary dyn;
    if (!dyn.open(file.getFullPathName())) return fail("cannot open engine library");
    auto* fn = reinterpret_cast<sfs_engine_entry_fn>(dyn.getFunction(SFS_ENGINE_ENTRY_SYMBOL));
    if (!fn) return fail("not a Spectral Temper engine library");
    const auto* api = fn();
    if (!api || api->struct_size < sizeof(sfs_engine_api_v1) || !api->version)
        return fail("damaged Spectral Temper engine library");
    const auto ver = Version::parse(juce::String::fromUTF8(api->version));
    if (!ver) return fail("engine library version is invalid");
    ProbedEngine out{api->shim_abi, api->param_count, *ver};
    dyn.close();
    return out;
}

// Resolves the bundled engine shared library: prefers the sibling next to this
// plug-in binary (VST3 / macOS CLAP), otherwise extracts the embedded gzip copy
// atomically into <enginesDir>/bundled-<version>/ (single-file CLAP & tests).
inline juce::File resolveBundledEngineFile(const juce::File& moduleBinary,
                                           const juce::File& enginesDir,
                                           const char* bundledName,
                                           const unsigned char* gzData,
                                           size_t gzSize,
                                           const char* expectedSha256,
                                           juce::String* why = nullptr) {
    const juce::String name = juce::String::fromUTF8(bundledName);
    const auto sibling = moduleBinary.getParentDirectory().getChildFile(name);
    if (sibling.existsAsFile()) return sibling;

    const auto cacheDir = enginesDir.getChildFile("bundled-" + juce::String::fromUTF8(expectedSha256).substring(0, 12));
    const auto target = cacheDir.getChildFile(name);
    if (target.existsAsFile()) {
        juce::MemoryBlock existing;
        if (target.loadFileAsData(existing) && juce::SHA256(existing).toHexString() == juce::String::fromUTF8(expectedSha256))
            return target;
    }
    if (!gzData || gzSize == 0) {
        if (why) *why = "bundled engine data unavailable";
        return {};
    }
    // Another copy may be making the same folders right now.
    if (!makeFolder(cacheDir)) {
        if (why) *why = "cannot create bundled engine cache folder";
        return {};
    }
    juce::MemoryInputStream gzIn(gzData, gzSize, false);
    juce::GZIPDecompressorInputStream gunzip(&gzIn, false, juce::GZIPDecompressorInputStream::gzipFormat);
    juce::MemoryBlock raw;
    gunzip.readIntoMemoryBlock(raw);
    if (raw.getSize() == 0 || juce::SHA256(raw).toHexString() != juce::String::fromUTF8(expectedSha256)) {
        if (why) *why = "bundled engine checksum mismatch";
        return {};
    }
    const auto tmp = cacheDir.getChildFile(name + "." + juce::String::toHexString(juce::Random::getSystemRandom().nextInt64()) + ".tmp");
    if (!writeWhole(tmp, raw.getData(), raw.getSize())) {
        if (why) *why = "cannot write bundled engine";
        return {};
    }
    tmp.setExecutePermission(true);
    if (!replaceInOneStep(tmp, target)) {
        tmp.deleteFile();
        juce::MemoryBlock existing;
        if (target.existsAsFile() && target.loadFileAsData(existing)
            && juce::SHA256(existing).toHexString() == juce::String::fromUTF8(expectedSha256))
            return target;
        if (why) *why = "cannot place bundled engine";
        return {};
    }
    return target;
}

}  // namespace sfs
