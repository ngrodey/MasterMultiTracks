// src/ui/palette — MM-T21 palette definitions, tint mapping, and WCAG/deuteranopia math.
#include "mm/ui/palette/Palette.h"

#include <algorithm>
#include <cmath>

namespace mm::ui::palette
{
namespace
{
double srgbChannelToLinear(double c) noexcept
{
    return c <= 0.04045 ? c / 12.92 : std::pow((c + 0.055) / 1.055, 2.4);
}

double linearToSrgbChannel(double l) noexcept
{
    l = std::clamp(l, 0.0, 1.0);
    return l <= 0.0031308 ? 12.92 * l : 1.055 * std::pow(l, 1.0 / 2.4) - 0.055;
}

PaletteTokens baseTheme(ThemeMode mode)
{
    PaletteTokens t;
    t.mode = mode;
    if (mode == ThemeMode::dark)
    {
        // Concept B v2 Spatial Producer Flow — Obsidian-Slate Tonal Surface Hierarchy
        t.bgWindow             = juce::Colour(0xff0c0f16); // Canvas
        t.bgPanel              = juce::Colour(0xff10141e); // Header & docked shelves
        t.bgSurface            = juce::Colour(0xff121723); // Hero & Deep-Dive cards
        t.bgElevated           = juce::Colour(0xff171e2e); // Sub-cards & pills
        t.bgHighest            = juce::Colour(0xff1e2638); // Hover / active surfaces
        t.bgRow                = juce::Colour(0xff111622); // Track card surface (high contrast >= 3:1)
        t.bgRowAlt             = juce::Colour(0xff111622); // Uniform clean card rows
        t.bgRowSelected        = juce::Colour(0xff172034); // Selected track card
        t.border               = juce::Colour(0xff242e44); // Crisp card border
        t.borderSubtle         = juce::Colour(0xff1e2638); // Hairline divider
        t.textPrimary          = juce::Colour(0xfff8fafc); // Crisp slate-white ink
        t.textMuted            = juce::Colour(0xff94a3b8); // Muted slate secondary
        t.accent               = juce::Colour(0xff14b8a6); // Luminous Teal primary
        t.accentHover          = juce::Colour(0xff2dd4bf);
        t.onAccent             = juce::Colour(0xff042f2e); // Deep teal ink on primary CTA
        t.primaryContainer     = juce::Colour(0xff132c30); // Teal container
        t.onPrimaryContainer   = juce::Colour(0xff5eead4); // Luminous teal text
        t.secondaryContainer   = juce::Colour(0xff192030); // Outlined/tonal pill surface
        t.onSecondaryContainer = juce::Colour(0xffe2e8f0);
        t.trimShade            = juce::Colour(0xb805070b);
        t.markerTimestamp      = juce::Colour(0xfff59e0b);
        t.markerFrequency      = juce::Colour(0xffec4899);
        t.waveRmsOverlay       = juce::Colour(0x30ffffff);
    }
    else
    {
        // Material Design 3 Light Tonal Surface Hierarchy (Neutral-Variant seeded)
        t.bgWindow             = juce::Colour(0xfff6f8fc); // M3 surface
        t.bgPanel              = juce::Colour(0xffeef2f9); // M3 surfaceContainerLow
        t.bgSurface            = juce::Colour(0xffffffff); // M3 surfaceContainer (crisp elevated card)
        t.bgElevated           = juce::Colour(0xffe4e9f4); // M3 surfaceContainerHigh
        t.bgHighest            = juce::Colour(0xffdae1ef); // M3 surfaceContainerHighest
        t.bgRow                = juce::Colour(0xffffffff);
        t.bgRowAlt             = juce::Colour(0xfff5f7fc);
        t.bgRowSelected        = juce::Colour(0xffd7e5ff); // M3 primaryContainer
        t.border               = juce::Colour(0xffb8c2d6); // M3 outline
        t.borderSubtle         = juce::Colour(0xffdce2ee); // M3 outlineVariant
        t.textPrimary          = juce::Colour(0xff171b24); // M3 onSurface
        t.textMuted            = juce::Colour(0xff4c566a); // M3 onSurfaceVariant
        t.accent               = juce::Colour(0xff2b5ea7); // M3 light primary (tone 40)
        t.accentHover          = juce::Colour(0xff1f4c8f);
        t.onAccent             = juce::Colour(0xffffffff); // M3 onPrimary
        t.primaryContainer     = juce::Colour(0xffd6e3ff); // M3 primaryContainer (tone 90)
        t.onPrimaryContainer   = juce::Colour(0xff001b3d); // M3 onPrimaryContainer (tone 10)
        t.secondaryContainer   = juce::Colour(0xffdde4f3); // M3 secondaryContainer
        t.onSecondaryContainer = juce::Colour(0xff161d2b);
        t.trimShade            = juce::Colour(0x52171b24);
        t.markerTimestamp      = juce::Colour(0xffb45309);
        t.markerFrequency      = juce::Colour(0xffbe185d);
        t.waveRmsOverlay       = juce::Colour(0x28ffffff);
    }
    return t;
}
} // namespace

const std::vector<PaletteEntryInfo>& stockPalettes()
{
    // 15 Coolors Popular palettes, each named with a distinct random word.
    static const std::vector<PaletteEntryInfo> kEntries = {
        { PaletteId::sunnyBeach,    "marmot",   "Marmot" },
        { PaletteId::neonCyber,     "kettle",   "Kettle" },
        { PaletteId::oceanBreeze,   "compass",  "Compass" },
        { PaletteId::vibrantFiesta, "pretzel",  "Pretzel" },
        { PaletteId::deepSeaSunset, "lantern",  "Lantern" },
        { PaletteId::summerFun,     "turnip",   "Turnip" },
        { PaletteId::pastelDream,   "zeppelin", "Zeppelin" },
        { PaletteId::oliveGarden,   "bramble",  "Bramble" },
        { PaletteId::retroTeal,     "anchovy",  "Anchovy" },
        // Additional 6 Coolors Popular palettes
        { PaletteId::waffle,        "waffle",   "Waffle" },
        { PaletteId::cactus,        "cactus",   "Cactus" },
        { PaletteId::pigeon,        "pigeon",   "Pigeon" },
        { PaletteId::noodle,        "noodle",   "Noodle" },
        { PaletteId::sprocket,      "sprocket", "Sprocket" },
        { PaletteId::walrus,        "walrus",   "Walrus" },
    };
    return kEntries;
}

PaletteId paletteIdFromKey(const std::string& key)
{
    for (const auto& e : stockPalettes())
        if (e.key == key || e.displayName == key)
            return e.id;
    return PaletteId::sunnyBeach;
}

std::string paletteKey(PaletteId id)
{
    for (const auto& e : stockPalettes())
        if (e.id == id)
            return e.key;
    return "marmot";
}

PaletteTokens resolvePalette(PaletteId id, ThemeMode mode)
{
    PaletteTokens t = baseTheme(mode);
    t.id = id;
    const bool dark = (mode == ThemeMode::dark);

    // Helper to subtly tint M3 tonal surfaces toward a palette seed hue (Material You)
    auto tintSurfaces = [&](juce::Colour seed, float darkAmt, float lightAmt)
    {
        const float amt = dark ? darkAmt : lightAmt;
        t.bgWindow      = t.bgWindow.interpolatedWith(seed, amt);
        t.bgPanel       = t.bgPanel.interpolatedWith(seed, amt * 1.15f);
        t.bgSurface     = t.bgSurface.interpolatedWith(seed, amt * 1.10f);
        t.bgElevated    = t.bgElevated.interpolatedWith(seed, amt * 1.25f);
        t.bgHighest     = t.bgHighest.interpolatedWith(seed, amt * 1.35f);
        t.bgRow         = t.bgRow.interpolatedWith(seed, amt * 1.05f);
        t.bgRowAlt      = t.bgRowAlt.interpolatedWith(seed, amt * 0.90f);
        t.borderSubtle  = t.borderSubtle.interpolatedWith(seed, amt * 1.40f);
        t.border        = t.border.interpolatedWith(seed, amt * 1.35f);
        t.secondaryContainer = t.secondaryContainer.interpolatedWith(seed, amt * 1.80f);
    };

    // Helper to derive cohesive M3 tonal primary/secondary container roles per palette seed
    auto setM3Primary = [&](juce::Colour darkPrimary, juce::Colour darkOnPrimary,
                            juce::Colour darkContainer, juce::Colour darkOnContainer,
                            juce::Colour lightPrimary, juce::Colour lightOnPrimary,
                            juce::Colour lightContainer, juce::Colour lightOnContainer)
    {
        t.accent             = dark ? darkPrimary    : lightPrimary;
        t.accentHover        = dark ? darkPrimary.brighter(0.14f) : lightPrimary.darker(0.10f);
        t.onAccent           = dark ? darkOnPrimary  : lightOnPrimary;
        t.primaryContainer   = dark ? darkContainer  : lightContainer;
        t.onPrimaryContainer = dark ? darkOnContainer: lightOnContainer;
        t.bgRowSelected      = dark ? darkContainer.withAlpha(0.55f).overlaidWith(t.bgRow.withAlpha(0.35f))
                                    : lightContainer.withAlpha(0.75f).overlaidWith(t.bgRow.withAlpha(0.25f));
    };

    switch (id)
    {
        case PaletteId::thermal:
            t.name = "Thermal";
            t.waveQuiet   = dark ? juce::Colour(0xff60c5ff) : juce::Colour(0xff1d4ed8);
            t.waveAverage = dark ? juce::Colour(0xff34d399) : juce::Colour(0xff047857);
            t.waveHot     = dark ? juce::Colour(0xfffbbf24) : juce::Colour(0xffb45309);
            t.waveClip    = dark ? juce::Colour(0xfffb7185) : juce::Colour(0xffbe123c);
            // Classic CDJ-3000 3-Band DJ colorway: punchy blue bass, warm amber mids, crisp white highs
            t.djLow       = dark ? juce::Colour(0xff2979ff) : juce::Colour(0xff1d4ed8);
            t.djMid       = dark ? juce::Colour(0xffff9100) : juce::Colour(0xffd97706);
            t.djHigh      = dark ? juce::Colour(0xfff1f5f9) : juce::Colour(0xff0891b2);
            setM3Primary(juce::Colour(0xff9bc2ff), juce::Colour(0xff002f66),
                         juce::Colour(0xff1d447b), juce::Colour(0xffd7e5ff),
                         juce::Colour(0xff255db0), juce::Colour(0xffffffff),
                         juce::Colour(0xffd7e5ff), juce::Colour(0xff001b3d));
            break;

        case PaletteId::fire:
            t.name = "Fire";
            t.waveQuiet   = dark ? juce::Colour(0xffa78bfa) : juce::Colour(0xff5b21b6);
            t.waveAverage = dark ? juce::Colour(0xfffb923c) : juce::Colour(0xffc2410c);
            t.waveHot     = dark ? juce::Colour(0xfffde047) : juce::Colour(0xffa16207);
            t.waveClip    = dark ? juce::Colour(0xffff5277) : juce::Colour(0xffbe123c);
            t.djLow       = dark ? juce::Colour(0xffe11d48) : juce::Colour(0xffbe123c);
            t.djMid       = dark ? juce::Colour(0xfff97316) : juce::Colour(0xffea580c);
            t.djHigh      = dark ? juce::Colour(0xfffef08a) : juce::Colour(0xffca8a04);
            setM3Primary(juce::Colour(0xffffb58a), juce::Colour(0xff522000),
                         juce::Colour(0xff743208), juce::Colour(0xffffdcc8),
                         juce::Colour(0xffb84a14), juce::Colour(0xffffffff),
                         juce::Colour(0xffffdcc8), juce::Colour(0xff381200));
            break;

        case PaletteId::ice:
            t.name = "Ice";
            t.waveQuiet   = dark ? juce::Colour(0xff38bdf8) : juce::Colour(0xff0369a1);
            t.waveAverage = dark ? juce::Colour(0xff2dd4bf) : juce::Colour(0xff0f766e);
            t.waveHot     = dark ? juce::Colour(0xffc084fc) : juce::Colour(0xff6d28d9);
            t.waveClip    = dark ? juce::Colour(0xfffb7185) : juce::Colour(0xffbe123c);
            t.djLow       = dark ? juce::Colour(0xff2563eb) : juce::Colour(0xff1e40af);
            t.djMid       = dark ? juce::Colour(0xff2dd4bf) : juce::Colour(0xff0d9488);
            t.djHigh      = dark ? juce::Colour(0xffe0f2fe) : juce::Colour(0xff0284c7);
            setM3Primary(juce::Colour(0xff7dd3fc), juce::Colour(0xff00344c),
                         juce::Colour(0xff0e4d6c), juce::Colour(0xffcceeff),
                         juce::Colour(0xff00668a), juce::Colour(0xffffffff),
                         juce::Colour(0xffcceeff), juce::Colour(0xff001e2e));
            break;

        case PaletteId::royal:
            t.name = "Royal";
            t.waveQuiet   = dark ? juce::Colour(0xff818cf8) : juce::Colour(0xff4338ca);
            t.waveAverage = dark ? juce::Colour(0xffc084fc) : juce::Colour(0xff7e22ce);
            t.waveHot     = dark ? juce::Colour(0xfffbbf24) : juce::Colour(0xffa16207);
            t.waveClip    = dark ? juce::Colour(0xfffb7185) : juce::Colour(0xffb91c1c);
            t.djLow       = dark ? juce::Colour(0xff6366f1) : juce::Colour(0xff4338ca);
            t.djMid       = dark ? juce::Colour(0xffd946ef) : juce::Colour(0xffa21caf);
            t.djHigh      = dark ? juce::Colour(0xfffde047) : juce::Colour(0xffb45309);
            setM3Primary(juce::Colour(0xffcfbcff), juce::Colour(0xff35107a),
                         juce::Colour(0xff4d2899), juce::Colour(0xffe9ddff),
                         juce::Colour(0xff6742b8), juce::Colour(0xffffffff),
                         juce::Colour(0xffe9ddff), juce::Colour(0xff21005d));
            break;

        case PaletteId::mono:
            t.name = "Mono";
            t.waveQuiet   = dark ? juce::Colour(0xff78849b) : juce::Colour(0xff64748b);
            t.waveAverage = dark ? juce::Colour(0xffcbd5e1) : juce::Colour(0xff334155);
            t.waveHot     = dark ? juce::Colour(0xfff8fafc) : juce::Colour(0xff0f172a);
            t.waveClip    = dark ? juce::Colour(0xfffb7185) : juce::Colour(0xffb91c1c);
            t.djLow       = dark ? juce::Colour(0xff52607a) : juce::Colour(0xff475569);
            t.djMid       = dark ? juce::Colour(0xff9fb0c9) : juce::Colour(0xff64748b);
            t.djHigh      = dark ? juce::Colour(0xfff8fafc) : juce::Colour(0xff0f172a);
            setM3Primary(juce::Colour(0xffc7cedb), juce::Colour(0xff1e2430),
                         juce::Colour(0xff3b4354), juce::Colour(0xffe5eaf5),
                         juce::Colour(0xff465066), juce::Colour(0xffffffff),
                         juce::Colour(0xffdce2ee), juce::Colour(0xff141923));
            break;

        case PaletteId::slate:
            t.name = "Slate";
            t.waveQuiet   = dark ? juce::Colour(0xff7d8ea6) : juce::Colour(0xff475569);
            t.waveAverage = dark ? juce::Colour(0xff5ec8ff) : juce::Colour(0xff0284c7);
            t.waveHot     = dark ? juce::Colour(0xfffba057) : juce::Colour(0xffc2410c);
            t.waveClip    = dark ? juce::Colour(0xfffb7185) : juce::Colour(0xffb91c1c);
            t.djLow       = dark ? juce::Colour(0xff4f6d9a) : juce::Colour(0xff334155);
            t.djMid       = dark ? juce::Colour(0xff38bdf8) : juce::Colour(0xff0284c7);
            t.djHigh      = dark ? juce::Colour(0xfffbbf24) : juce::Colour(0xffd97706);
            setM3Primary(juce::Colour(0xff8fd0ff), juce::Colour(0xff003352),
                         juce::Colour(0xff164b70), juce::Colour(0xffd0eaff),
                         juce::Colour(0xff1d6394), juce::Colour(0xffffffff),
                         juce::Colour(0xffd0eaff), juce::Colour(0xff001d33));
            break;

        case PaletteId::colorBlind:
            // Okabe-Ito color-blind-safe high-contrast ramp (AC-VZ-009):
            // Blue (#005A9C / #56B4E9) vs Yellow (#F0E442) vs Orange vs Magenta —
            // strictly >= 3:1 contrast against bgRow & strong deuteranopia separation.
            t.name = "Color-blind";
            t.waveQuiet   = dark ? juce::Colour(0xff56b4e9) : juce::Colour(0xff005a9c);
            t.waveAverage = dark ? juce::Colour(0xfff0e442) : juce::Colour(0xff6b5200);
            t.waveHot     = dark ? juce::Colour(0xffe69f00) : juce::Colour(0xff9a3412);
            t.waveClip    = dark ? juce::Colour(0xffcc79a7) : juce::Colour(0xff86198f);
            t.djLow       = dark ? juce::Colour(0xff56b4e9) : juce::Colour(0xff005a9c);
            t.djMid       = dark ? juce::Colour(0xffe69f00) : juce::Colour(0xffb45309);
            t.djHigh      = dark ? juce::Colour(0xfff0e442) : juce::Colour(0xff86198f);
            setM3Primary(juce::Colour(0xff7cc8f2), juce::Colour(0xff003352),
                         juce::Colour(0xff004a78), juce::Colour(0xffcdeaff),
                         juce::Colour(0xff005a9c), juce::Colour(0xffffffff),
                         juce::Colour(0xffcdeaff), juce::Colour(0xff001e36));
            break;

        // =====================================================================
        // 9 Popular Coolors Palettes (coolors.co/palettes/popular)
        // =====================================================================

        case PaletteId::sunnyBeach:
            // Concept B v2 Spatial Producer Flow default (Obsidian Slate + Luminous Teal)
            t.name = "Marmot";
            tintSurfaces(juce::Colour(0xff0f172a), 0.04f, 0.04f);
            t.waveQuiet   = dark ? juce::Colour(0xff60a5fa) : juce::Colour(0xff0284c7);
            t.waveAverage = dark ? juce::Colour(0xff2dd4bf) : juce::Colour(0xff0d9488);
            t.waveHot     = dark ? juce::Colour(0xfff59e0b) : juce::Colour(0xffd97706);
            t.waveClip    = dark ? juce::Colour(0xfffb7185) : juce::Colour(0xffdc2626);
            t.djLow       = dark ? juce::Colour(0xfff43f5e) : juce::Colour(0xffbe123c);
            t.djMid       = dark ? juce::Colour(0xff38bdf8) : juce::Colour(0xff0284c7);
            t.djHigh      = dark ? juce::Colour(0xfffef08a) : juce::Colour(0xffca8a04);
            setM3Primary(juce::Colour(0xff14b8a6), juce::Colour(0xff042f2e),
                         juce::Colour(0xff132c30), juce::Colour(0xff5eead4),
                         juce::Colour(0xff0d9488), juce::Colour(0xffffffff),
                         juce::Colour(0xffccfbf1), juce::Colour(0xff042f2e));
            t.bgRowSelected = dark ? juce::Colour(0xff172034) : juce::Colour(0xffe6f7f5);
            t.spectrumTrack     = dark ? juce::Colour(0xff2dd4bf) : juce::Colour(0xff0d9488);
            t.spectrumAlbumMean = dark ? juce::Colour(0xff818cf8) : juce::Colour(0xff4f46e5);
            t.spectrumReference = dark ? juce::Colour(0xfff59e0b) : juce::Colour(0xffd97706);
            break;

        case PaletteId::neonCyber:
            // Coolors Bold Hues: #F72585 · #B5179E · #7209B7 · #4361EE · #4CC9F0
            t.name = "Kettle";
            tintSurfaces(juce::Colour(0xff3a0ca3), 0.16f, 0.05f);
            t.waveQuiet   = dark ? juce::Colour(0xff4cc9f0) : juce::Colour(0xff0284c7);
            t.waveAverage = dark ? juce::Colour(0xff4361ee) : juce::Colour(0xff3730a3);
            t.waveHot     = dark ? juce::Colour(0xffb5179e) : juce::Colour(0xff9d174d);
            t.waveClip    = dark ? juce::Colour(0xfff72585) : juce::Colour(0xffbe123c);
            t.djLow       = dark ? juce::Colour(0xff4361ee) : juce::Colour(0xff3b4cca);
            t.djMid       = dark ? juce::Colour(0xfff72585) : juce::Colour(0xffd61f74);
            t.djHigh      = dark ? juce::Colour(0xff4cc9f0) : juce::Colour(0xff0891b2);
            setM3Primary(juce::Colour(0xffff66b2), juce::Colour(0xff520029),
                         juce::Colour(0xff781149), juce::Colour(0xffffd8eb),
                         juce::Colour(0xffc9186b), juce::Colour(0xffffffff),
                         juce::Colour(0xffffd8eb), juce::Colour(0xff3e001d));
            break;

        case PaletteId::oceanBreeze:
            // Coolors Ocean Breeze: #03045E · #0077B6 · #00B4D8 · #90E0EF · #CAF0F8
            t.name = "Compass";
            tintSurfaces(juce::Colour(0xff0077b6), 0.16f, 0.06f);
            t.waveQuiet   = dark ? juce::Colour(0xff0077b6) : juce::Colour(0xff03045e);
            t.waveAverage = dark ? juce::Colour(0xff00b4d8) : juce::Colour(0xff0077b6);
            t.waveHot     = dark ? juce::Colour(0xff90e0ef) : juce::Colour(0xff0284c7);
            t.waveClip    = dark ? juce::Colour(0xfffb7185) : juce::Colour(0xffbe123c);
            t.djLow       = dark ? juce::Colour(0xff0077b6) : juce::Colour(0xff03045e);
            t.djMid       = dark ? juce::Colour(0xff00b4d8) : juce::Colour(0xff0077b6);
            t.djHigh      = dark ? juce::Colour(0xffcaf0f8) : juce::Colour(0xff0096c7);
            setM3Primary(juce::Colour(0xff5ed4ee), juce::Colour(0xff003543),
                         juce::Colour(0xff004f63), juce::Colour(0xffcaf0f8),
                         juce::Colour(0xff0077b6), juce::Colour(0xffffffff),
                         juce::Colour(0xffcaf0f8), juce::Colour(0xff001f2b));
            break;

        case PaletteId::vibrantFiesta:
            // Coolors Vibrant Fiesta: #FFBE0B · #FB5607 · #FF006E · #8338EC · #3A86FF
            t.name = "Pretzel";
            tintSurfaces(juce::Colour(0xff3b1c6e), 0.14f, 0.04f);
            t.waveQuiet   = dark ? juce::Colour(0xff3a86ff) : juce::Colour(0xff1d4ed8);
            t.waveAverage = dark ? juce::Colour(0xff8338ec) : juce::Colour(0xff6d28d9);
            t.waveHot     = dark ? juce::Colour(0xffffbe0b) : juce::Colour(0xffb45309);
            t.waveClip    = dark ? juce::Colour(0xffff006e) : juce::Colour(0xffbe123c);
            t.djLow       = dark ? juce::Colour(0xff3a86ff) : juce::Colour(0xff2563eb);
            t.djMid       = dark ? juce::Colour(0xffff006e) : juce::Colour(0xffdb005e);
            t.djHigh      = dark ? juce::Colour(0xffffbe0b) : juce::Colour(0xffd97706);
            setM3Primary(juce::Colour(0xffc49bff), juce::Colour(0xff34007a),
                         juce::Colour(0xff521ba8), juce::Colour(0xffebddff),
                         juce::Colour(0xff722bd6), juce::Colour(0xffffffff),
                         juce::Colour(0xffebddff), juce::Colour(0xff24005a));
            break;

        case PaletteId::deepSeaSunset:
            // Coolors Deep Sea Sunset: #E63946 · #F1FAEE · #A8DADC · #457B9D · #1D3557
            t.name = "Lantern";
            tintSurfaces(juce::Colour(0xff1d3557), 0.24f, 0.06f);
            t.waveQuiet   = dark ? juce::Colour(0xff457b9d) : juce::Colour(0xff1d3557);
            t.waveAverage = dark ? juce::Colour(0xffa8dadc) : juce::Colour(0xff326280);
            t.waveHot     = dark ? juce::Colour(0xfff48c94) : juce::Colour(0xffb82834);
            t.waveClip    = dark ? juce::Colour(0xffe63946) : juce::Colour(0xffb91c1c);
            t.djLow       = dark ? juce::Colour(0xff457b9d) : juce::Colour(0xff1d3557);
            t.djMid       = dark ? juce::Colour(0xffe63946) : juce::Colour(0xffc92a36);
            t.djHigh      = dark ? juce::Colour(0xfff1faee) : juce::Colour(0xff3b7a8c);
            setM3Primary(juce::Colour(0xffff8a93), juce::Colour(0xff5e0814),
                         juce::Colour(0xff841d29), juce::Colour(0xffffdad9),
                         juce::Colour(0xffc92a36), juce::Colour(0xffffffff),
                         juce::Colour(0xffffdad9), juce::Colour(0xff410008));
            break;

        case PaletteId::summerFun:
            // Coolors Summer Fun: #8ECAE6 · #219EBC · #023047 · #FFB703 · #FB8500
            t.name = "Turnip";
            tintSurfaces(juce::Colour(0xff023047), 0.28f, 0.06f);
            t.waveQuiet   = dark ? juce::Colour(0xff8ecae6) : juce::Colour(0xff023047);
            t.waveAverage = dark ? juce::Colour(0xff219ebc) : juce::Colour(0xff14748c);
            t.waveHot     = dark ? juce::Colour(0xffffb703) : juce::Colour(0xffb45309);
            t.waveClip    = dark ? juce::Colour(0xfffb8500) : juce::Colour(0xffc2410c);
            t.djLow       = dark ? juce::Colour(0xff219ebc) : juce::Colour(0xff023047);
            t.djMid       = dark ? juce::Colour(0xfffb8500) : juce::Colour(0xffd96b00);
            t.djHigh      = dark ? juce::Colour(0xffffb703) : juce::Colour(0xff18829c);
            setM3Primary(juce::Colour(0xffffcc4d), juce::Colour(0xff422c00),
                         juce::Colour(0xff634300), juce::Colour(0xffffe4a3),
                         juce::Colour(0xff167b94), juce::Colour(0xffffffff),
                         juce::Colour(0xffc8ecfa), juce::Colour(0xff002433));
            break;

        case PaletteId::pastelDream:
            // Coolors Pastel Dreamland: #CDB4DB · #FFC8DD · #FFAFCC · #BDE0FE · #A2D2FF
            t.name = "Zeppelin";
            tintSurfaces(juce::Colour(0xff6a4c7a), 0.16f, 0.08f);
            t.waveQuiet   = dark ? juce::Colour(0xffa2d2ff) : juce::Colour(0xff2563eb);
            t.waveAverage = dark ? juce::Colour(0xffcdb4db) : juce::Colour(0xff7e3f98);
            t.waveHot     = dark ? juce::Colour(0xffffc8dd) : juce::Colour(0xffbe185d);
            t.waveClip    = dark ? juce::Colour(0xffff6b9d) : juce::Colour(0xffbe123c);
            t.djLow       = dark ? juce::Colour(0xffa2d2ff) : juce::Colour(0xff3b82f6);
            t.djMid       = dark ? juce::Colour(0xffcdb4db) : juce::Colour(0xff8b5cf6);
            t.djHigh      = dark ? juce::Colour(0xffffc8dd) : juce::Colour(0xffdb2777);
            setM3Primary(juce::Colour(0xffdfb8f2), juce::Colour(0xff3b1c4a),
                         juce::Colour(0xff563469), juce::Colour(0xfff6e4ff),
                         juce::Colour(0xff7d4e96), juce::Colour(0xffffffff),
                         juce::Colour(0xfff2dffc), juce::Colour(0xff2d0f3d));
            break;

        case PaletteId::oliveGarden:
            // Coolors Olive Garden Feast: #606C38 · #283618 · #FEFAE0 · #DDA15E · #BC6C25
            t.name = "Bramble";
            tintSurfaces(juce::Colour(0xff283618), 0.28f, 0.06f);
            t.waveQuiet   = dark ? juce::Colour(0xff8a9b52) : juce::Colour(0xff3f4d1e);
            t.waveAverage = dark ? juce::Colour(0xffdda15e) : juce::Colour(0xff9c6222);
            t.waveHot     = dark ? juce::Colour(0xfffefae0) : juce::Colour(0xffbc6c25);
            t.waveClip    = dark ? juce::Colour(0xffe06d44) : juce::Colour(0xffb91c1c);
            t.djLow       = dark ? juce::Colour(0xff7c8f43) : juce::Colour(0xff465423);
            t.djMid       = dark ? juce::Colour(0xffdda15e) : juce::Colour(0xffbc6c25);
            t.djHigh      = dark ? juce::Colour(0xfffefae0) : juce::Colour(0xff283618);
            setM3Primary(juce::Colour(0xffe8b476), juce::Colour(0xff472700),
                         juce::Colour(0xff693d08), juce::Colour(0xffffe2c2),
                         juce::Colour(0xff5a6632), juce::Colour(0xffffffff),
                         juce::Colour(0xffdfe8be), juce::Colour(0xff1c2408));
            break;

        case PaletteId::retroTeal:
            // Coolors Retro Sunset/Teal: #006D77 · #83C5BE · #EDF6F9 · #FFDDD2 · #E29578
            t.name = "Anchovy";
            tintSurfaces(juce::Colour(0xff006d77), 0.20f, 0.06f);
            t.waveQuiet   = dark ? juce::Colour(0xff008b97) : juce::Colour(0xff006d77);
            t.waveAverage = dark ? juce::Colour(0xff83c5be) : juce::Colour(0xff1a807a);
            t.waveHot     = dark ? juce::Colour(0xffe29578) : juce::Colour(0xffb85735);
            t.waveClip    = dark ? juce::Colour(0xfff06a52) : juce::Colour(0xffb91c1c);
            t.djLow       = dark ? juce::Colour(0xff008e9b) : juce::Colour(0xff006d77);
            t.djMid       = dark ? juce::Colour(0xffe29578) : juce::Colour(0xffc96b49);
            t.djHigh      = dark ? juce::Colour(0xffffddd2) : juce::Colour(0xff3a8f87);
            setM3Primary(juce::Colour(0xff83c5be), juce::Colour(0xff00363b),
                         juce::Colour(0xff005259), juce::Colour(0xffc6f2ed),
                         juce::Colour(0xff006d77), juce::Colour(0xffffffff),
                         juce::Colour(0xffcdeee9), juce::Colour(0xff002023));
            break;

        // =====================================================================
        // Additional 6 Popular Coolors Palettes (coolors.co/palettes/popular)
        // =====================================================================

        case PaletteId::waffle:
            // Coolors Crimson Navy Sunset: #003049 · #D62828 · #F77F00 · #FCBF49 · #EAE2B7
            t.name = "Waffle";
            tintSurfaces(juce::Colour(0xff003049), 0.24f, 0.06f);
            t.waveQuiet   = dark ? juce::Colour(0xff4e8aad) : juce::Colour(0xff003049);
            t.waveAverage = dark ? juce::Colour(0xfffcbf49) : juce::Colour(0xffb47000);
            t.waveHot     = dark ? juce::Colour(0xfff77f00) : juce::Colour(0xffc25900);
            t.waveClip    = dark ? juce::Colour(0xffd62828) : juce::Colour(0xffb91c1c);
            t.djLow       = dark ? juce::Colour(0xff2c6f96) : juce::Colour(0xff003049);
            t.djMid       = dark ? juce::Colour(0xfff77f00) : juce::Colour(0xffd62828);
            t.djHigh      = dark ? juce::Colour(0xfffcbf49) : juce::Colour(0xffc47f00);
            setM3Primary(juce::Colour(0xfffcbf49), juce::Colour(0xff422c00),
                         juce::Colour(0xff634200), juce::Colour(0xffffe5ad),
                         juce::Colour(0xffb84700), juce::Colour(0xffffffff),
                         juce::Colour(0xffffe0bd), juce::Colour(0xff381400));
            break;

        case PaletteId::cactus:
            // Coolors Midnight Navy Gradient: #0D1B2A · #1B263B · #415A77 · #778DA9 · #E0E1DD
            t.name = "Cactus";
            tintSurfaces(juce::Colour(0xff1b263b), 0.26f, 0.07f);
            t.waveQuiet   = dark ? juce::Colour(0xff415a77) : juce::Colour(0xff1b263b);
            t.waveAverage = dark ? juce::Colour(0xff778da9) : juce::Colour(0xff3b526b);
            t.waveHot     = dark ? juce::Colour(0xffe0e1dd) : juce::Colour(0xff0d1b2a);
            t.waveClip    = dark ? juce::Colour(0xfffb7185) : juce::Colour(0xffb91c1c);
            t.djLow       = dark ? juce::Colour(0xff415a77) : juce::Colour(0xff1b263b);
            t.djMid       = dark ? juce::Colour(0xff8ca4c4) : juce::Colour(0xff415a77);
            t.djHigh      = dark ? juce::Colour(0xffe0e1dd) : juce::Colour(0xff0d1b2a);
            setM3Primary(juce::Colour(0xff9bb4d4), juce::Colour(0xff0d1b2a),
                         juce::Colour(0xff293b54), juce::Colour(0xffdce7f7),
                         juce::Colour(0xff2b4361), juce::Colour(0xffffffff),
                         juce::Colour(0xffd4e3f7), juce::Colour(0xff0d1b2a));
            break;

        case PaletteId::pigeon:
            // Coolors Soft Lavender Twilight: #22223B · #4A4E69 · #9A8C98 · #C9ADA7 · #F2E9E4
            t.name = "Pigeon";
            tintSurfaces(juce::Colour(0xff22223b), 0.24f, 0.06f);
            t.waveQuiet   = dark ? juce::Colour(0xff757ba3) : juce::Colour(0xff4a4e69);
            t.waveAverage = dark ? juce::Colour(0xff9a8c98) : juce::Colour(0xff6b5c68);
            t.waveHot     = dark ? juce::Colour(0xffc9ada7) : juce::Colour(0xff8c635b);
            t.waveClip    = dark ? juce::Colour(0xfff28482) : juce::Colour(0xffb91c1c);
            t.djLow       = dark ? juce::Colour(0xff676d94) : juce::Colour(0xff22223b);
            t.djMid       = dark ? juce::Colour(0xffc9ada7) : juce::Colour(0xff7d6778);
            t.djHigh      = dark ? juce::Colour(0xfff2e9e4) : juce::Colour(0xff4a4e69);
            setM3Primary(juce::Colour(0xffd6beb9), juce::Colour(0xff382522),
                         juce::Colour(0xff523d3a), juce::Colour(0xfff2e9e4),
                         juce::Colour(0xff4a4e69), juce::Colour(0xffffffff),
                         juce::Colour(0xffe5e4f0), juce::Colour(0xff22223b));
            break;

        case PaletteId::noodle:
            // Coolors Peach Rose Velvet: #FFCDB2 · #FFB4A2 · #E5989B · #B5838D · #6D6875
            t.name = "Noodle";
            tintSurfaces(juce::Colour(0xff6d6875), 0.20f, 0.07f);
            t.waveQuiet   = dark ? juce::Colour(0xffb5838d) : juce::Colour(0xff6d6875);
            t.waveAverage = dark ? juce::Colour(0xffe5989b) : juce::Colour(0xff9e545c);
            t.waveHot     = dark ? juce::Colour(0xffffb4a2) : juce::Colour(0xffc25740);
            t.waveClip    = dark ? juce::Colour(0xffffcdb2) : juce::Colour(0xffbe123c);
            t.djLow       = dark ? juce::Colour(0xffb5838d) : juce::Colour(0xff6d6875);
            t.djMid       = dark ? juce::Colour(0xffe5989b) : juce::Colour(0xffb55d65);
            t.djHigh      = dark ? juce::Colour(0xffffcdb2) : juce::Colour(0xff9c636e);
            setM3Primary(juce::Colour(0xffffb4a2), juce::Colour(0xff4f1d15),
                         juce::Colour(0xff70352d), juce::Colour(0xffffdcd4),
                         juce::Colour(0xff9c515b), juce::Colour(0xffffffff),
                         juce::Colour(0xffffe2dc), juce::Colour(0xff3e1017));
            break;

        case PaletteId::sprocket:
            // Coolors Golden Summer Fields: #CCD5AE · #E9EDC9 · #FEFAE0 · #FAEDCD · #D4A373
            t.name = "Sprocket";
            tintSurfaces(juce::Colour(0xff6b705c), 0.18f, 0.07f);
            t.waveQuiet   = dark ? juce::Colour(0xffa3b18a) : juce::Colour(0xff4a5d34);
            t.waveAverage = dark ? juce::Colour(0xffccd5ae) : juce::Colour(0xff6b7042);
            t.waveHot     = dark ? juce::Colour(0xffd4a373) : juce::Colour(0xff9c6631);
            t.waveClip    = dark ? juce::Colour(0xffe07a5f) : juce::Colour(0xffb91c1c);
            t.djLow       = dark ? juce::Colour(0xff8fa371) : juce::Colour(0xff4a5d34);
            t.djMid       = dark ? juce::Colour(0xffd4a373) : juce::Colour(0xffa66f38);
            t.djHigh      = dark ? juce::Colour(0xfffefae0) : juce::Colour(0xff78844c);
            setM3Primary(juce::Colour(0xffd4e0b1), juce::Colour(0xff2c3319),
                         juce::Colour(0xff46522b), juce::Colour(0xffecf5d0),
                         juce::Colour(0xff637042), juce::Colour(0xffffffff),
                         juce::Colour(0xffe9edc9), juce::Colour(0xff20260e));
            break;

        case PaletteId::walrus:
            // Coolors Royal Plum Copper: #5F0F40 · #9A031E · #FB8B24 · #E36414 · #0F4C5C
            t.name = "Walrus";
            tintSurfaces(juce::Colour(0xff5f0f40), 0.18f, 0.05f);
            t.waveQuiet   = dark ? juce::Colour(0xff2488a3) : juce::Colour(0xff0f4c5c);
            t.waveAverage = dark ? juce::Colour(0xffe36414) : juce::Colour(0xffb54905);
            t.waveHot     = dark ? juce::Colour(0xfffb8b24) : juce::Colour(0xffc96608);
            t.waveClip    = dark ? juce::Colour(0xffd92647) : juce::Colour(0xff9a031e);
            t.djLow       = dark ? juce::Colour(0xff1c7d96) : juce::Colour(0xff0f4c5c);
            t.djMid       = dark ? juce::Colour(0xffc92a5b) : juce::Colour(0xff9a031e);
            t.djHigh      = dark ? juce::Colour(0xfffb8b24) : juce::Colour(0xffd9650b);
            setM3Primary(juce::Colour(0xffffb169), juce::Colour(0xff4a2300),
                         juce::Colour(0xff733606), juce::Colour(0xffffdec2),
                         juce::Colour(0xff7c1955), juce::Colour(0xffffffff),
                         juce::Colour(0xffffd6eb), juce::Colour(0xff3d0024));
            break;

        default:
            t.name = "Marmot";
            break;
    }

    // Gentle, closely-spaced full-window backdrop gradient (zero distortion, keeps UI crisp)
    if (dark)
    {
        t.bgGradientTop    = t.bgWindow.interpolatedWith(t.primaryContainer, 0.03f);
        t.bgGradientBottom = t.bgWindow.darker(0.05f);
    }
    else
    {
        t.bgGradientTop    = t.bgWindow.interpolatedWith(t.primaryContainer, 0.08f);
        t.bgGradientBottom = t.bgWindow.interpolatedWith(t.bgPanel, 0.35f).darker(0.02f);
    }

    t.chipLoud  = t.waveHot;
    t.chipQuiet = t.waveQuiet;
    t.chipClip  = t.waveClip;

    t.spectrumTrack     = t.waveAverage;
    t.spectrumAlbumMean = dark ? juce::Colour(0xff818cf8) : juce::Colour(0xff4f46e5);
    t.spectrumReference = t.waveHot;
    return t;
}

TileFamily classifyTile(double stLufs, double targetLufs, double tileTpDbtp,
                        double clipThresholdDbtp) noexcept
{
    if (std::isfinite(tileTpDbtp) && tileTpDbtp >= clipThresholdDbtp)
        return TileFamily::clip;
    if (!std::isfinite(stLufs) || !std::isfinite(targetLufs))
        return TileFamily::quiet;
    const double delta = stLufs - targetLufs;
    if (delta < -2.0)
        return TileFamily::quiet;
    if (delta > 2.0)
        return TileFamily::hot;
    return TileFamily::average;
}

juce::Colour colorForTile(double stLufs, double targetLufs, double tileTpDbtp,
                          const PaletteTokens& tokens,
                          double clipThresholdDbtp) noexcept
{
    switch (classifyTile(stLufs, targetLufs, tileTpDbtp, clipThresholdDbtp))
    {
        case TileFamily::quiet:   return tokens.waveQuiet;
        case TileFamily::average: return tokens.waveAverage;
        case TileFamily::hot:     return tokens.waveHot;
        case TileFamily::clip:    return tokens.waveClip;
    }
    return tokens.waveAverage;
}

double relativeLuminance(juce::Colour c) noexcept
{
    const double r = srgbChannelToLinear(c.getFloatRed());
    const double g = srgbChannelToLinear(c.getFloatGreen());
    const double b = srgbChannelToLinear(c.getFloatBlue());
    return 0.2126 * r + 0.7152 * g + 0.0722 * b;
}

double contrastRatio(juce::Colour a, juce::Colour b) noexcept
{
    const double la = relativeLuminance(a);
    const double lb = relativeLuminance(b);
    const double hi = std::max(la, lb);
    const double lo = std::min(la, lb);
    return (hi + 0.05) / (lo + 0.05);
}

juce::Colour simulateDeuteranopia(juce::Colour c) noexcept
{
    // Viénot et al. (1999) deuteranopia linear-RGB projection matrix.
    const double r = srgbChannelToLinear(c.getFloatRed());
    const double g = srgbChannelToLinear(c.getFloatGreen());
    const double b = srgbChannelToLinear(c.getFloatBlue());

    const double dr = 0.625 * r + 0.375 * g + 0.000 * b;
    const double dg = 0.700 * r + 0.300 * g + 0.000 * b;
    const double db = 0.000 * r + 0.300 * g + 0.700 * b;

    return juce::Colour::fromFloatRGBA(
        static_cast<float>(linearToSrgbChannel(dr)),
        static_cast<float>(linearToSrgbChannel(dg)),
        static_cast<float>(linearToSrgbChannel(db)),
        c.getFloatAlpha());
}

double colorDistanceRgb(juce::Colour a, juce::Colour b) noexcept
{
    const double dr = static_cast<double>(a.getFloatRed()) - static_cast<double>(b.getFloatRed());
    const double dg = static_cast<double>(a.getFloatGreen()) - static_cast<double>(b.getFloatGreen());
    const double db = static_cast<double>(a.getFloatBlue()) - static_cast<double>(b.getFloatBlue());
    return std::sqrt(dr * dr + dg * dg + db * db);
}

} // namespace mm::ui::palette
