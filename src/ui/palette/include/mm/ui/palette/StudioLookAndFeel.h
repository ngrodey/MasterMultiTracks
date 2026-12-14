// src/ui/palette — Sleek modern studio LookAndFeel synced to PaletteTokens.
#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include "mm/ui/palette/Palette.h"

namespace mm::ui::palette
{

class StudioLookAndFeel : public juce::LookAndFeel_V4
{
public:
    StudioLookAndFeel();
    ~StudioLookAndFeel() override = default;

    void applyPalette(const PaletteTokens& tokens);
    const PaletteTokens& tokens() const noexcept { return tokens_; }

    void drawButtonBackground(juce::Graphics& g,
                              juce::Button& button,
                              const juce::Colour& backgroundColour,
                              bool shouldDrawButtonAsHighlighted,
                              bool shouldDrawButtonAsDown) override;

    void drawButtonText(juce::Graphics& g,
                        juce::TextButton& button,
                        bool shouldDrawButtonAsHighlighted,
                        bool shouldDrawButtonAsDown) override;

    void drawComboBox(juce::Graphics& g,
                      int width, int height,
                      bool isButtonDown,
                      int buttonX, int buttonY, int buttonW, int buttonH,
                      juce::ComboBox& box) override;

    void positionComboBoxText(juce::ComboBox& box, juce::Label& label) override;

    void drawPopupMenuBackground(juce::Graphics& g, int width, int height) override;

    void drawPopupMenuItem(juce::Graphics& g, const juce::Rectangle<int>& area,
                           bool isSeparator, bool isActive, bool isHighlighted,
                           bool isTicked, bool hasSubMenu,
                           const juce::String& text, const juce::String& shortcutKeyText,
                           const juce::Drawable* icon, const juce::Colour* textColourToUse) override;

    void drawLinearSlider(juce::Graphics& g,
                          int x, int y, int width, int height,
                          float sliderPos, float minSliderPos, float maxSliderPos,
                          juce::Slider::SliderStyle style,
                          juce::Slider& slider) override;

    void drawScrollbar(juce::Graphics& g,
                       juce::ScrollBar& scrollbar,
                       int x, int y, int width, int height,
                       bool isScrollbarVertical,
                       int thumbStartPosition, int thumbSize,
                       bool isMouseOver, bool isMouseDown) override;

    void fillTextEditorBackground(juce::Graphics& g, int width, int height,
                                  juce::TextEditor& editor) override;

    void drawTextEditorOutline(juce::Graphics& g, int width, int height,
                               juce::TextEditor& editor) override;

    void drawToggleButton(juce::Graphics& g,
                          juce::ToggleButton& button,
                          bool shouldDrawButtonAsHighlighted,
                          bool shouldDrawButtonAsDown) override;

    juce::Font getTextButtonFont(juce::TextButton&, int buttonHeight) override;
    juce::Font getComboBoxFont(juce::ComboBox&) override;
    juce::Font getPopupMenuFont() override;
    juce::Font getLabelFont(juce::Label&) override;

private:
    PaletteTokens tokens_;
};

// Apply the global studio LookAndFeel with the given palette tokens.
// Automatically unregisters before JUCE GUI shutdown via juce::DeletedAtShutdown.
void installGlobalStudioLookAndFeel(const PaletteTokens& tokens);

// Stronger, high-legibility studio typography helpers (cached system font lookup).
// Cross-platform: Windows (Segoe UI Semibold / Cascadia Mono), macOS (SF Pro / SF Mono),
// Linux (Ubuntu / Noto Sans / DejaVu Sans / JetBrains Mono).
juce::Font studioFont(float sizePx, bool bold = false);
juce::Font studioMonoFont(float sizePx, bool bold = false);

// Paints a seamless, low-distortion window-wide ambient gradient backdrop across
// the given component without washing out foreground EQ curves, waveforms, or UI.
void paintStudioBackdrop(juce::Graphics& g,
                         const juce::Component& comp,
                         const PaletteTokens& pal,
                         float panelVeilAlpha = 0.0f);

// Pioneer CDJ-3000 / Rekordbox style 3-Band DJ Deck Waveform renderer.
// Uses real stored 2048 peak/RMS buckets + 5-band 100ms spectral series
// (combined into Low 20-250 Hz, Mid 250 Hz-6 kHz, High 6-20 kHz), synced to
// the active PaletteTokens (djLow / djMid / djHigh) with clip peak caps.
struct ThreeBandWaveformInput
{
    const std::vector<std::int16_t>* wavePeak = nullptr;
    const std::vector<std::int16_t>* waveRms = nullptr;
    const std::vector<std::vector<float>>* bandFrames = nullptr; // [5][hops] dBFS
    const std::vector<float>* tpTiles = nullptr;                 // [hops] dBTP
    double clipThresholdDbtp = -0.3;
    float alpha = 1.0f;
    bool splitAtPlayhead = false;
    float playheadX = 0.0f;
};

void drawThreeBandDjWaveform(juce::Graphics& g,
                             juce::Rectangle<float> area,
                             const ThreeBandWaveformInput& in,
                             const PaletteTokens& pal);

} // namespace mm::ui::palette
