// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include "Feedback.h"
#include "SfsLookAndFeel.h"

// Native Feedback modal opened from the Updates card ("Feedback...").
// Shows the user the exact report text live before they choose to open a
// prefilled GitHub issue in their browser or copy the text to the clipboard.
// Zero background telemetry and zero embedded credentials.
class FeedbackPanel final : public juce::Component, private juce::TextEditor::Listener {
    sfs::SfsLookAndFeel& lf;
    sfs::FeedbackDraft baseDraft;

    juce::Label title, subtitle, happenedLabel, expectedLabel, emailLabel, previewLabel, statusLabel;
    juce::TextEditor happened, expected, email, preview;
    juce::ToggleButton includePoints{"Include current point layout"};
    juce::TextButton openGithub{"Open in GitHub"}, copyText{"Copy to clipboard"}, closeBtn{"x"};

    void styleLabel(juce::Label& l, float size, bool bold, juce::uint32 c) {
        l.setFont(lf.font(size, bold));
        l.setColour(juce::Label::textColourId, juce::Colour(c));
        l.setJustificationType(juce::Justification::centredLeft);
        l.setMinimumHorizontalScale(1.0f);
    }

    void styleEditor(juce::TextEditor& ed, bool multi, bool readOnly, const juce::String& placeholder) {
        ed.setMultiLine(multi, true);
        ed.setReturnKeyStartsNewLine(multi);
        ed.setScrollbarsShown(multi);
        ed.setReadOnly(readOnly);
        ed.setFont(lf.font(readOnly ? 11.5f : 12.5f, false));
        ed.setColour(juce::TextEditor::backgroundColourId, juce::Colour(readOnly ? sfs::SfsLookAndFeel::kGround : sfs::SfsLookAndFeel::kWell));
        ed.setColour(juce::TextEditor::textColourId, juce::Colour(readOnly ? sfs::SfsLookAndFeel::kDim : sfs::SfsLookAndFeel::kText));
        ed.setColour(juce::TextEditor::outlineColourId, juce::Colour(sfs::SfsLookAndFeel::kHair));
        ed.setColour(juce::TextEditor::focusedOutlineColourId, juce::Colour(sfs::SfsLookAndFeel::kGold));
        ed.setColour(juce::TextEditor::highlightColourId, juce::Colour(sfs::SfsLookAndFeel::kHover));
        ed.setColour(juce::TextEditor::highlightedTextColourId, juce::Colour(sfs::SfsLookAndFeel::kText));
        ed.setColour(juce::CaretComponent::caretColourId, juce::Colour(sfs::SfsLookAndFeel::kGold));
        if (placeholder.isNotEmpty())
            ed.setTextToShowWhenEmpty(placeholder, juce::Colour(sfs::SfsLookAndFeel::kDim).withAlpha(0.65f));
    }

    sfs::FeedbackDraft currentDraft() const {
        sfs::FeedbackDraft d = baseDraft;
        d.happened = happened.getText();
        d.expected = expected.getText();
        d.email = email.getText();
        d.includePoints = includePoints.getToggleState();
        return d;
    }

    void updatePreview() {
        const auto body = sfs::buildFeedbackBody(currentDraft());
        preview.setText(body, false);
        bool truncated = false;
        (void)sfs::buildFeedbackIssueUrl(currentDraft(), &truncated);
        if (truncated)
            statusLabel.setText("Long report: GitHub link trims to URL limit; Copy keeps all text.", juce::dontSendNotification);
    }

    void textEditorTextChanged(juce::TextEditor&) override { updatePreview(); }
    void textEditorEscapeKeyPressed(juce::TextEditor&) override { setVisible(false); }

public:
    explicit FeedbackPanel(sfs::SfsLookAndFeel& look) : lf(look) {
        setLookAndFeel(&lf);
        setWantsKeyboardFocus(true);

        styleLabel(title, 15.0f, true, sfs::SfsLookAndFeel::kText);
        title.setText("Send feedback", juce::dontSendNotification);
        styleLabel(subtitle, 11.5f, false, sfs::SfsLookAndFeel::kDim);
        subtitle.setText("Nothing is sent until you click below. Opens a prefilled GitHub issue or copies text.",
                         juce::dontSendNotification);
        styleLabel(happenedLabel, 12.0f, true, sfs::SfsLookAndFeel::kText);
        happenedLabel.setText("What happened", juce::dontSendNotification);
        styleLabel(expectedLabel, 12.0f, true, sfs::SfsLookAndFeel::kText);
        expectedLabel.setText("What you expected", juce::dontSendNotification);
        styleLabel(emailLabel, 12.0f, false, sfs::SfsLookAndFeel::kDim);
        emailLabel.setText("Optional email", juce::dontSendNotification);
        styleLabel(previewLabel, 12.0f, true, sfs::SfsLookAndFeel::kText);
        previewLabel.setText("Exact text to be sent (auto-filled)", juce::dontSendNotification);
        styleLabel(statusLabel, 11.5f, false, sfs::SfsLookAndFeel::kDim);
        statusLabel.setText("Zero background telemetry.", juce::dontSendNotification);

        styleEditor(happened, true, false, "Describe what went wrong or what felt off...");
        styleEditor(expected, true, false, "What you expected to happen instead...");
        styleEditor(email, false, false, "optional (public if posted on GitHub)");
        styleEditor(preview, true, true, {});
        happened.addListener(this);
        expected.addListener(this);
        email.addListener(this);

        includePoints.setToggleState(false, juce::dontSendNotification);
        includePoints.onClick = [this] { updatePreview(); };

        openGithub.setColour(juce::TextButton::buttonColourId, juce::Colour(sfs::SfsLookAndFeel::kGold));
        openGithub.setColour(juce::TextButton::textColourOffId, juce::Colour(sfs::SfsLookAndFeel::kGround));
        openGithub.setColour(juce::TextButton::textColourOnId, juce::Colour(sfs::SfsLookAndFeel::kGround));
        openGithub.onClick = [this] {
            bool truncated = false;
            const auto url = sfs::buildFeedbackIssueUrl(currentDraft(), &truncated);
            juce::URL(url).launchInDefaultBrowser();
            statusLabel.setText(truncated
                ? "Opened in browser (shortened for URL limit - use Copy for full text)."
                : "Opened prefilled GitHub issue in your browser.",
                juce::dontSendNotification);
        };
        copyText.onClick = [this] {
            juce::SystemClipboard::copyTextToClipboard(sfs::buildFeedbackBody(currentDraft()));
            statusLabel.setText("Copied to clipboard - paste anywhere without a GitHub account.",
                                juce::dontSendNotification);
        };
        closeBtn.onClick = [this] { setVisible(false); };

        for (auto* c : std::initializer_list<juce::Component*>{
                 &title, &subtitle, &happenedLabel, &happened, &expectedLabel, &expected,
                 &emailLabel, &email, &includePoints, &previewLabel, &preview,
                 &openGithub, &copyText, &statusLabel, &closeBtn})
            addAndMakeVisible(c);
    }

    ~FeedbackPanel() override {
        happened.removeListener(this);
        expected.removeListener(this);
        email.removeListener(this);
        setLookAndFeel(nullptr);
    }

    void openWith(const sfs::FeedbackDraft& draft) {
        baseDraft = draft;
        statusLabel.setText("Zero background telemetry.", juce::dontSendNotification);
        updatePreview();
        setVisible(true);
        toFront(true);
        happened.grabKeyboardFocus();
    }

    bool keyPressed(const juce::KeyPress& k) override {
        if (k.isKeyCode(juce::KeyPress::escapeKey)) {
            setVisible(false);
            return true;
        }
        return false;
    }

    void paint(juce::Graphics& g) override {
        auto b = getLocalBounds().toFloat().reduced(0.5f);
        g.setColour(juce::Colour(sfs::SfsLookAndFeel::kSurface));
        g.fillRoundedRectangle(b, 10.0f);
        g.setColour(juce::Colour(sfs::SfsLookAndFeel::kHair));
        g.drawRoundedRectangle(b, 10.0f, 1.0f);
    }

    void resized() override {
        auto r = getLocalBounds().reduced(14, 10);
        auto top = r.removeFromTop(24);
        closeBtn.setBounds(top.removeFromRight(26));
        title.setBounds(top);
        subtitle.setBounds(r.removeFromTop(16));
        r.removeFromTop(6);

        const bool compact = getHeight() < 420;
        happenedLabel.setBounds(r.removeFromTop(16));
        happened.setBounds(r.removeFromTop(compact ? 42 : 56));
        r.removeFromTop(4);

        expectedLabel.setBounds(r.removeFromTop(16));
        expected.setBounds(r.removeFromTop(compact ? 36 : 48));
        r.removeFromTop(6);

        auto optRow = r.removeFromTop(24);
        emailLabel.setBounds(optRow.removeFromLeft(90));
        optRow.removeFromLeft(4);
        email.setBounds(optRow.removeFromLeft(juce::jmin(210, optRow.getWidth() / 2)));
        optRow.removeFromLeft(10);
        includePoints.setBounds(optRow);
        r.removeFromTop(6);

        auto footer = r.removeFromBottom(compact ? 42 : 44);
        auto btnRow = footer.removeFromTop(26);
        openGithub.setBounds(btnRow.removeFromLeft(138));
        btnRow.removeFromLeft(8);
        copyText.setBounds(btnRow.removeFromLeft(144));
        footer.removeFromTop(2);
        statusLabel.setBounds(footer);
        r.removeFromBottom(6);

        previewLabel.setBounds(r.removeFromTop(16));
        preview.setBounds(r);
    }
};
