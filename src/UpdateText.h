// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <juce_core/juce_core.h>

// What Update says about an install. REAPER is named only inside REAPER.
namespace sfs {
struct UpdateText {
    juce::String host;
    static juce::String hostName(bool inReaper) { return inReaper ? "REAPER" : "your DAW"; }

    juce::String installed(const juce::String& version) const {
        return version + " is installed. Restart " + host + " to use it";
    }
    juce::String installerOpened() const {
        return "Close " + host + ", finish the installer, then open " + host + " again";
    }
    juce::String beforeInstall() const {
        return "Some updates apply at once in every open instance. Others replace the plug-in and need one restart of "
             + host + ". This window says which after the install.";
    }
    static juce::String needsRestart() {
        return "This update replaces the whole plug-in. Until the restart you keep working with the old version.";
    }
    static juce::String runsNow(bool latencyChanged) {
        return latencyChanged
            ? "The new version is already running, no restart needed. Its delay changed: stop playback and start it again."
            : "The new version is already running, no restart needed.";
    }
};
}  // namespace sfs
