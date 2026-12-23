// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include <juce_audio_processors/juce_audio_processors.h>
#include "EngineHub.h"
#include "SfsLookAndFeel.h"
#include "Updater.h"

inline juce::String detectHostName() {
    const juce::PluginHostType ht;
    const auto hostFile = juce::File::getSpecialLocation(juce::File::hostApplicationPath);
    const auto exe = hostFile.getFileNameWithoutExtension();
    if (ht.isReaper() || exe.containsIgnoreCase("reaper"))
        return "REAPER";
    const auto desc = juce::String::fromUTF8(ht.getHostDescription());
    if (desc.isNotEmpty() && !desc.equalsIgnoreCase("Unknown"))
        return desc;
    if (exe.isNotEmpty())
        return exe;
    return "Unknown DAW";
}

inline bool runningInReaper() {
    return detectHostName() == "REAPER";
}

// One updater per process, shared by every open instance. An engine library it
// installs reaches every open VST3 and CLAP instance through the hub.
struct SharedUpdater {
    juce::SharedResourcePointer<sfs::EngineHub> hub;
    sfs::Updater updater{[this] {
        sfs::Updater::Options o;
        o.current = SFS_VERSION;
        o.shimAbi = SFS_SHIM_ABI;
        o.host = runningInReaper() ? "REAPER" : "your DAW";
        // Tests point the updater at a fake release server on this machine (only http://127.0.0.1 or https).
        if (auto api = juce::SystemStats::getEnvironmentVariable("SFS_UPDATE_API", {}); api.isNotEmpty()) o.api = api;
        o.engineInstalled = [this] {
            sfs::log("engine library installed by Update; switching every open instance");
            hub->refresh();
        };
        return o;
    }()};
};

// The Updates card of the native formats, opened from the always-visible header Updates chip.
class UpdatePanel final : public juce::Component {
    juce::SharedResourcePointer<SharedUpdater> shared;
    std::function<juce::String()> engine;
    std::function<juce::String()> version;
    std::function<bool()> latencyChanged;
    std::function<void()> onFeedback;
    sfs::SfsLookAndFeel& lf;
    juce::Label title, status, engineLine, howLine, channelLabel, privacy, script, trademark;
    juce::TextButton checkNow{"Check for updates"}, update{"Update"}, feedback{"Feedback..."}, page{"Open download page"}, close{"x"};
    juce::ToggleButton onOpen{"Check when the plugin opens"};
    juce::ComboBox channel;
    sfs::Channel shownChannel{};

    static int channelToId(sfs::Channel c) {
        switch (c) {
            case sfs::Channel::stable: return 1;
            case sfs::Channel::beta:   return 2;
            case sfs::Channel::latest: return 3;
        }
        return 2;
    }
    static sfs::Channel idToChannel(int id) {
        if (id == 1) return sfs::Channel::stable;
        if (id == 3) return sfs::Channel::latest;
        return sfs::Channel::beta;
    }
    static juce::String formatName() {
        const auto b = sfs::runningBundle(juce::File::getSpecialLocation(juce::File::currentExecutableFile));
        return b ? (b->first == sfs::Format::vst3 ? "VST3" : "CLAP") : "";
    }
    void styleLabel(juce::Label& l, float size, bool bold, juce::uint32 c) {
        l.setFont(lf.font(size, bold));
        l.setColour(juce::Label::textColourId, juce::Colour(c));
        l.setJustificationType(juce::Justification::centredLeft);
        l.setMinimumHorizontalScale(1.0f);
    }
public:
    UpdatePanel(std::function<juce::String()> engineText,
                std::function<juce::String()> versionText,
                std::function<bool()> latencyChangedFn,
                std::function<void()> onFeedbackFn,
                sfs::SfsLookAndFeel& look)
        : engine(std::move(engineText)), version(std::move(versionText)),
          latencyChanged(std::move(latencyChangedFn)), onFeedback(std::move(onFeedbackFn)), lf(look) {
        setLookAndFeel(&lf);
        title.setText(sfs::product + " " + version() + "  " + formatName(), juce::dontSendNotification);
        styleLabel(title, 15.0f, true, sfs::SfsLookAndFeel::kText);
        styleLabel(status, 13.0f, false, sfs::SfsLookAndFeel::kText);
        styleLabel(engineLine, 12.0f, false, sfs::SfsLookAndFeel::kDim);
        styleLabel(howLine, 11.5f, false, sfs::SfsLookAndFeel::kDim);
        styleLabel(channelLabel, 12.0f, false, sfs::SfsLookAndFeel::kDim);
        channelLabel.setText("Channel:", juce::dontSendNotification);
        styleLabel(privacy, 11.5f, false, sfs::SfsLookAndFeel::kDim);
        privacy.setText("Checks only when you ask. Sends GitHub the request alone: no audio, settings or IDs.",
                        juce::dontSendNotification);
        styleLabel(script, 11.5f, false, sfs::SfsLookAndFeel::kDim);
        if (runningInReaper())
            script.setText("The REAPER script (JSFX) is not updated here. Update it in ReaPack or replace its file.",
                           juce::dontSendNotification);
        styleLabel(trademark, 10.5f, false, sfs::SfsLookAndFeel::kDim);
        trademark.setText("VST is a registered trademark of Steinberg Media Technologies GmbH.",
                          juce::dontSendNotification);
        onOpen.setToggleState(updater().checkOnOpen(), juce::dontSendNotification);
        onOpen.onClick = [this] { updater().setCheckOnOpen(onOpen.getToggleState()); };
        channel.addItem(sfs::channelLabel(sfs::Channel::stable), 1);
        channel.addItem(sfs::channelLabel(sfs::Channel::beta), 2);
        channel.addItem(sfs::channelLabel(sfs::Channel::latest), 3);
        shownChannel = updater().channel();
        channel.setSelectedId(channelToId(shownChannel), juce::dontSendNotification);
        channel.onChange = [this] { updater().setChannel(idToChannel(channel.getSelectedId())); };
        checkNow.onClick = [this] { updater().check(); };
        update.onClick = [this] { updater().install(); };
        feedback.onClick = [this] {
            setVisible(false);
            if (onFeedback) onFeedback();
        };
        page.onClick = [] { juce::URL(sfs::releasesPage).launchInDefaultBrowser(); };
        close.onClick = [this] { setVisible(false); };
        update.setColour(juce::TextButton::buttonColourId, juce::Colour(sfs::SfsLookAndFeel::kGold));
        update.setColour(juce::TextButton::textColourOffId, juce::Colour(sfs::SfsLookAndFeel::kGround));
        update.setColour(juce::TextButton::textColourOnId, juce::Colour(sfs::SfsLookAndFeel::kGround));
        for (auto* c : std::initializer_list<juce::Component*>{&title, &status, &engineLine, &howLine, &channelLabel, &privacy, &script, &trademark, &checkNow, &update, &feedback, &page, &close, &onOpen, &channel})
            addAndMakeVisible(c);
        refresh();
    }
    ~UpdatePanel() override { setLookAndFeel(nullptr); }
    sfs::Updater& updater() { return shared->updater; }

    // Called by the editor's timer; returns header chip state:
    // 0 = idle/failed, 1 = update available, 2 = installed (restart needed),
    // 3 = updated live in place, 4 = checking, 5 = up to date.
    int refresh() {
        using S = sfs::Updater::State;
        const auto s = updater().snapshot();
        const bool busy = s.state == S::checking || s.state == S::installing;
        const juce::String host = runningInReaper() ? "REAPER" : "your DAW";
        const auto activeCh = updater().channel();
        // Follow a choice made in another window. The menu reports a choice a moment after it shows it, so
        // comparing with the menu itself put the old channel back and the click was lost.
        if (activeCh != shownChannel) {
            shownChannel = activeCh;
            channel.setSelectedId(channelToId(activeCh), juce::dontSendNotification);
        }
        title.setText(sfs::product + " " + version() + "  " + formatName(), juce::dontSendNotification);
        status.setText(s.text.isEmpty() ? "Click to check " + sfs::channelLabel(activeCh) + " for a newer version." : s.text,
                       juce::dontSendNotification);
        engineLine.setText(engine(), juce::dontSendNotification);
        const bool latChanged = latencyChanged && latencyChanged();
        if (s.state == S::installed && !s.restart) {
            howLine.setColour(juce::Label::textColourId, juce::Colour(sfs::SfsLookAndFeel::kText));
            howLine.setText(latChanged
                ? "Applied live in every open instance - no restart needed. Latency changed: VST3 hosts apply it at next play start."
                : "Applied live in every open instance (50 ms crossfade) - no restart needed.",
                juce::dontSendNotification);
        } else if (s.state == S::installed && s.restart) {
            howLine.setColour(juce::Label::textColourId, juce::Colour(sfs::SfsLookAndFeel::kGold));
            howLine.setText("Staged on disk. This update changed the host shim, so restart " + host + " to finish.",
                            juce::dontSendNotification);
        } else if (s.hint.isNotEmpty()) {
            howLine.setColour(juce::Label::textColourId, juce::Colour(sfs::SfsLookAndFeel::kText));
            howLine.setText(s.hint, juce::dontSendNotification);
        } else {
            howLine.setColour(juce::Label::textColourId, juce::Colour(sfs::SfsLookAndFeel::kDim));
            howLine.setText("Updates swap the sound engine and UI live without restarting " + host + ". If latency changes, VST3 hosts apply it at next play start.",
                            juce::dontSendNotification);
        }
        if (s.state == S::available && s.release) {
            const auto& vt = s.release->version.text;
            const auto shortVer = vt.containsChar('-') ? vt.fromFirstOccurrenceOf("-", false, false) : vt;
            update.setButtonText(shortVer + " available - Update");
        }
        update.setVisible(s.state == S::available);
        page.setVisible(s.state == S::failed || s.state == S::available);
        checkNow.setEnabled(!busy && !(s.state == S::installed && s.restart));
        if (s.state == S::available) return 1;
        if (s.state == S::installed) return s.restart ? 2 : 3;
        if (s.state == S::checking || s.state == S::installing) return 4;
        if (s.state == S::current) return 5;
        return 0;
    }
    void paint(juce::Graphics& g) override {
        auto b = getLocalBounds().toFloat().reduced(0.5f);
        g.setColour(juce::Colour(sfs::SfsLookAndFeel::kSurface));
        g.fillRoundedRectangle(b, 10.0f);
        g.setColour(juce::Colour(sfs::SfsLookAndFeel::kHair));
        g.drawRoundedRectangle(b, 10.0f, 1.0f);
    }
    void resized() override {
        auto r = getLocalBounds().reduced(16, 12);
        auto top = r.removeFromTop(28);
        close.setBounds(top.removeFromRight(28));
        title.setBounds(top);
        r.removeFromTop(4);
        status.setBounds(r.removeFromTop(22));
        engineLine.setBounds(r.removeFromTop(18));
        r.removeFromTop(2);
        howLine.setBounds(r.removeFromTop(34));
        r.removeFromTop(6);
        auto row = r.removeFromTop(30);
        checkNow.setBounds(row.removeFromLeft(156));
        row.removeFromLeft(8);
        update.setBounds(row);
        r.removeFromTop(8);
        row = r.removeFromTop(28);
        channelLabel.setBounds(row.removeFromLeft(56));
        row.removeFromLeft(4);
        channel.setBounds(row.removeFromLeft(186));
        row.removeFromLeft(10);
        onOpen.setBounds(row);
        r.removeFromTop(8);
        auto actions = r.removeFromTop(28);
        feedback.setBounds(actions.removeFromLeft(116));
        actions.removeFromLeft(8);
        page.setBounds(actions.removeFromLeft(172));
        r.removeFromTop(4);
        privacy.setBounds(r.removeFromTop(17));
        script.setBounds(r.removeFromTop(17));
        r.removeFromTop(2);
        trademark.setBounds(r.removeFromTop(16));
    }
};
