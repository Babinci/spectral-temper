// SPDX-License-Identifier: GPL-3.0-or-later
// Lists a finished edit in REAPER's undo history at once.
//
// REAPER adds an edit to its undo list about half a second after the last change. An undo before that
// skips the edit and takes back the step before it. Other hosts give no such functions, and nothing happens there.
#pragma once
#include <pluginterfaces/base/funknown.h>
#include <pluginterfaces/base/smartpointer.h>
#include <clap-juce-extensions/clap-juce-extensions.h>

namespace sfs {

// The part of REAPER's VST3 host interface that is used here.
class ReaperHost : public Steinberg::FUnknown {
public:
    virtual void* PLUGIN_API getReaperApi(Steinberg::FIDString name) = 0;
    virtual void* PLUGIN_API getReaperParent(Steinberg::uint32 what) = 0;
};

// The CLAP wrapper keeps the host it creates a plug-in for in a private member. REAPER needs that pointer to
// name the project of one plug-in, so an explicit instantiation reads it.
const clap_host* creatingClapHost();
template <const clap_host** Member> struct ClapHostReader {
    friend const clap_host* creatingClapHost() { return *Member; }
};
template struct ClapHostReader<&clap_juce_extensions::clap_juce_audio_processor_capabilities::clapHostStatic>;

class HostUndo {
    enum Context { take = 2, project = 3 };
    enum Changed { trackFx = 2, items = 4 };
    using Begin = void (*)(void*);
    using End = void (*)(void*, const char*, int);
    using ClapContext = void* (*)(const clap_host*, int);

    Begin begin = nullptr;
    End end = nullptr;
    Steinberg::IPtr<ReaperHost> vst3;
    const clap_host* clap = nullptr;
    ClapContext clapContext = nullptr;

    void* context(Context what) const {
        return vst3 ? vst3->getReaperParent((Steinberg::uint32)what) : clapContext ? clapContext(clap, what) : nullptr;
    }

public:
    // Call while the CLAP wrapper creates the plug-in.
    void connectClap() {
        struct Info { int version; void* window; int (*add)(const char*, void*); void* (*get)(const char*); };
        clap = creatingClapHost();
        auto* info = clap ? static_cast<const Info*>(clap->get_extension(clap, "cockos.reaper_extension")) : nullptr;
        if (!info || !info->get) return;
        begin = reinterpret_cast<Begin>(info->get("Undo_BeginBlock2"));
        end = reinterpret_cast<End>(info->get("Undo_EndBlock2"));
        clapContext = reinterpret_cast<ClapContext>(info->get("clap_get_reaper_context"));
    }
    void connectVst3(Steinberg::FUnknown* host) {
        static const Steinberg::TUID id = INLINE_UID(0x79655E36, 0x77EE4267, 0xA573FEF7, 0x4912C27C);
        void* found = nullptr;
        if (!host || host->queryInterface(id, &found) != Steinberg::kResultOk || !found) return;
        vst3 = Steinberg::owned(static_cast<ReaperHost*>(found));
        begin = reinterpret_cast<Begin>(vst3->getReaperApi("Undo_BeginBlock2"));
        end = reinterpret_cast<End>(vst3->getReaperApi("Undo_EndBlock2"));
    }
    bool onClapTake() const { return clapContext && context(take); }
    // Message thread, after the last gesture of the edit has ended.
    void listEdit() const {
        auto* where = begin && end ? context(project) : nullptr;
        if (!where) return;
        begin(where);
        // REAPER does not notice by itself that a CLAP on a take has changed.
        if (onClapTake())
            if (auto* state = static_cast<const clap_host_state*>(clap->get_extension(clap, CLAP_EXT_STATE))) state->mark_dirty(clap);
        end(where, "Edit Spectral Temper", context(take) ? items : trackFx);
    }
};

}  // namespace sfs
