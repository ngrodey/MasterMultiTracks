// src/ui/palette — MM-T21 palette token system (PLAN §5 card MM-T21; spec VZ
// REQ-VZ-04, AC-VZ-008, AC-VZ-009, EC-VZ-02/03, OQ-14 waveform tint mapping).
//
// 7 stock palettes (Thermal, Fire, Ice, Royal, Mono, Slate, Color-blind) x
// Dark / Light modes. Zero hard-coded hex in UI components: every component
// reads colors from PaletteTokens.
#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include <juce_graphics/juce_graphics.h>

namespace mm::ui::palette
{

enum class PaletteId : int
{
    thermal = 0,
    fire,
    ice,
    royal,
    mono,
    slate,
    colorBlind,
    // 9 Popular Coolors palettes (coolors.co/palettes/popular)
    sunnyBeach,
    neonCyber,
    oceanBreeze,
    vibrantFiesta,
    deepSeaSunset,
    summerFun,
    pastelDream,
    oliveGarden,
    retroTeal,
    // 6 more Popular Coolors palettes (coolors.co/palettes/popular)
    waffle,
    cactus,
    pigeon,
    noodle,
    sprocket,
    walrus,
    count
};

enum class ThemeMode : int
{
    dark = 0,
    light = 1,
};

struct PaletteTokens
{
    PaletteId id = PaletteId::sunnyBeach;
    ThemeMode mode = ThemeMode::dark;
    std::string name;

    // App surfaces & typography (Material Design 3 tonal surface container hierarchy)
    juce::Colour bgWindow;         // M3 surface
    juce::Colour bgGradientTop;    // Gentle top-left backdrop gradient stop
    juce::Colour bgGradientBottom; // Gentle bottom-right backdrop gradient stop
    juce::Colour bgPanel;          // M3 surfaceContainerLow
    juce::Colour bgSurface;        // M3 surfaceContainer
    juce::Colour bgElevated;       // M3 surfaceContainerHigh
    juce::Colour bgHighest;        // M3 surfaceContainerHighest
    juce::Colour bgRow;            // M3 surfaceContainer (list row)
    juce::Colour bgRowAlt;         // M3 surfaceContainerLow (alt row)
    juce::Colour bgRowSelected;    // M3 secondaryContainer / selected row
    juce::Colour border;           // M3 outline
    juce::Colour borderSubtle;     // M3 outlineVariant
    juce::Colour textPrimary;      // M3 onSurface
    juce::Colour textMuted;        // M3 onSurfaceVariant
    juce::Colour accent;           // M3 primary
    juce::Colour accentHover;      // M3 primary bright/hover
    juce::Colour onAccent;         // M3 onPrimary
    juce::Colour primaryContainer; // M3 primaryContainer
    juce::Colour onPrimaryContainer;
    juce::Colour secondaryContainer;
    juce::Colour onSecondaryContainer;

    // Waveform / loudness families (OQ-14)
    juce::Colour waveQuiet;      // ST < target - 2 LU
    juce::Colour waveAverage;    // target - 2 .. +2 LU
    juce::Colour waveHot;        // ST > target + 2 LU
    juce::Colour waveClip;       // TP >= -0.3 dBTP
    juce::Colour waveRmsOverlay; // subtle inner RMS highlight tint

    // 3-Band DJ Deck waveform colors (Low / Mid / High), synced to active theme
    juce::Colour djLow;          // 20-250 Hz (Sub + Bass kick body)
    juce::Colour djMid;          // 250 Hz-6 kHz (Vocals, snare, synths)
    juce::Colour djHigh;         // 6-20 kHz (Hi-hats, air, crisp transients)

    // Alert chips & spectrum strokes
    juce::Colour chipLoud;
    juce::Colour chipQuiet;
    juce::Colour chipClip;
    juce::Colour spectrumTrack;
    juce::Colour spectrumAlbumMean;
    juce::Colour spectrumReference;
    juce::Colour markerTimestamp;
    juce::Colour markerFrequency;
    juce::Colour trimShade;
};

struct PaletteEntryInfo
{
    PaletteId id;
    std::string key;
    std::string displayName;
};

// The 7 MVP palettes in display order.
const std::vector<PaletteEntryInfo>& stockPalettes();

// Resolve tokens for (paletteId, themeMode).
PaletteTokens resolvePalette(PaletteId id, ThemeMode mode);
PaletteId paletteIdFromKey(const std::string& key);
std::string paletteKey(PaletteId id);

// EC-VZ-03: "Custom (Pro)" entry is present in picker UI, disabled at MVP.
inline constexpr const char* kCustomPaletteLabel = "Custom (Pro)";
inline constexpr const char* kCustomPaletteTooltip = "Unlimited tier";

// OQ-14 waveform tile color mapping from stored ST loudness & per-tile TP.
enum class TileFamily
{
    quiet = 0,
    average = 1,
    hot = 2,
    clip = 3,
};

TileFamily classifyTile(double stLufs, double targetLufs, double tileTpDbtp,
                        double clipThresholdDbtp = -0.3) noexcept;

juce::Colour colorForTile(double stLufs, double targetLufs, double tileTpDbtp,
                          const PaletteTokens& tokens,
                          double clipThresholdDbtp = -0.3) noexcept;

// WCAG 2.1 relative luminance & contrast ratio (AC-VZ-009 unit test).
double relativeLuminance(juce::Colour c) noexcept;
double contrastRatio(juce::Colour a, juce::Colour b) noexcept;

// Viénot 1999 deuteranopia simulation + perceptual RGB distance (AC-VZ-009).
juce::Colour simulateDeuteranopia(juce::Colour c) noexcept;
double colorDistanceRgb(juce::Colour a, juce::Colour b) noexcept;

} // namespace mm::ui::palette
