// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <juce_gui_basics/juce_gui_basics.h>

namespace sfs {

// Flat dark LookAndFeel using the exact style tokens and bundled IBM Plex Sans
// Regular + Bold for JUCE PopupMenu and UpdatePanel (About / Updates).
class SfsLookAndFeel final : public juce::LookAndFeel_V4 {
    juce::Typeface::Ptr regularFace;
    juce::Typeface::Ptr boldFace;

    static juce::Typeface::Ptr makeFace(const void* data, size_t sz) {
        if (data && sz > 0) return juce::Typeface::createSystemTypefaceFor(data, sz);
        return nullptr;
    }

public:
    static constexpr juce::uint32 kGround  = 0xff0f1217;
    static constexpr juce::uint32 kWell    = 0xff0b0e12;
    static constexpr juce::uint32 kSurface = 0xff171b22;
    static constexpr juce::uint32 kRaised  = 0xff202630;
    static constexpr juce::uint32 kHover   = 0xff2a313d;
    static constexpr juce::uint32 kHair    = 0xff2c333f;
    static constexpr juce::uint32 kText    = 0xffe9edf2;
    static constexpr juce::uint32 kDim     = 0xff98a3b3;
    static constexpr juce::uint32 kGold    = 0xfff2c45c;

    SfsLookAndFeel(const void* regData = nullptr, size_t regSize = 0,
                   const void* boldData = nullptr, size_t boldSize = 0)
        : regularFace(makeFace(regData, regSize)), boldFace(makeFace(boldData, boldSize)) {
        setColour(juce::PopupMenu::backgroundColourId, juce::Colour(kSurface));
        setColour(juce::PopupMenu::textColourId, juce::Colour(kText));
        setColour(juce::PopupMenu::headerTextColourId, juce::Colour(kDim));
        setColour(juce::PopupMenu::highlightedBackgroundColourId, juce::Colour(kHover));
        setColour(juce::PopupMenu::highlightedTextColourId, juce::Colour(kText));

        setColour(juce::TextButton::buttonColourId, juce::Colour(kRaised));
        setColour(juce::TextButton::buttonOnColourId, juce::Colour(kHover));
        setColour(juce::TextButton::textColourOffId, juce::Colour(kText));
        setColour(juce::TextButton::textColourOnId, juce::Colour(kText));

        setColour(juce::ToggleButton::textColourId, juce::Colour(kText));
        setColour(juce::ToggleButton::tickColourId, juce::Colour(kGold));
        setColour(juce::ToggleButton::tickDisabledColourId, juce::Colour(kDim));

        setColour(juce::ComboBox::backgroundColourId, juce::Colour(kRaised));
        setColour(juce::ComboBox::textColourId, juce::Colour(kText));
        setColour(juce::ComboBox::outlineColourId, juce::Colour(0x00000000));
        setColour(juce::ComboBox::arrowColourId, juce::Colour(kDim));

        setColour(juce::Label::textColourId, juce::Colour(kText));

        setColour(juce::TextEditor::backgroundColourId, juce::Colour(kWell));
        setColour(juce::TextEditor::textColourId, juce::Colour(kText));
        setColour(juce::TextEditor::outlineColourId, juce::Colour(kHair));
        setColour(juce::TextEditor::focusedOutlineColourId, juce::Colour(kGold));
        setColour(juce::TextEditor::highlightColourId, juce::Colour(kHover));
        setColour(juce::TextEditor::highlightedTextColourId, juce::Colour(kText));
        setColour(juce::TextEditor::shadowColourId, juce::Colour(0x00000000));
        setColour(juce::ScrollBar::thumbColourId, juce::Colour(kHair));
    }

    juce::Font font(float height, bool bold = false) const {
        auto face = bold ? (boldFace ? boldFace : regularFace) : regularFace;
        if (face) return juce::Font(face).withHeight(height);
        return juce::Font(height, bold ? juce::Font::bold : juce::Font::plain);
    }

    juce::Typeface::Ptr getTypefaceForFont(const juce::Font& f) override {
        if (f.isBold() && boldFace) return boldFace;
        if (regularFace) return regularFace;
        return LookAndFeel_V4::getTypefaceForFont(f);
    }

    juce::Font getPopupMenuFont() override { return font(13.0f, false); }
    juce::Font getTextButtonFont(juce::TextButton&, int) override { return font(13.0f, false); }
    juce::Font getComboBoxFont(juce::ComboBox&) override { return font(13.0f, false); }

    juce::Component* getParentComponentForMenuOptions(const juce::PopupMenu::Options& options) override {
        if (auto* parent = options.getParentComponent()) return parent;
        if (auto* target = options.getTargetComponent()) return target->getTopLevelComponent();
        return nullptr;
    }

    void preparePopupMenuWindow(juce::Component& w) override {
        if (!w.isOnDesktop()) w.setOpaque(false);
    }

    void drawPopupMenuBackgroundWithOptions(juce::Graphics& g, int w, int h,
                                            const juce::PopupMenu::Options& options) override {
        if (options.getParentComponent() == nullptr) {
            g.fillAll(juce::Colour(kSurface));
            g.setColour(juce::Colour(kHair));
            g.drawRect(0, 0, w, h, 1);
            return;
        }
        drawPopupMenuBackground(g, w, h);
    }

    void drawPopupMenuBackground(juce::Graphics& g, int w, int h) override {
        g.setColour(juce::Colour(kSurface));
        g.fillRoundedRectangle(0.5f, 0.5f, (float)w - 1.0f, (float)h - 1.0f, 8.0f);
        g.setColour(juce::Colour(kHair));
        g.drawRoundedRectangle(0.5f, 0.5f, (float)w - 1.0f, (float)h - 1.0f, 8.0f, 1.0f);
    }

    void drawButtonBackground(juce::Graphics& g, juce::Button& b, const juce::Colour& bg,
                              bool highlighted, bool down) override {
        auto c = bg;
        if (down) c = c.brighter(0.14f);
        else if (highlighted) c = c.brighter(0.08f);
        if (!b.isEnabled()) c = c.withMultipliedAlpha(0.45f);
        g.setColour(c);
        g.fillRoundedRectangle(b.getLocalBounds().toFloat(), 6.0f);
    }

    void drawComboBox(juce::Graphics& g, int w, int h, bool, int, int, int, int, juce::ComboBox& box) override {
        g.setColour(box.findColour(juce::ComboBox::backgroundColourId));
        g.fillRoundedRectangle(0.0f, 0.0f, (float)w, (float)h, 6.0f);
        juce::Path p;
        const float cx = (float)w - 14.0f, cy = (float)h * 0.5f;
        p.startNewSubPath(cx - 4.0f, cy - 2.0f);
        p.lineTo(cx, cy + 2.5f);
        p.lineTo(cx + 4.0f, cy - 2.0f);
        g.setColour(box.findColour(juce::ComboBox::arrowColourId));
        g.strokePath(p, juce::PathStrokeType(1.5f, juce::PathStrokeType::mitered, juce::PathStrokeType::rounded));
    }

    void drawToggleButton(juce::Graphics& g, juce::ToggleButton& b, bool highlighted, bool) override {
        const auto r = b.getLocalBounds().toFloat();
        const float boxSz = 16.0f;
        const auto box = juce::Rectangle<float>(r.getX(), r.getCentreY() - boxSz * 0.5f, boxSz, boxSz);
        g.setColour(juce::Colour(highlighted ? kHover : kRaised));
        g.fillRoundedRectangle(box, 4.0f);
        if (b.getToggleState()) {
            juce::Path tick;
            tick.startNewSubPath(box.getX() + 3.5f, box.getCentreY() + 0.5f);
            tick.lineTo(box.getX() + 6.8f, box.getBottom() - 4.0f);
            tick.lineTo(box.getRight() - 3.2f, box.getY() + 4.0f);
            g.setColour(juce::Colour(kGold));
            g.strokePath(tick, juce::PathStrokeType(1.8f, juce::PathStrokeType::mitered, juce::PathStrokeType::rounded));
        }
        g.setColour(juce::Colour(kText).withMultipliedAlpha(b.isEnabled() ? 1.0f : 0.5f));
        g.setFont(font(12.5f, false));
        g.drawFittedText(b.getButtonText(),
                         juce::Rectangle<int>((int)box.getRight() + 8, 0, b.getWidth() - (int)box.getRight() - 8, b.getHeight()),
                         juce::Justification::centredLeft, 1);
    }

    void drawCornerResizer(juce::Graphics& g, int w, int h, bool highlighted, bool) override {
        g.setColour(juce::Colour(highlighted ? kDim : 0xff5a6475).withAlpha(highlighted ? 0.80f : 0.45f));
        const float fw = (float)w, fh = (float)h;
        g.drawLine(fw - 11.0f, fh - 2.0f, fw - 2.0f, fh - 11.0f, 1.2f);
        g.drawLine(fw - 6.5f,  fh - 2.0f, fw - 2.0f, fh - 6.5f,  1.2f);
    }
};

}  // namespace sfs
