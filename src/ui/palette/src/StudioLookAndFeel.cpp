// src/ui/palette — Material Design 3 (M3) StudioLookAndFeel implementation:
// tonal elevation surfaces, full-pill / 8dp / 12dp shape scale, 8%/12% M3 state
// layers, M3 vertical-handle slider, M3 elevated menus, and M3 outlined fields.
#include "mm/ui/palette/StudioLookAndFeel.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <juce_events/juce_events.h>

namespace mm::ui::palette
{
namespace
{
class GlobalStudioLafHolder : public juce::DeletedAtShutdown
{
public:
    GlobalStudioLafHolder()
    {
        juce::LookAndFeel::setDefaultLookAndFeel(&laf_);
    }

    ~GlobalStudioLafHolder() override
    {
        if (&juce::LookAndFeel::getDefaultLookAndFeel() == &laf_)
            juce::LookAndFeel::setDefaultLookAndFeel(nullptr);
    }

    StudioLookAndFeel& laf() noexcept { return laf_; }

private:
    StudioLookAndFeel laf_;
};

GlobalStudioLafHolder* gHolder = nullptr;

const juce::String& resolvedUiTypeface()
{
    static const juce::String name = []() -> juce::String
    {
        const auto names = juce::Font::findAllTypefaceNames();
        for (const char* candidate : {
                 "Segoe UI Semibold", "Bahnschrift", "Segoe UI",
                 "SF Pro Text", "Helvetica Neue",
                 "Ubuntu", "Noto Sans", "DejaVu Sans", "Liberation Sans" })
            if (names.contains(candidate, true))
                return candidate;
        return juce::Font::getDefaultSansSerifFontName();
    }();
    return name;
}

const juce::String& resolvedBoldTypeface()
{
    static const juce::String name = []() -> juce::String
    {
        const auto names = juce::Font::findAllTypefaceNames();
        for (const char* candidate : {
                 "Segoe UI", "Bahnschrift", "SF Pro Text", "Helvetica Neue",
                 "Ubuntu", "Noto Sans", "DejaVu Sans", "Liberation Sans" })
            if (names.contains(candidate, true))
                return candidate;
        return juce::Font::getDefaultSansSerifFontName();
    }();
    return name;
}

const juce::String& resolvedMonoTypeface()
{
    static const juce::String name = []() -> juce::String
    {
        const auto names = juce::Font::findAllTypefaceNames();
        for (const char* candidate : {
                 "Cascadia Mono SemiBold", "Cascadia Mono", "Consolas",
                 "SF Mono", "Menlo",
                 "JetBrains Mono", "Ubuntu Mono", "DejaVu Sans Mono", "Liberation Mono" })
            if (names.contains(candidate, true))
                return candidate;
        return juce::Font::getDefaultMonospacedFontName();
    }();
    return name;
}
} // namespace

void paintStudioBackdrop(juce::Graphics& g,
                         const juce::Component& comp,
                         const PaletteTokens& pal,
                         float panelVeilAlpha)
{
    juce::Rectangle<float> span = comp.getLocalBounds().toFloat();
    if (auto* top = comp.getTopLevelComponent())
    {
        if (top != &comp && top->getWidth() > 0 && top->getHeight() > 0)
        {
            const auto originInComp = comp.getLocalPoint(top, juce::Point<int>(0, 0)).toFloat();
            const auto brInComp = comp.getLocalPoint(top, juce::Point<int>(top->getWidth(), top->getHeight())).toFloat();
            span = juce::Rectangle<float>(originInComp.x, originInComp.y,
                                          std::max(1.0f, brInComp.x - originInComp.x),
                                          std::max(1.0f, brInComp.y - originInComp.y));
        }
    }

    juce::ColourGradient grad(pal.bgGradientTop, span.getX(), span.getY(),
                              pal.bgGradientBottom, span.getRight(), span.getBottom(), false);
    g.setGradientFill(grad);
    g.fillRect(comp.getLocalBounds());

    if (panelVeilAlpha > 0.001f)
    {
        g.setColour(pal.bgPanel.withAlpha(panelVeilAlpha));
        g.fillRect(comp.getLocalBounds());
    }
}

juce::Font studioFont(float sizePx, bool bold)
{
    if (bold)
        return juce::Font(juce::FontOptions(resolvedBoldTypeface(), sizePx, juce::Font::bold));
    return juce::Font(juce::FontOptions(resolvedUiTypeface(), sizePx, juce::Font::plain));
}

juce::Font studioMonoFont(float sizePx, bool bold)
{
    return juce::Font(juce::FontOptions(resolvedMonoTypeface(), sizePx,
                                        bold ? juce::Font::bold : juce::Font::plain));
}

void drawThreeBandDjWaveform(juce::Graphics& g,
                             juce::Rectangle<float> area,
                             const ThreeBandWaveformInput& in,
                             const PaletteTokens& pal)
{
    if (in.wavePeak == nullptr || in.wavePeak->size() < 2 || area.getWidth() < 4.0f || area.getHeight() < 4.0f)
        return;

    const auto& peaks = *in.wavePeak;
    const std::size_t numBuckets = peaks.size() / 2;
    const int pxW = std::max(1, static_cast<int>(area.getWidth()));
    const float midY = area.getCentreY();
    const float halfH = area.getHeight() * 0.46f;

    const bool hasBands = (in.bandFrames != nullptr && in.bandFrames->size() >= 5
                           && !(*in.bandFrames)[0].empty());

    // Sample linearly interpolated dB value from a band series
    auto sampleBandPower = [&](std::size_t bandIdx, double frac) -> double
    {
        const auto& v = (*in.bandFrames)[bandIdx];
        if (v.empty()) return 0.0;
        const double pos = std::clamp(frac, 0.0, 1.0) * static_cast<double>(v.size() - 1);
        const std::size_t i0 = static_cast<std::size_t>(pos);
        const std::size_t i1 = std::min(v.size() - 1, i0 + 1);
        const double t = pos - static_cast<double>(i0);
        const double db = static_cast<double>(v[i0]) * (1.0 - t) + static_cast<double>(v[i1]) * t;
        if (!std::isfinite(db) || db <= -120.0) return 0.0;
        return std::pow(10.0, db / 10.0);
    };

    const int step = pxW > 240 ? 2 : 1;
    const float barW = step > 1 ? 1.55f : 1.0f;

    for (int x = 0; x < pxW; x += step)
    {
        const double frac = static_cast<double>(x) / static_cast<double>(pxW);
        const std::size_t b = std::min(numBuckets - 1,
                                       static_cast<std::size_t>(frac * static_cast<double>(numBuckets)));
        const float lo = std::max(0.03f, std::fabs(static_cast<float>(peaks[b * 2]) / 32767.0f));
        const float hi = std::max(0.03f, std::fabs(static_cast<float>(peaks[b * 2 + 1]) / 32767.0f));

        const float drawX = area.getX() + static_cast<float>(x);
        const bool isPlayed = !in.splitAtPlayhead || (drawX <= in.playheadX);
        const float dim = in.alpha * (isPlayed ? 1.0f : 0.46f);

        // Compute normalized perceptual Low / Mid / High heights bounded by the real peak envelope
        float lowScale = 0.88f;
        float midScale = 0.62f;
        float highScale = 0.34f;

        if (hasBands)
        {
            const double pLow  = sampleBandPower(0, frac) + sampleBandPower(1, frac); // Sub + Bass (20-250 Hz)
            const double pMid  = sampleBandPower(2, frac) + sampleBandPower(3, frac); // Low-Mid + High-Mid (250-6k Hz)
            const double pHigh = sampleBandPower(4, frac);                            // High (6-20k Hz)

            // Perceptual DJ tilt compensating natural 1/f music roll-off (CDJ-3000 style)
            const double aLow  = std::sqrt(pLow);
            const double aMid  = std::sqrt(pMid)  * 1.55;
            const double aHigh = std::sqrt(pHigh) * 2.85;
            const double peakBand = std::max({ aLow, aMid, aHigh, 1e-9 });

            lowScale  = static_cast<float>(std::clamp(aLow  / peakBand, 0.08, 1.0));
            midScale  = static_cast<float>(std::clamp(aMid  / peakBand, 0.08, 1.0));
            highScale = static_cast<float>(std::clamp(aHigh / peakBand, 0.06, 1.0));

            // Make the dominant band reach full envelope height; subordinate bands layer crisply inside
            const float maxS = std::max({ lowScale, midScale, highScale, 0.01f });
            lowScale  /= maxS;
            midScale  /= maxS;
            highScale /= maxS;

            // Keep slight visual separation so all 3 bands read cleanly even on broadband noise
            midScale  *= 0.94f;
            highScale *= 0.84f;
        }
        else if (in.waveRms != nullptr && !in.waveRms->empty())
        {
            const float rVal = static_cast<float>((*in.waveRms)[std::min(in.waveRms->size() - 1, b)]) / 32767.0f;
            const float ratio = std::clamp(rVal / std::max(0.05f, std::max(lo, hi)), 0.2f, 0.95f);
            lowScale  = 1.0f;
            midScale  = ratio * 0.85f;
            highScale = ratio * 0.45f;
        }

        // Draw tallest-to-shortest so no band hides a smaller band (classic Pioneer 3-Band stack)
        struct BandLayer { float scale; juce::Colour col; float opacity; };
        std::array<BandLayer, 3> layers = {{
            { lowScale,  pal.djLow,  0.90f },
            { midScale,  pal.djMid,  0.92f },
            { highScale, pal.djHigh, 0.96f },
        }};
        std::sort(layers.begin(), layers.end(),
                  [](const BandLayer& a, const BandLayer& b) { return a.scale > b.scale; });

        for (const auto& layer : layers)
        {
            const float topH = std::max(1.0f, hi * halfH * layer.scale);
            const float botH = std::max(1.0f, lo * halfH * layer.scale);
            g.setColour(layer.col.withMultipliedAlpha(layer.opacity * dim));
            g.fillRect(drawX, midY - topH, barW, topH + botH);
        }

        // Mastering clip peak cap (TP >= clipThresholdDbtp)
        if (in.tpTiles != nullptr && !in.tpTiles->empty())
        {
            const std::size_t ti = std::min(in.tpTiles->size() - 1,
                                            static_cast<std::size_t>(frac * static_cast<double>(in.tpTiles->size())));
            if (static_cast<double>((*in.tpTiles)[ti]) >= in.clipThresholdDbtp)
            {
                const float yTop = midY - hi * halfH;
                const float yBot = midY + lo * halfH;
                g.setColour(pal.waveClip.withMultipliedAlpha(dim));
                g.fillRect(drawX, yTop - 1.0f, barW, 2.5f);
                g.fillRect(drawX, yBot - 1.5f, barW, 2.5f);
            }
        }
    }
}

void installGlobalStudioLookAndFeel(const PaletteTokens& tokens)
{
    if (juce::MessageManager::getInstanceWithoutCreating() == nullptr)
        return;
    if (gHolder == nullptr)
        gHolder = new GlobalStudioLafHolder();
    gHolder->laf().applyPalette(tokens);
}

StudioLookAndFeel::StudioLookAndFeel()
{
    setDefaultSansSerifTypefaceName(resolvedUiTypeface());
    applyPalette(resolvePalette(PaletteId::sunnyBeach, ThemeMode::dark));
}

void StudioLookAndFeel::applyPalette(const PaletteTokens& tokens)
{
    tokens_ = tokens;

    setColour(juce::ResizableWindow::backgroundColourId, tokens.bgWindow);
    setColour(juce::TextButton::buttonColourId, tokens.bgElevated);
    setColour(juce::TextButton::buttonOnColourId, tokens.accent);
    setColour(juce::TextButton::textColourOffId, tokens.textPrimary);
    setColour(juce::TextButton::textColourOnId, tokens.onAccent);

    setColour(juce::ComboBox::backgroundColourId, tokens.bgElevated);
    setColour(juce::ComboBox::textColourId, tokens.textPrimary);
    setColour(juce::ComboBox::outlineColourId, tokens.borderSubtle);
    setColour(juce::ComboBox::arrowColourId, tokens.textMuted);

    setColour(juce::PopupMenu::backgroundColourId, tokens.bgSurface);
    setColour(juce::PopupMenu::textColourId, tokens.textPrimary);
    setColour(juce::PopupMenu::highlightedBackgroundColourId, tokens.secondaryContainer);
    setColour(juce::PopupMenu::highlightedTextColourId, tokens.onSecondaryContainer);

    setColour(juce::TextEditor::backgroundColourId, tokens.bgElevated);
    setColour(juce::TextEditor::textColourId, tokens.textPrimary);
    setColour(juce::TextEditor::outlineColourId, tokens.border);
    setColour(juce::TextEditor::focusedOutlineColourId, tokens.accent);
    setColour(juce::TextEditor::highlightColourId, tokens.primaryContainer);
    setColour(juce::CaretComponent::caretColourId, tokens.accent);

    setColour(juce::Label::textColourId, tokens.textPrimary);
    setColour(juce::ListBox::backgroundColourId, tokens.bgWindow);
    setColour(juce::ScrollBar::thumbColourId, tokens.border);
    setColour(juce::Slider::trackColourId, tokens.accent);
    setColour(juce::Slider::backgroundColourId, tokens.bgHighest);
    setColour(juce::Slider::thumbColourId, tokens.accent);
    setColour(juce::TooltipWindow::backgroundColourId, tokens.bgHighest);
    setColour(juce::TooltipWindow::textColourId, tokens.textPrimary);
    setColour(juce::TooltipWindow::outlineColourId, tokens.borderSubtle);
}

void StudioLookAndFeel::drawButtonBackground(juce::Graphics& g,
                                             juce::Button& button,
                                             const juce::Colour& backgroundColour,
                                             bool shouldDrawButtonAsHighlighted,
                                             bool shouldDrawButtonAsDown)
{
    auto bounds = button.getLocalBounds().toFloat().reduced(0.5f);
    const auto shapeProp = button.getProperties().getWithDefault("mmShape", "pill").toString();

    float radius = bounds.getHeight() * 0.5f; // M3 full-pill default
    if (shapeProp == "chip")
        radius = 8.0f; // M3 Filter / Assist Chip (8dp)
    else if (shapeProp == "card")
        radius = 12.0f; // M3 Medium card button (12dp)
    else if (shapeProp == "flat")
        radius = 6.0f; // Subtle table header sort button

    const float disabledAlpha = button.isEnabled() ? 1.0f : 0.38f; // M3 disabled opacity = 38%
    const juce::Colour baseFill = backgroundColour.withMultipliedAlpha(disabledAlpha);

    // M3 flat tonal fill (no legacy gloss gradient)
    g.setColour(baseFill);
    g.fillRoundedRectangle(bounds, radius);

    // M3 State Layer: 8% hover / 12% pressed overlay using foreground ink
    if (button.isEnabled() && (shouldDrawButtonAsHighlighted || shouldDrawButtonAsDown))
    {
        const juce::Colour ink = button.findColour(button.getToggleState()
                                                       ? juce::TextButton::textColourOnId
                                                       : juce::TextButton::textColourOffId);
        g.setColour(ink.withAlpha(shouldDrawButtonAsDown ? 0.14f : 0.08f));
        g.fillRoundedRectangle(bounds, radius);
    }

    // M3 Outlined / Chip border (filled tonal/primary buttons stay borderless unless outlined)
    const bool isOutlined = button.getProperties().getWithDefault("mmOutlined", false);
    const bool isFlatHeader = (shapeProp == "flat");
    if (isOutlined)
    {
        g.setColour(tokens_.border.withMultipliedAlpha(disabledAlpha));
        g.drawRoundedRectangle(bounds, radius, 1.0f);
    }
    else if (shapeProp == "chip")
    {
        const bool isActiveChip = backgroundColour.getAlpha() > 200;
        if (!isActiveChip)
        {
            g.setColour(tokens_.border.withAlpha(0.75f * disabledAlpha));
            g.drawRoundedRectangle(bounds, radius, 1.0f);
        }
    }
    else if (!isFlatHeader && button.hasKeyboardFocus(true))
    {
        g.setColour(tokens_.accent);
        g.drawRoundedRectangle(bounds, radius, 1.8f);
    }
}

void StudioLookAndFeel::drawButtonText(juce::Graphics& g,
                                       juce::TextButton& button,
                                       bool,
                                       bool)
{
    auto font = getTextButtonFont(button, button.getHeight());
    g.setFont(font);
    const auto col = button.findColour(button.getToggleState()
                                           ? juce::TextButton::textColourOnId
                                           : juce::TextButton::textColourOffId);
    g.setColour(col.withMultipliedAlpha(button.isEnabled() ? 1.0f : 0.38f));

    const int padX = std::min(10, std::max(4, button.getWidth() / 8));
    g.drawFittedText(button.getButtonText(),
                     padX, 0,
                     std::max(1, button.getWidth() - padX * 2),
                     button.getHeight(),
                     juce::Justification::centred, 1, 0.85f);
}

void StudioLookAndFeel::drawComboBox(juce::Graphics& g,
                                     int width, int height,
                                     bool isButtonDown,
                                     int, int, int, int,
                                     juce::ComboBox& box)
{
    auto bounds = juce::Rectangle<float>(0.5f, 0.5f,
                                         static_cast<float>(width) - 1.0f,
                                         static_cast<float>(height) - 1.0f);
    const float radius = bounds.getHeight() * 0.5f; // M3 pill dropdown

    g.setColour(tokens_.bgElevated);
    g.fillRoundedRectangle(bounds, radius);

    if (isButtonDown || box.isMouseOver())
    {
        g.setColour(tokens_.textPrimary.withAlpha(isButtonDown ? 0.12f : 0.08f));
        g.fillRoundedRectangle(bounds, radius);
    }

    const bool focused = box.hasKeyboardFocus(true) || isButtonDown;
    g.setColour(focused ? tokens_.accent : tokens_.borderSubtle);
    g.drawRoundedRectangle(bounds, radius, focused ? 1.5f : 1.0f);

    // M3 crisp chevron
    const float cx = static_cast<float>(width) - 13.0f;
    const float cy = static_cast<float>(height) * 0.5f;
    juce::Path chevron;
    chevron.startNewSubPath(cx - 3.5f, cy - 1.5f);
    chevron.lineTo(cx, cy + 2.2f);
    chevron.lineTo(cx + 3.5f, cy - 1.5f);
    g.setColour(tokens_.textMuted);
    g.strokePath(chevron, juce::PathStrokeType(1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

void StudioLookAndFeel::positionComboBoxText(juce::ComboBox& box, juce::Label& label)
{
    label.setBounds(10, 1, std::max(1, box.getWidth() - 26), box.getHeight() - 2);
    label.setFont(getComboBoxFont(box));
}

void StudioLookAndFeel::drawPopupMenuBackground(juce::Graphics& g, int width, int height)
{
    // M3 Elevated Menu (12dp medium shape, surfaceContainer)
    auto r = juce::Rectangle<float>(0.0f, 0.0f, static_cast<float>(width), static_cast<float>(height));
    g.setColour(tokens_.bgSurface);
    g.fillRoundedRectangle(r, 12.0f);
    g.setColour(tokens_.borderSubtle);
    g.drawRoundedRectangle(r.reduced(0.5f), 12.0f, 1.0f);
}

void StudioLookAndFeel::drawPopupMenuItem(juce::Graphics& g, const juce::Rectangle<int>& area,
                                          bool isSeparator, bool isActive, bool isHighlighted,
                                          bool isTicked, bool hasSubMenu,
                                          const juce::String& text, const juce::String& shortcutKeyText,
                                          const juce::Drawable*, const juce::Colour* textColourToUse)
{
    if (isSeparator)
    {
        auto sep = area.reduced(12, 0).withHeight(1).withCentre(area.getCentre());
        g.setColour(tokens_.borderSubtle);
        g.fillRect(sep);
        return;
    }

    auto r = area.reduced(6, 2);
    if (isHighlighted && isActive)
    {
        g.setColour(tokens_.secondaryContainer);
        g.fillRoundedRectangle(r.toFloat(), 8.0f);
    }

    const juce::Colour fg = !isActive
                                ? tokens_.textMuted.withAlpha(0.38f)
                                : (isHighlighted ? tokens_.onSecondaryContainer
                                                 : (textColourToUse != nullptr ? *textColourToUse : tokens_.textPrimary));
    g.setColour(fg);
    g.setFont(getPopupMenuFont());

    auto textArea = r.reduced(10, 0);
    if (isTicked)
    {
        // M3 crisp checkmark
        const float lx = static_cast<float>(textArea.getX());
        const float cy = static_cast<float>(textArea.getCentreY());
        juce::Path tick;
        tick.startNewSubPath(lx, cy + 0.5f);
        tick.lineTo(lx + 3.5f, cy + 4.0f);
        tick.lineTo(lx + 9.5f, cy - 3.5f);
        g.setColour(tokens_.accent);
        g.strokePath(tick, juce::PathStrokeType(1.8f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.setColour(fg);
    }
    textArea.removeFromLeft(16);

    if (shortcutKeyText.isNotEmpty())
    {
        auto scArea = textArea.removeFromRight(60);
        g.setColour(fg.withAlpha(0.68f));
        g.drawFittedText(shortcutKeyText, scArea, juce::Justification::centredRight, 1);
        g.setColour(fg);
    }
    if (hasSubMenu)
    {
        auto arrow = textArea.removeFromRight(12);
        g.drawFittedText(">", arrow, juce::Justification::centred, 1);
    }

    g.drawFittedText(text, textArea, juce::Justification::centredLeft, 1);
}

void StudioLookAndFeel::drawLinearSlider(juce::Graphics& g,
                                         int x, int y, int width, int height,
                                         float sliderPos, float, float,
                                         juce::Slider::SliderStyle style,
                                         juce::Slider& slider)
{
    if (style != juce::Slider::LinearHorizontal)
    {
        LookAndFeel_V4::drawLinearSlider(g, x, y, width, height, sliderPos, 0.0f, 0.0f, style, slider);
        return;
    }

    // Authentic Material Design 3 Slider:
    // Thick pill active track, softer inactive track with stop dot, and vertical pill handle with track gap.
    const float cy = static_cast<float>(y) + static_cast<float>(height) * 0.5f;
    const float left = static_cast<float>(x) + 5.0f;
    const float right = static_cast<float>(x + width) - 5.0f;
    const float pos = std::clamp(sliderPos, left, right);
    const float gap = 4.5f;

    // Active track (left of handle)
    const float activeEnd = pos - gap;
    if (activeEnd > left + 1.0f)
    {
        g.setColour(tokens_.accent);
        g.fillRoundedRectangle(left, cy - 3.0f, activeEnd - left, 6.0f, 3.0f);
    }

    // Inactive track (right of handle)
    const float inactiveStart = pos + gap;
    if (right > inactiveStart + 1.0f)
    {
        g.setColour(tokens_.bgHighest);
        g.fillRoundedRectangle(inactiveStart, cy - 2.0f, right - inactiveStart, 4.0f, 2.0f);
        // M3 end-stop indicator dot
        g.setColour(tokens_.accent.withAlpha(0.7f));
        g.fillEllipse(right - 3.0f, cy - 1.5f, 3.0f, 3.0f);
    }

    // M3 Vertical Capsule Handle + state-layer halo
    const bool active = slider.isMouseOverOrDragging();
    const float handleW = active ? 4.5f : 3.6f;
    const float handleH = active ? 18.0f : 15.0f;
    if (active)
    {
        g.setColour(tokens_.accent.withAlpha(slider.isMouseButtonDown() ? 0.24f : 0.14f));
        g.fillRoundedRectangle(pos - 6.0f, cy - 11.0f, 12.0f, 22.0f, 6.0f);
    }
    g.setColour(tokens_.accent);
    g.fillRoundedRectangle(pos - handleW * 0.5f, cy - handleH * 0.5f, handleW, handleH, handleW * 0.5f);
}

void StudioLookAndFeel::drawScrollbar(juce::Graphics& g,
                                      juce::ScrollBar&,
                                      int x, int y, int width, int height,
                                      bool isScrollbarVertical,
                                      int thumbStartPosition, int thumbSize,
                                      bool isMouseOver, bool isMouseDown)
{
    if (thumbSize <= 0) return;

    juce::Rectangle<float> thumb;
    if (isScrollbarVertical)
        thumb = juce::Rectangle<float>(static_cast<float>(x) + 3.5f,
                                       static_cast<float>(thumbStartPosition) + 2.0f,
                                       std::max(3.5f, static_cast<float>(width) - 7.0f),
                                       std::max(8.0f, static_cast<float>(thumbSize) - 4.0f));
    else
        thumb = juce::Rectangle<float>(static_cast<float>(thumbStartPosition) + 2.0f,
                                       static_cast<float>(y) + 3.5f,
                                       std::max(8.0f, static_cast<float>(thumbSize) - 4.0f),
                                       std::max(3.5f, static_cast<float>(height) - 7.0f));

    const juce::Colour col = isMouseDown
                                 ? tokens_.accent
                                 : (isMouseOver ? tokens_.textMuted.withAlpha(0.75f) : tokens_.border.withAlpha(0.55f));
    g.setColour(col);
    g.fillRoundedRectangle(thumb, 3.0f);
}

void StudioLookAndFeel::fillTextEditorBackground(juce::Graphics& g, int width, int height,
                                                 juce::TextEditor&)
{
    // M3 Outlined Text Field (8dp)
    g.setColour(tokens_.bgElevated);
    g.fillRoundedRectangle(0.5f, 0.5f, static_cast<float>(width) - 1.0f, static_cast<float>(height) - 1.0f, 8.0f);
}

void StudioLookAndFeel::drawTextEditorOutline(juce::Graphics& g, int width, int height,
                                              juce::TextEditor& editor)
{
    const bool focused = editor.hasKeyboardFocus(true) && !editor.isReadOnly();
    g.setColour(focused ? tokens_.accent : tokens_.borderSubtle);
    g.drawRoundedRectangle(0.5f, 0.5f, static_cast<float>(width) - 1.0f, static_cast<float>(height) - 1.0f,
                           8.0f, focused ? 1.8f : 1.0f);
}

void StudioLookAndFeel::drawToggleButton(juce::Graphics& g,
                                         juce::ToggleButton& button,
                                         bool shouldDrawButtonAsHighlighted,
                                         bool shouldDrawButtonAsDown)
{
    const auto b = button.getLocalBounds().toFloat();
    const float boxSize = 16.0f;
    const float cy = b.getCentreY();
    juce::Rectangle<float> box(5.0f, cy - boxSize * 0.5f, boxSize, boxSize);

    // M3 circular state layer halo on hover/press
    if (shouldDrawButtonAsHighlighted || shouldDrawButtonAsDown)
    {
        g.setColour(tokens_.accent.withAlpha(shouldDrawButtonAsDown ? 0.18f : 0.10f));
        g.fillEllipse(box.getCentreX() - 13.0f, cy - 13.0f, 26.0f, 26.0f);
    }

    const bool on = button.getToggleState();
    if (on)
    {
        g.setColour(tokens_.accent);
        g.fillRoundedRectangle(box, 4.0f);

        juce::Path tick;
        tick.startNewSubPath(box.getX() + 3.5f, cy + 0.5f);
        tick.lineTo(box.getX() + 6.8f, cy + 3.8f);
        tick.lineTo(box.getRight() - 3.2f, cy - 3.4f);
        g.setColour(tokens_.onAccent);
        g.strokePath(tick, juce::PathStrokeType(2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }
    else
    {
        g.setColour(tokens_.border);
        g.drawRoundedRectangle(box, 4.0f, 1.6f);
    }

    g.setColour(tokens_.textPrimary.withMultipliedAlpha(button.isEnabled() ? 1.0f : 0.38f));
    g.setFont(studioFont(12.5f));
    g.drawFittedText(button.getButtonText(),
                     static_cast<int>(box.getRight() + 8.0f), 0,
                     std::max(1, button.getWidth() - static_cast<int>(box.getRight() + 10.0f)),
                     button.getHeight(),
                     juce::Justification::centredLeft, 1);
}

juce::Font StudioLookAndFeel::getTextButtonFont(juce::TextButton&, int buttonHeight)
{
    return studioFont(std::clamp(static_cast<float>(buttonHeight) * 0.48f, 11.5f, 13.0f), false);
}

juce::Font StudioLookAndFeel::getComboBoxFont(juce::ComboBox&)
{
    return studioFont(12.5f, false);
}

juce::Font StudioLookAndFeel::getPopupMenuFont()
{
    return studioFont(13.0f, false);
}

juce::Font StudioLookAndFeel::getLabelFont(juce::Label& label)
{
    const auto cur = label.getFont();
    return studioFont(std::max(11.5f, cur.getHeight()), cur.isBold());
}

} // namespace mm::ui::palette
