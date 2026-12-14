// src/ui/spectrum — Visual EQ Spectrum + Integrated Track-Waveform Playbar.
#include "mm/ui/spectrum/BottomStudioBar.h"

#include "mm/app/PanelSlot.h"
#include "mm/app/RegisterFeature.h"
#include "mm/app/ShellModel.h"
#include "mm/ui/palette/Palette.h"
#include "mm/ui/palette/StudioLookAndFeel.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>

namespace mm::ui::spectrum
{
namespace
{
constexpr double kMinFreqHz = 20.0;
constexpr double kMaxFreqHz = 20000.0;
constexpr double kMinDb = -90.0;
constexpr double kMaxDb = 0.0;

juce::String fmtTime(double sec)
{
    if (!std::isfinite(sec) || sec < 0.0) sec = 0.0;
    const int s = static_cast<int>(sec);
    const int tenths = static_cast<int>((sec - static_cast<double>(s)) * 10.0);
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%d:%02d.%d", s / 60, s % 60, tenths);
    return buf;
}

juce::String fmtFreq(double hz)
{
    if (hz >= 1000.0)
    {
        char buf[32];
        std::snprintf(buf, sizeof(buf), "%.2f kHz", hz / 1000.0);
        return buf;
    }
    return juce::String(static_cast<int>(std::llround(hz))) + " Hz";
}

float dbToY(double db, float y0, float h)
{
    const double norm = std::clamp((db - kMinDb) / (kMaxDb - kMinDb), 0.0, 1.0);
    return y0 + h * static_cast<float>(1.0 - norm);
}
} // namespace

// ============================================================================
// SpectrumCanvas
// ============================================================================
SpectrumCanvas::SpectrumCanvas()
{
    setComponentID("vz-spectrum-panel");
    resetLiveAnalyzer();
}

void SpectrumCanvas::resetLiveAnalyzer() noexcept
{
    smoothedLiveDb_.fill(-100.0f);
    peakHoldDb_.fill(-100.0f);
    liveActive_ = false;
    liveDecaying_ = false;
}

const albummodel::TrackView* SpectrumCanvas::resolveDisplayTrack() const
{
    const auto& ctrl = shell::AppController::instance();
    const auto& snap = ctrl.snapshot();
    // Always track the currently loaded/playing song first so the EQ never
    // jumps to an unrelated track while audio is playing.
    if (ctrl.player().isLoaded() && ctrl.player().currentTrackId() > 0)
    {
        for (const auto& t : snap.tracks)
            if (t.trackId == ctrl.player().currentTrackId())
                return &t;
    }
    return ctrl.selectedTrack();
}

void SpectrumCanvas::tickLiveAnalyzer()
{
    const auto& ctrl = shell::AppController::instance();
    const auto& p = ctrl.player();
    const std::int64_t curTid = p.isLoaded() ? p.currentTrackId() : ctrl.selectedTrackId();
    const std::uint64_t curGen = p.tapGeneration();

    // Immediately clear stale analyzer frames when track changes or user seeks/stops.
    if (curTid != lastTrackId_ || curGen != lastTapGen_)
    {
        lastTrackId_ = curTid;
        lastTapGen_ = curGen;
        resetLiveAnalyzer();
        repaint();
    }

    if (p.isPlaying())
    {
        std::array<float, 256> rawDb{};
        bool gotLive = p.computeLiveSpectrum256(rawDb);

        // Headless fallback (no hardware audio output device): derive live EQ from
        // the track's stored 100ms 5-band series at the exact current playhead time.
        if (!gotLive)
        {
            if (const auto* tv = resolveDisplayTrack();
                tv != nullptr && tv->series.has_value() && tv->series->bandFrames.size() >= 5
                && !tv->series->bandFrames[0].empty() && tv->full.durationSeconds > 0.0)
            {
                const double frac = std::clamp(p.positionSeconds() / tv->full.durationSeconds, 0.0, 1.0);
                const std::size_t n = tv->series->bandFrames[0].size();
                const double pos = frac * static_cast<double>(n - 1);
                const std::size_t i0 = static_cast<std::size_t>(pos);
                const std::size_t i1 = std::min(n - 1, i0 + 1);
                const double t = pos - static_cast<double>(i0);

                std::array<double, 5> bDb{};
                for (std::size_t b = 0; b < 5; ++b)
                    bDb[b] = static_cast<double>(tv->series->bandFrames[b][i0]) * (1.0 - t)
                             + static_cast<double>(tv->series->bandFrames[b][i1]) * t;

                const std::array<double, 5> centers = { 35.0, 125.0, 700.0, 3500.0, 11000.0 };
                for (std::size_t i = 0; i < 256; ++i)
                {
                    const double hz = kMinFreqHz * std::pow(kMaxFreqHz / kMinFreqHz, static_cast<double>(i) / 255.0);
                    double db = bDb[0];
                    if (hz <= centers[0]) db = bDb[0];
                    else if (hz >= centers[4]) db = bDb[4];
                    else
                    {
                        for (std::size_t b = 0; b < 4; ++b)
                        {
                            if (hz >= centers[b] && hz <= centers[b + 1])
                            {
                                const double u = std::log(hz / centers[b]) / std::log(centers[b + 1] / centers[b]);
                                db = bDb[b] * (1.0 - u) + bDb[b + 1] * u;
                                break;
                            }
                        }
                    }
                    rawDb[i] = static_cast<float>(std::clamp(db, -100.0, 0.0));
                }
                gotLive = true;
            }
        }

        if (gotLive)
        {
            // Light 3-tap spatial smoothing so the live curve looks silky without losing resonances.
            std::array<float, 256> spatial = rawDb;
            for (std::size_t i = 1; i < 255; ++i)
                spatial[i] = 0.20f * rawDb[i - 1] + 0.60f * rawDb[i] + 0.20f * rawDb[i + 1];

            for (std::size_t i = 0; i < 256; ++i)
            {
                const float target = spatial[i];
                const float prev = smoothedLiveDb_[i];
                // Studio RTA ballistics: fast attack (snaps to kicks/snares), smooth release.
                const float coeff = (target > prev) ? 0.74f : 0.24f;
                smoothedLiveDb_[i] = prev + coeff * (target - prev);

                if (smoothedLiveDb_[i] >= peakHoldDb_[i])
                    peakHoldDb_[i] = smoothedLiveDb_[i];
                else
                    peakHoldDb_[i] = std::max(-100.0f, peakHoldDb_[i] - 0.45f);
            }
            liveActive_ = true;
            liveDecaying_ = false;
            repaint();
        }
        return;
    }

    // When paused/stopped, smoothly decay the live trace down to floor.
    if (liveActive_ || liveDecaying_)
    {
        bool anyAboveFloor = false;
        for (std::size_t i = 0; i < 256; ++i)
        {
            smoothedLiveDb_[i] = std::max(-100.0f, smoothedLiveDb_[i] - 3.2f);
            peakHoldDb_[i] = std::max(-100.0f, peakHoldDb_[i] - 2.0f);
            if (smoothedLiveDb_[i] > -94.0f || peakHoldDb_[i] > -94.0f)
                anyAboveFloor = true;
        }
        liveActive_ = false;
        liveDecaying_ = anyAboveFloor;
        repaint();
    }
}

double SpectrumCanvas::xToFreqHz(int x, int width) noexcept
{
    if (width <= 1) return kMinFreqHz;
    const double t = std::clamp(static_cast<double>(x) / static_cast<double>(width), 0.0, 1.0);
    return kMinFreqHz * std::pow(kMaxFreqHz / kMinFreqHz, t);
}

float SpectrumCanvas::freqHzToX(double hz, float x0, float width) noexcept
{
    const double clamped = std::clamp(hz, kMinFreqHz, kMaxFreqHz);
    const double t = std::log(clamped / kMinFreqHz) / std::log(kMaxFreqHz / kMinFreqHz);
    return x0 + static_cast<float>(t) * width;
}

void SpectrumCanvas::mouseMove(const juce::MouseEvent& e)
{
    hoverHz_ = xToFreqHz(e.x, getWidth());
    shell::AppController::instance().setSpectrumHoveredFreqHz(hoverHz_);
    repaint();
}

void SpectrumCanvas::mouseExit(const juce::MouseEvent&)
{
    hoverHz_.reset();
    shell::AppController::instance().setSpectrumHoveredFreqHz(std::nullopt);
    repaint();
}

void SpectrumCanvas::mouseDown(const juce::MouseEvent& e)
{
    auto& ctrl = shell::AppController::instance();
    const double hz = xToFreqHz(e.x, getWidth());
    const auto* tv = resolveDisplayTrack();
    if (e.mods.isPopupMenu() && tv != nullptr)
    {
        const std::int64_t tid = tv->trackId;
        const std::int64_t tMs = (ctrl.player().isLoaded() && ctrl.player().currentTrackId() == tid)
                                     ? static_cast<std::int64_t>(std::llround(ctrl.player().positionSeconds() * 1000.0))
                                     : 0;
        juce::PopupMenu m;
        m.addItem(1, "Add Frequency Marker (" + fmtFreq(hz) + ")");
        m.showMenuAsync(juce::PopupMenu::Options(), [tid, tMs, hz](int r)
        {
            if (r == 1)
                shell::AppController::instance().addSpotMarker(tid, tMs, hz, "");
        });
    }
}

void SpectrumCanvas::paint(juce::Graphics& g)
{
    const auto& ctrl = shell::AppController::instance();
    const auto& pal = ctrl.paletteTokens();
    const auto& snap = ctrl.snapshot();
    const auto r = getLocalBounds().toFloat().reduced(8.0f, 6.0f);

    // M3 Large 14dp tonal analyzer card (solid opaque well so EQ never washes out)
    palette::paintStudioBackdrop(g, *this, pal, 0.22f);
    g.setColour(pal.bgWindow);
    g.fillRoundedRectangle(r, 14.0f);

    const float plotTop = r.getY() + 18.0f;
    const float plotBottom = r.getBottom() - 16.0f;
    const float plotH = std::max(10.0f, plotBottom - plotTop);

    // 3-Band DJ crossover coordinates (250 Hz & 6 kHz — matching the 3-Band waveform!)
    const float xCrossLowMid  = freqHzToX(250.0, r.getX(), r.getWidth());
    const float xCrossMidHigh = freqHzToX(6000.0, r.getX(), r.getWidth());
    const double tLowMid  = std::clamp(static_cast<double>(xCrossLowMid - r.getX()) / std::max(1.0, static_cast<double>(r.getWidth())), 0.05, 0.90);
    const double tMidHigh = std::clamp(static_cast<double>(xCrossMidHigh - r.getX()) / std::max(1.0, static_cast<double>(r.getWidth())), tLowMid + 0.05, 0.96);

    auto makeTriBandGradient = [&](float alpha) -> juce::ColourGradient
    {
        juce::ColourGradient grad(pal.djLow.withAlpha(alpha), r.getX(), r.getCentreY(),
                                  pal.djHigh.withAlpha(alpha), r.getRight(), r.getCentreY(), false);
        grad.addColour(std::max(0.01, tLowMid - 0.025), pal.djLow.withAlpha(alpha));
        grad.addColour(std::min(0.99, tLowMid + 0.025), pal.djMid.withAlpha(alpha));
        grad.addColour(std::max(0.01, tMidHigh - 0.025), pal.djMid.withAlpha(alpha));
        grad.addColour(std::min(0.99, tMidHigh + 0.025), pal.djHigh.withAlpha(alpha));
        return grad;
    };

    // Subtle 3-band ambient header strip inside rounded well for instant visual parity with the waveform
    {
        juce::Graphics::ScopedSaveState stripClip(g);
        juce::Path wellP;
        wellP.addRoundedRectangle(r.reduced(1.0f), 13.0f);
        g.reduceClipRegion(wellP);
        g.setGradientFill(makeTriBandGradient(0.09f));
        g.fillRect(r.getX(), r.getY(), r.getWidth(), 18.0f);
    }

    // Horizontal dB gridlines
    g.setFont(palette::studioMonoFont(10.0f, false));
    for (double db : { -12.0, -24.0, -36.0, -48.0, -60.0, -72.0 })
    {
        const float y = dbToY(db, plotTop, plotH);
        g.setColour(pal.borderSubtle.withAlpha(0.75f));
        g.drawHorizontalLine(static_cast<int>(y), r.getX() + 1.0f, r.getRight() - 1.0f);
        g.setColour(pal.textMuted.withAlpha(0.70f));
        g.drawText(juce::String(static_cast<int>(db)) + " dB",
                   static_cast<int>(r.getX() + 6.0f), static_cast<int>(y - 7.0f),
                   38, 14, juce::Justification::centredLeft);
    }

    // 5-band vertical dividers & labels (20-60-250-2k-6k-20k Hz, OQ-08), colored to match 3-Band DJ zones
    const std::array<std::pair<double, const char*>, 4> bandEdges = {{
        { 60.0, "60 Hz" }, { 250.0, "250 Hz" }, { 2000.0, "2 kHz" }, { 6000.0, "6 kHz" }
    }};
    struct BandLabelSpec { double hz; const char* label; juce::Colour col; };
    const std::array<BandLabelSpec, 5> bandLabels = {{
        { 35.0,    "SUB",      pal.djLow  },
        { 125.0,   "BASS",     pal.djLow  },
        { 700.0,   "LOW-MID",  pal.djMid  },
        { 3500.0,  "HIGH-MID", pal.djMid  },
        { 11000.0, "HIGH",     pal.djHigh },
    }};
    for (const auto& [f, tick] : bandEdges)
    {
        const float x = freqHzToX(f, r.getX(), r.getWidth());
        const bool isDjCrossover = (f == 250.0 || f == 6000.0);
        g.setColour(isDjCrossover ? pal.border.withAlpha(0.85f) : pal.borderSubtle.withAlpha(0.75f));
        g.drawVerticalLine(static_cast<int>(x), r.getY() + 1.0f, r.getBottom() - 1.0f);
        g.setColour(pal.textMuted.withAlpha(0.75f));
        g.setFont(palette::studioMonoFont(10.0f, false));
        g.drawText(tick, static_cast<int>(x + 4.0f), static_cast<int>(r.getBottom() - 15.0f),
                   48, 14, juce::Justification::centredLeft);
    }
    g.setFont(palette::studioFont(10.5f, true));
    for (const auto& b : bandLabels)
    {
        const float x = freqHzToX(b.hz, r.getX(), r.getWidth());
        g.setColour(b.col.interpolatedWith(pal.textPrimary, 0.22f));
        g.drawText(b.label, static_cast<int>(x - 38), static_cast<int>(r.getY() + 3), 76, 14, juce::Justification::centred);
    }

    // Clip curves cleanly inside rounded M3 well
    {
        juce::Graphics::ScopedSaveState clipState(g);
        juce::Path clipPath;
        clipPath.addRoundedRectangle(r.reduced(1.0f), 13.0f);
        g.reduceClipRegion(clipPath);

        const auto drawTriBandPath = [&](const juce::Path& p, float strokeW, bool fill, float opacity)
        {
            if (fill)
            {
                juce::Path area = p;
                area.lineTo(r.getRight(), r.getBottom());
                area.lineTo(r.getX(), r.getBottom());
                area.closeSubPath();

                // Clip to curve area and paint vertical fade per Low / Mid / High frequency zone
                juce::Graphics::ScopedSaveState areaClip(g);
                g.reduceClipRegion(area);

                auto fillZone = [&](float x0, float x1, juce::Colour zoneCol)
                {
                    if (x1 <= x0) return;
                    juce::ColourGradient vg(zoneCol.withAlpha(0.42f * opacity), x0, plotTop,
                                            zoneCol.withAlpha(0.03f * opacity), x0, r.getBottom(), false);
                    g.setGradientFill(vg);
                    g.fillRect(x0, r.getY(), x1 - x0, r.getHeight());
                };
                fillZone(r.getX(),       xCrossLowMid,  pal.djLow);
                fillZone(xCrossLowMid,   xCrossMidHigh, pal.djMid);
                fillZone(xCrossMidHigh,  r.getRight(),  pal.djHigh);

                // Soft luminous tri-color bloom behind main stroke
                g.setGradientFill(makeTriBandGradient(0.28f * opacity));
                g.strokePath(p, juce::PathStrokeType(strokeW + 3.2f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            }
            g.setGradientFill(makeTriBandGradient(opacity));
            g.strokePath(p, juce::PathStrokeType(strokeW, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        };

        const auto drawSpectrumCurve = [&](const std::vector<std::uint16_t>& bins, juce::Colour col, float strokeW, bool fill, bool triBand = false, float triOpacity = 1.0f)
        {
            if (bins.size() < 2) return;
            juce::Path p;
            for (std::size_t i = 0; i < bins.size(); ++i)
            {
                const float x = r.getX() + (static_cast<float>(i) / static_cast<float>(bins.size() - 1)) * r.getWidth();
                const double db = -120.0 + (static_cast<double>(bins[i]) / 65535.0) * 120.0;
                const float y = dbToY(db, plotTop, plotH);
                if (i == 0) p.startNewSubPath(x, y);
                else p.lineTo(x, y);
            }
            if (triBand)
            {
                drawTriBandPath(p, strokeW, fill, triOpacity);
                return;
            }
            if (fill)
            {
                juce::Path area = p;
                area.lineTo(r.getRight(), r.getBottom());
                area.lineTo(r.getX(), r.getBottom());
                area.closeSubPath();
                juce::ColourGradient fillGrad(col.withAlpha(0.32f), r.getX(), plotTop,
                                              col.withAlpha(0.01f), r.getX(), r.getBottom(), false);
                g.setGradientFill(fillGrad);
                g.fillPath(area);

                g.setColour(col.withAlpha(0.24f));
                g.strokePath(p, juce::PathStrokeType(strokeW + 3.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            }
            g.setColour(col);
            g.strokePath(p, juce::PathStrokeType(strokeW, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        };

        const auto drawTriBandDbCurve = [&](const std::array<float, 256>& dbBins, float strokeW, bool fill, float opacity)
        {
            juce::Path p;
            for (std::size_t i = 0; i < dbBins.size(); ++i)
            {
                const float x = r.getX() + (static_cast<float>(i) / static_cast<float>(dbBins.size() - 1)) * r.getWidth();
                const float y = dbToY(static_cast<double>(dbBins[i]), plotTop, plotH);
                if (i == 0) p.startNewSubPath(x, y);
                else p.lineTo(x, y);
            }
            drawTriBandPath(p, strokeW, fill, opacity);
        };

        // 1. Frequency spot markers for the active track (always visible if user placed any)
        const auto* tv = resolveDisplayTrack();
        const bool showLive = liveActive_ || liveDecaying_;
        if (tv != nullptr)
        {
            for (const auto& sp : ctrl.spotsForTrack(tv->trackId))
            {
                if (!sp.freqHz.has_value()) continue;
                const float sx = freqHzToX(*sp.freqHz, r.getX(), r.getWidth());
                g.setColour(pal.markerFrequency.withAlpha(0.85f));
                g.drawVerticalLine(static_cast<int>(sx), r.getY(), r.getBottom());
                g.setColour(pal.markerFrequency);
                g.fillEllipse(sx - 4.0f, r.getY() + 17.0f, 8.0f, 8.0f);
            }
        }

        // 2. Live real-time tri-color FFT EQ (blank by default when nothing is playing)
        if (showLive)
        {
            // Tri-color falling peak-hold envelope + vibrant LIVE real-time FFT curve (Low / Mid / High)
            drawTriBandDbCurve(peakHoldDb_, 1.15f, false, 0.50f);
            drawTriBandDbCurve(smoothedLiveDb_, 2.4f, true, 1.0f);

            // Album 5-band mean reference line shown only while live audio is active
            if (snap.stats.valid)
            {
                const std::array<double, 5> centers = { 35.0, 125.0, 700.0, 3500.0, 11000.0 };
                juce::Path albumPath;
                std::vector<juce::Point<float>> pts;
                for (std::size_t b = 0; b < 5; ++b)
                {
                    if (snap.stats.bandMeansDb[b] <= -199.0) continue;
                    const float x = freqHzToX(centers[b], r.getX(), r.getWidth());
                    const float y = dbToY(snap.stats.bandMeansDb[b], plotTop, plotH);
                    pts.emplace_back(x, y);
                    if (pts.size() == 1) albumPath.startNewSubPath(x, y);
                    else albumPath.lineTo(x, y);
                }
                if (!pts.empty())
                {
                    g.setColour(pal.spectrumAlbumMean.withAlpha(0.65f));
                    g.strokePath(albumPath, juce::PathStrokeType(1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
                    for (const auto& pt : pts)
                    {
                        g.setColour(pal.bgWindow);
                        g.fillEllipse(pt.x - 3.5f, pt.y - 3.5f, 7.0f, 7.0f);
                        g.setColour(pal.spectrumAlbumMean.withAlpha(0.8f));
                        g.fillEllipse(pt.x - 2.2f, pt.y - 2.2f, 4.4f, 4.4f);
                    }
                }
            }
        }

        // 3. Active reference spectrum overlays (only when user explicitly loads & enables one)
        if (snap.referenceViewMode != albummodel::ReferenceViewMode::loudness)
        {
            for (const auto& ref : snap.references)
            {
                if (!ref.enabled || ref.spectrum256.empty()) continue;
                drawSpectrumCurve(ref.spectrum256, pal.spectrumReference, 1.7f, false);
            }
        }

        // Live EQ status pill in top-left when locked to real-time playback
        if (liveActive_)
        {
            juce::Rectangle<float> livePill(r.getX() + 8.0f, r.getY() + 20.0f, 64.0f, 17.0f);
            g.setColour(pal.bgElevated.withAlpha(0.88f));
            g.fillRoundedRectangle(livePill, 8.5f);
            g.setColour(pal.accent);
            g.fillEllipse(livePill.getX() + 7.0f, livePill.getCentreY() - 3.0f, 6.0f, 6.0f);
            g.setColour(pal.textPrimary);
            g.setFont(palette::studioFont(9.5f, true));
            g.drawText("LIVE EQ", livePill.withTrimmedLeft(16.0f).toNearestInt(), juce::Justification::centredLeft);
        }

        // Hover frequency crosshair & pill readout
        if (hoverHz_.has_value())
        {
            const float hx = freqHzToX(*hoverHz_, r.getX(), r.getWidth());
            g.setColour(pal.accent.withAlpha(0.75f));
            g.drawVerticalLine(static_cast<int>(hx), r.getY(), r.getBottom());

            const juce::String tip = fmtFreq(*hoverHz_) + "  ·  Press S to mark";
            const float pillW = 166.0f;
            const float pillH = 20.0f;
            const float px = std::clamp(hx + 8.0f, r.getX() + 6.0f, r.getRight() - pillW - 6.0f);
            const float py = r.getY() + 18.0f;
            juce::Rectangle<float> pill(px, py, pillW, pillH);
            g.setColour(pal.bgElevated.withAlpha(0.92f));
            g.fillRoundedRectangle(pill, 5.0f);
            g.setColour(pal.accent.withAlpha(0.7f));
            g.drawRoundedRectangle(pill, 5.0f, 1.0f);
            g.setColour(pal.textPrimary);
            g.setFont(palette::studioFont(11.5f, false));
            g.drawText(tip, pill.toNearestInt(), juce::Justification::centred);
        }
    }

    // Subtle M3 outlineVariant card edge
    g.setColour(pal.borderSubtle);
    g.drawRoundedRectangle(r, 14.0f, 1.0f);
}

// ============================================================================
// TrackPlaybarWaveform — The play bar IS the visual of the track!
// ============================================================================
TrackPlaybarWaveform::TrackPlaybarWaveform()
{
    setComponentID("wf-player-seek");
    setMouseCursor(juce::MouseCursor::PointingHandCursor);
}

const albummodel::TrackView* TrackPlaybarWaveform::resolveDisplayTrack() const
{
    const auto& ctrl = shell::AppController::instance();
    const auto& snap = ctrl.snapshot();
    if (ctrl.player().isLoaded() && ctrl.player().currentTrackId() > 0)
    {
        for (const auto& t : snap.tracks)
            if (t.trackId == ctrl.player().currentTrackId())
                return &t;
    }
    return ctrl.selectedTrack();
}

double TrackPlaybarWaveform::xToSeconds(int x, double duration) const
{
    const auto inner = getLocalBounds().toFloat().reduced(3.5f, 4.0f);
    if (inner.getWidth() <= 1.0f || duration <= 0.0) return 0.0;
    const double frac = std::clamp((static_cast<double>(x) - inner.getX()) / static_cast<double>(inner.getWidth()), 0.0, 1.0);
    return frac * duration;
}

float TrackPlaybarWaveform::secondsToX(double sec, double duration) const
{
    const auto inner = getLocalBounds().toFloat().reduced(3.5f, 4.0f);
    if (inner.getWidth() <= 1.0f || duration <= 0.0) return inner.getX();
    const double frac = std::clamp(sec / duration, 0.0, 1.0);
    return inner.getX() + static_cast<float>(frac) * inner.getWidth();
}

void TrackPlaybarWaveform::scrubToX(int x)
{
    auto& ctrl = shell::AppController::instance();
    const auto* tv = resolveDisplayTrack();
    if (tv == nullptr)
        return;

    const double dur = (ctrl.player().isLoaded() && ctrl.player().currentTrackId() == tv->trackId && ctrl.player().durationSeconds() > 0.0)
                           ? ctrl.player().durationSeconds()
                           : tv->full.durationSeconds;
    if (dur <= 0.0)
        return;

    if (ctrl.selectedTrackId() != tv->trackId)
        ctrl.selectTrack(tv->trackId);
    ctrl.seekPlayback(xToSeconds(x, dur));
    repaint();
}

void TrackPlaybarWaveform::mouseMove(const juce::MouseEvent& e)
{
    hoverX_ = e.x;
    const auto* tv = resolveDisplayTrack();
    if (tv != nullptr && tv->full.durationSeconds > 0.0)
    {
        const double dur = tv->full.durationSeconds;
        const float xIn = secondsToX(static_cast<double>(tv->trimInMs.value_or(0)) / 1000.0, dur);
        const float xOut = secondsToX(dur - static_cast<double>(tv->trimOutMs.value_or(0)) / 1000.0, dur);
        if (std::abs(static_cast<float>(e.x) - xIn) <= 7.0f || std::abs(static_cast<float>(e.x) - xOut) <= 7.0f)
            setMouseCursor(juce::MouseCursor::LeftRightResizeCursor);
        else
            setMouseCursor(juce::MouseCursor::PointingHandCursor);
    }
    repaint();
}

void TrackPlaybarWaveform::mouseExit(const juce::MouseEvent&)
{
    hoverX_.reset();
    setMouseCursor(juce::MouseCursor::PointingHandCursor);
    repaint();
}

void TrackPlaybarWaveform::mouseDown(const juce::MouseEvent& e)
{
    const auto* tv = resolveDisplayTrack();
    if (tv == nullptr)
        return;

    if (e.mods.isPopupMenu() && tv->full.durationSeconds > 0.0)
    {
        const double sec = xToSeconds(e.x, tv->full.durationSeconds);
        const std::int64_t tMs = static_cast<std::int64_t>(std::llround(sec * 1000.0));
        const std::int64_t tid = tv->trackId;
        juce::PopupMenu m;
        m.addItem(1, "Add Spot Marker at " + fmtTime(sec));
        m.showMenuAsync(juce::PopupMenu::Options(), [tid, tMs](int res)
        {
            if (res == 1)
                shell::AppController::instance().addSpotMarker(tid, tMs, std::nullopt, "");
        });
        return;
    }

    if (tv->full.durationSeconds > 0.0)
    {
        const double dur = tv->full.durationSeconds;
        const float xIn = secondsToX(static_cast<double>(tv->trimInMs.value_or(0)) / 1000.0, dur);
        const float xOut = secondsToX(dur - static_cast<double>(tv->trimOutMs.value_or(0)) / 1000.0, dur);
        if (std::abs(static_cast<float>(e.x) - xIn) <= 7.0f)
        {
            dragMode_ = DragMode::trimIn;
            return;
        }
        if (std::abs(static_cast<float>(e.x) - xOut) <= 7.0f)
        {
            dragMode_ = DragMode::trimOut;
            return;
        }
    }

    dragMode_ = DragMode::scrub;
    scrubToX(e.x);
}

void TrackPlaybarWaveform::mouseDrag(const juce::MouseEvent& e)
{
    if (dragMode_ == DragMode::none)
        return;
    hoverX_ = e.x;

    if (dragMode_ == DragMode::scrub)
    {
        scrubToX(e.x);
        return;
    }

    auto& ctrl = shell::AppController::instance();
    const auto* tv = resolveDisplayTrack();
    if (tv == nullptr || tv->full.durationSeconds <= 0.0)
        return;

    const double dur = tv->full.durationSeconds;
    const double curSec = xToSeconds(e.x, dur);
    double inSec = static_cast<double>(tv->trimInMs.value_or(0)) / 1000.0;
    double outSec = static_cast<double>(tv->trimOutMs.value_or(0)) / 1000.0;
    if (dragMode_ == DragMode::trimIn)
        inSec = std::clamp(curSec, 0.0, dur);
    else if (dragMode_ == DragMode::trimOut)
        outSec = std::clamp(dur - curSec, 0.0, dur);

    if (ctrl.selectedTrackId() != tv->trackId)
        ctrl.selectTrack(tv->trackId);
    (void)ctrl.setTrackTrimSeconds(tv->trackId, inSec, outSec);
    repaint();
}

void TrackPlaybarWaveform::mouseUp(const juce::MouseEvent&)
{
    dragMode_ = DragMode::none;
}

void TrackPlaybarWaveform::paint(juce::Graphics& g)
{
    const auto& ctrl = shell::AppController::instance();
    const auto& pal = ctrl.paletteTokens();
    const auto bounds = getLocalBounds().toFloat().reduced(0.5f, 1.0f);

    // M3 14dp tonal waveform trough
    g.setColour(pal.bgWindow);
    g.fillRoundedRectangle(bounds, 14.0f);

    const auto* tv = resolveDisplayTrack();
    if (tv == nullptr)
    {
        g.setColour(pal.textMuted.withAlpha(0.78f));
        g.setFont(palette::studioFont(12.5f, false));
        g.drawText("Select or play a track to scrub its 3-band waveform", bounds.toNearestInt(), juce::Justification::centred);
        g.setColour(pal.borderSubtle);
        g.drawRoundedRectangle(bounds, 14.0f, 1.0f);
        return;
    }

    const bool playerMatches = ctrl.player().isLoaded() && ctrl.player().currentTrackId() == tv->trackId;
    const double dur = (playerMatches && ctrl.player().durationSeconds() > 0.0)
                           ? ctrl.player().durationSeconds()
                           : tv->full.durationSeconds;
    const double pos = playerMatches ? ctrl.player().positionSeconds() : 0.0;
    const double playFrac = (dur > 0.0) ? std::clamp(pos / dur, 0.0, 1.0) : 0.0;

    const auto inner = bounds.reduced(3.0f, 3.0f);
    const float playX = inner.getX() + static_cast<float>(playFrac) * inner.getWidth();

    {
        juce::Graphics::ScopedSaveState clipState(g);
        juce::Path clipPath;
        clipPath.addRoundedRectangle(bounds.reduced(1.0f), 13.0f);
        g.reduceClipRegion(clipPath);

        // Subtle M3 primaryContainer played-region wash
        if (playFrac > 0.001)
        {
            g.setColour(pal.primaryContainer.withAlpha(0.32f));
            g.fillRect(bounds.getX(), bounds.getY(), playX - bounds.getX(), bounds.getHeight());
        }

        // Center zero-axis line
        const float midY = inner.getCentreY();
        g.setColour(pal.borderSubtle.withAlpha(0.75f));
        g.drawHorizontalLine(static_cast<int>(midY), inner.getX(), inner.getRight());

        // True 3-Band DJ Deck Waveform (Low / Mid / High, synced to active theme!)
        if (tv->series.has_value() && !tv->series->wavePeak.empty())
        {
            palette::ThreeBandWaveformInput wfIn;
            wfIn.wavePeak = &tv->series->wavePeak;
            wfIn.waveRms = &tv->series->waveRms;
            wfIn.bandFrames = &tv->series->bandFrames;
            wfIn.tpTiles = &tv->series->msLinear;
            wfIn.clipThresholdDbtp = ctrl.thresholds().clipDbtp;
            wfIn.alpha = 1.0f;
            wfIn.splitAtPlayhead = (playerMatches || playFrac > 0.001);
            wfIn.playheadX = playX;
            palette::drawThreeBandDjWaveform(g, inner, wfIn, pal);
        }

        // Trimmed-out intro/outro shade + subtle draggable trim edge handles
        if (dur > 0.0)
        {
            const float xIn = secondsToX(static_cast<double>(tv->trimInMs.value_or(0)) / 1000.0, dur);
            const float xOut = secondsToX(dur - static_cast<double>(tv->trimOutMs.value_or(0)) / 1000.0, dur);
            if (tv->isTrimActive())
            {
                g.setColour(pal.trimShade);
                if (xIn > bounds.getX())
                    g.fillRect(bounds.getX(), bounds.getY(), xIn - bounds.getX(), bounds.getHeight());
                if (xOut < bounds.getRight())
                    g.fillRect(xOut, bounds.getY(), bounds.getRight() - xOut, bounds.getHeight());
            }

            const bool showTrimHandles = tv->hasTrim() || hoverX_.has_value()
                                         || dragMode_ == DragMode::trimIn || dragMode_ == DragMode::trimOut;
            if (showTrimHandles)
            {
                auto drawTrimFlag = [&](float hx, bool isLeft)
                {
                    g.setColour(pal.accentHover.withAlpha(tv->hasTrim() ? 0.90f : 0.45f));
                    g.fillRect(hx - 1.0f, bounds.getY(), 2.0f, bounds.getHeight());
                    juce::Path flag;
                    const float dir = isLeft ? 1.0f : -1.0f;
                    flag.addTriangle(hx, bounds.getY(), hx + dir * 7.0f, bounds.getY(), hx, bounds.getY() + 7.0f);
                    g.fillPath(flag);
                };
                drawTrimFlag(xIn, true);
                drawTrimFlag(xOut, false);
            }
        }

        // Spot markers on playbar waveform
        if (dur > 0.0)
        {
            for (const auto& sp : ctrl.spotsForTrack(tv->trackId))
            {
                const double sf = std::clamp((static_cast<double>(sp.tMs) / 1000.0) / dur, 0.0, 1.0);
                const float sx = inner.getX() + static_cast<float>(sf) * inner.getWidth();
                const juce::Colour mc = sp.freqHz.has_value() ? pal.markerFrequency : pal.markerTimestamp;
                g.setColour(mc.withAlpha(0.8f));
                g.drawVerticalLine(static_cast<int>(sx), bounds.getY(), bounds.getBottom());
                g.setColour(mc);
                g.fillEllipse(sx - 3.0f, bounds.getY() + 2.0f, 6.0f, 6.0f);
            }
        }

        // Bottom thin played-progress bar
        if (playFrac > 0.001)
        {
            g.setColour(pal.accent);
            g.fillRect(bounds.getX(), bounds.getBottom() - 2.5f, playX - bounds.getX(), 2.5f);
        }

        // Hover ghost cursor + floating timestamp pill
        if (hoverX_.has_value() && dur > 0.0)
        {
            const float hx = std::clamp(static_cast<float>(*hoverX_), inner.getX(), inner.getRight());
            const double hFrac = std::clamp(static_cast<double>(hx - inner.getX()) / std::max(1.0, static_cast<double>(inner.getWidth())), 0.0, 1.0);
            g.setColour(pal.textPrimary.withAlpha(0.42f));
            g.drawVerticalLine(static_cast<int>(hx), bounds.getY(), bounds.getBottom());

            const juce::String hTxt = fmtTime(hFrac * dur);
            const float pw = 46.0f;
            const float ph = 16.0f;
            const float px = std::clamp(hx - pw * 0.5f, inner.getX() + 2.0f, inner.getRight() - pw - 2.0f);
            juce::Rectangle<float> pill(px, bounds.getY() + 3.0f, pw, ph);
            g.setColour(pal.bgElevated.withAlpha(0.92f));
            g.fillRoundedRectangle(pill, 4.0f);
            g.setColour(pal.border);
            g.drawRoundedRectangle(pill, 4.0f, 0.8f);
            g.setColour(pal.textPrimary);
            g.setFont(palette::studioMonoFont(10.5f, true));
            g.drawText(hTxt, pill.toNearestInt(), juce::Justification::centred);
        }

        // Glowing playhead needle
        if (playerMatches || playFrac > 0.0)
        {
            g.setColour(pal.accent.withAlpha(0.32f));
            g.fillRect(playX - 3.0f, bounds.getY(), 6.0f, bounds.getHeight());
            g.setColour(pal.textPrimary);
            g.fillRect(playX - 1.0f, bounds.getY(), 2.0f, bounds.getHeight());
            // Top diamond/capsule head
            g.setColour(pal.accent);
            g.fillRoundedRectangle(playX - 4.0f, bounds.getY() + 1.0f, 8.0f, 5.0f, 2.0f);
        }

        // Track title pill tucked in bottom-left + live theme 3-band legend in top-right
        {
            char info[96];
            std::snprintf(info, sizeof(info), "%s  ·  %.1f LUFS",
                          tv->displayName.c_str(), tv->active.integratedLufs);
            const juce::String badgeText(info);
            const float maxW = std::min(240.0f, inner.getWidth() * 0.45f);
            if (maxW > 70.0f)
            {
                juce::Rectangle<float> badge(inner.getX() + 4.0f, bounds.getBottom() - 20.0f, maxW, 16.0f);
                g.setColour(pal.bgWindow.withAlpha(0.82f));
                g.fillRoundedRectangle(badge, 5.0f);
                g.setColour(pal.textPrimary.withAlpha(0.95f));
                g.setFont(palette::studioFont(11.0f, false));
                g.drawFittedText(badgeText, badge.reduced(6.0f, 0.0f).toNearestInt(), juce::Justification::centredLeft, 1);
            }

            if (inner.getWidth() > 260.0f)
            {
                juce::Rectangle<float> leg(inner.getRight() - 122.0f, bounds.getY() + 4.0f, 118.0f, 15.0f);
                g.setColour(pal.bgWindow.withAlpha(0.78f));
                g.fillRoundedRectangle(leg, 5.0f);
                auto drawKey = [&](float x0, juce::Colour dotCol, const char* lbl)
                {
                    g.setColour(dotCol);
                    g.fillEllipse(x0, leg.getCentreY() - 3.0f, 6.0f, 6.0f);
                    g.setColour(pal.textPrimary.withAlpha(0.88f));
                    g.setFont(palette::studioFont(9.5f, true));
                    g.drawText(lbl, static_cast<int>(x0 + 8.0f), static_cast<int>(leg.getY()), 28, 15, juce::Justification::centredLeft);
                };
                drawKey(leg.getX() + 6.0f,  pal.djLow,  "LO");
                drawKey(leg.getX() + 42.0f, pal.djMid,  "MID");
                drawKey(leg.getX() + 82.0f, pal.djHigh, "HI");
            }
        }
    }

    // Outer M3 outline (accent-tinted on hover/drag)
    g.setColour((dragMode_ != DragMode::none || hoverX_.has_value()) ? pal.accent.withAlpha(0.85f) : pal.borderSubtle);
    g.drawRoundedRectangle(bounds, 14.0f, 1.0f);
}

// ============================================================================
// TransportIconButton — M3 Expressive Play FAB + Circular Tonal Icon Buttons
// ============================================================================
TransportIconButton::TransportIconButton(Kind k, const juce::String& label)
    : juce::TextButton(label), kind_(k)
{
}

void TransportIconButton::paintButton(juce::Graphics& g,
                                      bool shouldDrawButtonAsHighlighted,
                                      bool shouldDrawButtonAsDown)
{
    const auto& pal = shell::AppController::instance().paletteTokens();
    auto b = getLocalBounds().toFloat().reduced(0.5f);
    const bool isPrimary = (kind_ == Kind::playPause);

    // M3 FAB uses 12dp expressive squircle; secondary transport controls use full-circle tonal icon buttons
    const float radius = isPrimary ? 12.0f : (b.getHeight() * 0.5f);

    const juce::Colour bg = isPrimary
                                ? (isPlaying_ ? pal.accent : pal.primaryContainer)
                                : pal.bgElevated;
    const juce::Colour fg = isPrimary
                                ? (isPlaying_ ? pal.onAccent : pal.onPrimaryContainer)
                                : pal.textPrimary;

    g.setColour(bg);
    g.fillRoundedRectangle(b, radius);

    // M3 State Layer (8% hover / 12% press)
    if (shouldDrawButtonAsHighlighted || shouldDrawButtonAsDown)
    {
        g.setColour(fg.withAlpha(shouldDrawButtonAsDown ? 0.14f : 0.08f));
        g.fillRoundedRectangle(b, radius);
    }

    g.setColour(fg);

    const float cx = b.getCentreX();
    const float cy = b.getCentreY();

    if (kind_ == Kind::playPause)
    {
        if (isPlaying_)
        {
            g.fillRoundedRectangle(cx - 4.8f, cy - 5.5f, 3.2f, 11.0f, 1.2f);
            g.fillRoundedRectangle(cx + 1.6f, cy - 5.5f, 3.2f, 11.0f, 1.2f);
        }
        else
        {
            juce::Path tri;
            tri.addTriangle(cx - 3.5f, cy - 5.8f,
                            cx - 3.5f, cy + 5.8f,
                            cx + 6.0f, cy);
            g.fillPath(tri);
        }
    }
    else if (kind_ == Kind::stop)
    {
        g.fillRoundedRectangle(cx - 4.5f, cy - 4.5f, 9.0f, 9.0f, 1.5f);
    }
    else if (kind_ == Kind::prev)
    {
        g.fillRoundedRectangle(cx - 5.5f, cy - 4.5f, 2.0f, 9.0f, 0.8f);
        juce::Path tri;
        tri.addTriangle(cx + 5.0f, cy - 4.8f,
                        cx + 5.0f, cy + 4.8f,
                        cx - 2.5f, cy);
        g.fillPath(tri);
    }
    else if (kind_ == Kind::next)
    {
        juce::Path tri;
        tri.addTriangle(cx - 5.0f, cy - 4.8f,
                        cx - 5.0f, cy + 4.8f,
                        cx + 2.5f, cy);
        g.fillPath(tri);
        g.fillRoundedRectangle(cx + 3.5f, cy - 4.5f, 2.0f, 9.0f, 0.8f);
    }
}

// ============================================================================
// DeckTabToggleButton — Concept B v2 collapsible tab pill with colored dots
// ============================================================================
DeckTabToggleButton::DeckTabToggleButton(Style s, const juce::String& label)
    : juce::TextButton(label), style_(s)
{
}

void DeckTabToggleButton::paintButton(juce::Graphics& g, bool shouldDrawButtonAsHighlighted,
                                      bool shouldDrawButtonAsDown)
{
    const auto& pal = shell::AppController::instance().paletteTokens();
    const auto b = getLocalBounds().toFloat().reduced(0.5f);

    const juce::Colour bg = expanded_ ? pal.bgElevated : pal.bgWindow;
    const juce::Colour borderCol = expanded_
        ? (style_ == Style::triBandWave ? pal.djMid.withAlpha(0.65f) : pal.accentHover.withAlpha(0.65f))
        : pal.border;
    const juce::Colour fg = expanded_ ? pal.textPrimary : pal.textMuted;

    g.setColour(bg);
    g.fillRoundedRectangle(b, 8.0f);
    if (shouldDrawButtonAsHighlighted || shouldDrawButtonAsDown)
    {
        g.setColour(fg.withAlpha(shouldDrawButtonAsDown ? 0.12f : 0.06f));
        g.fillRoundedRectangle(b, 8.0f);
    }
    g.setColour(borderCol);
    g.drawRoundedRectangle(b, 8.0f, 1.0f);

    float x = b.getX() + 9.0f;
    const float cy = b.getCentreY();
    if (style_ == Style::triBandWave)
    {
        const juce::Colour dots[3] = { pal.djLow, pal.djMid, pal.djHigh };
        for (int i = 0; i < 3; ++i)
        {
            g.setColour(dots[i].withAlpha(expanded_ ? 1.0f : 0.45f));
            g.fillEllipse(x, cy - 2.5f, 5.0f, 5.0f);
            x += 6.5f;
        }
        x += 3.0f;
    }
    else
    {
        g.setColour((expanded_ ? pal.accentHover : pal.textMuted).withAlpha(expanded_ ? 1.0f : 0.55f));
        g.fillEllipse(x, cy - 3.0f, 6.0f, 6.0f);
        x += 10.0f;
    }

    g.setColour(fg);
    g.setFont(palette::studioFont(11.0f, true));
    auto textRect = juce::Rectangle<float>(x, b.getY(), b.getRight() - x - 6.0f, b.getHeight());
    g.drawText(getButtonText(), textRect.toNearestInt(), juce::Justification::centredLeft, true);
}

// ============================================================================
// BottomStudioBar::PlaybarSplitter — resize spectrum vs waveform playbar
// ============================================================================
class BottomStudioBar::PlaybarSplitter : public juce::Component
{
public:
    explicit PlaybarSplitter(BottomStudioBar& owner) : owner_(owner)
    {
        setComponentID("wf-playbar-splitter");
        setMouseCursor(juce::MouseCursor::UpDownResizeCursor);
        setRepaintsOnMouseActivity(true);
    }

    void paint(juce::Graphics& g) override
    {
        if (!isMouseOverOrDragging())
            return;
        const auto& pal = shell::AppController::instance().paletteTokens();
        const auto b = getLocalBounds().toFloat();
        g.setColour(pal.accent.withAlpha(isMouseButtonDown() ? 0.55f : 0.30f));
        g.fillRect(b.getX(), b.getCentreY() - 1.0f, b.getWidth(), 2.0f);
        g.setColour(pal.accent.withAlpha(isMouseButtonDown() ? 0.95f : 0.80f));
        g.fillRoundedRectangle(b.getCentreX() - 18.0f, b.getCentreY() - 1.5f, 36.0f, 3.0f, 1.5f);
    }

    void mouseDown(const juce::MouseEvent& e) override
    {
        startY_ = e.getEventRelativeTo(&owner_).y;
        startH_ = owner_.wavePanelHeight_;
    }

    void mouseDrag(const juce::MouseEvent& e) override
    {
        const int curY = e.getEventRelativeTo(&owner_).y;
        const int maxH = std::max(58, owner_.getHeight() - 44 - 56);
        owner_.wavePanelHeight_ = std::clamp(startH_ + (curY - startY_), 56, std::min(180, maxH));
        owner_.resized();
        owner_.repaint();
    }

    void mouseDoubleClick(const juce::MouseEvent&) override
    {
        owner_.wavePanelHeight_ = 88;
        owner_.resized();
        owner_.repaint();
    }

private:
    BottomStudioBar& owner_;
    int startY_ = 0;
    int startH_ = 88;
};

// ============================================================================
// BottomStudioBar — Concept B v2: Persistent Transport + Independent
// Collapsible 3-Band DJ Playback Waveform & Visual EQ Spectrum Tabs
// ============================================================================
BottomStudioBar::BottomStudioBar()
{
    setComponentID("ui-bottom-studio-bar");
    addAndMakeVisible(spectrumCanvas_);
    addAndMakeVisible(playbarWaveform_);

    playerBar_.setComponentID("wf-player-bar");
    auto wireBtn = [this](juce::Button& b, const char* cid, std::function<void()> cb)
    {
        b.setComponentID(cid);
        b.onClick = std::move(cb);
        playerBar_.addAndMakeVisible(b);
    };
    wireBtn(btnPrev_,     "wf-btn-prev",      [] { shell::AppController::instance().playPrevTrack(); });
    wireBtn(btnPlay_,     "wf-btn-play",      [] { shell::AppController::instance().togglePlayPause(); });
    wireBtn(btnStop_,     "wf-btn-stop",      [] { shell::AppController::instance().stopPlayback(); });
    wireBtn(btnNext_,     "wf-btn-next",      [] { shell::AppController::instance().playNextTrack(); });
    wireBtn(btnMarkSpot_, "wf-btn-mark-spot", [] { shell::AppController::instance().handlePressSKey(); });

    wireBtn(btnToggleWaveform_, "wf-tab-toggle-waveform", [this]
    {
        waveformExpanded_ = !waveformExpanded_;
        updateTabButtonStyles();
        syncShellBottomHeight();
        resized();
        repaint();
    });
    wireBtn(btnToggleEq_, "vz-tab-toggle-eq", [this]
    {
        eqExpanded_ = !eqExpanded_;
        updateTabButtonStyles();
        syncShellBottomHeight();
        resized();
        repaint();
    });
    btnToggleWaveform_.getProperties().set("mmShape", "chip");
    btnToggleEq_.getProperties().set("mmShape", "chip");
    btnMarkSpot_.getProperties().set("mmShape", "chip");

    lblTrackTitle_.setComponentID("wf-player-track-title");
    lblTrackTitle_.setFont(palette::studioFont(12.5f, true));
    lblTrackTitle_.setJustificationType(juce::Justification::centredLeft);
    playerBar_.addAndMakeVisible(lblTrackTitle_);

    lblTimecode_.setComponentID("wf-player-timecode");
    lblTimecode_.setFont(palette::studioMonoFont(12.0f, false));
    lblTimecode_.setJustificationType(juce::Justification::centredLeft);
    playerBar_.addAndMakeVisible(lblTimecode_);

    lblVolIcon_.setText("VOL", juce::dontSendNotification);
    lblVolIcon_.setFont(palette::studioFont(10.5f, true));
    lblVolIcon_.setJustificationType(juce::Justification::centredRight);
    playerBar_.addAndMakeVisible(lblVolIcon_);

    volumeSlider_.setComponentID("wf-player-volume");
    volumeSlider_.setSliderStyle(juce::Slider::LinearHorizontal);
    volumeSlider_.setTextBoxStyle(juce::Slider::NoTextBox, true, 0, 0);
    volumeSlider_.setRange(0.0, 1.0, 0.01);
    volumeSlider_.setValue(0.85, juce::dontSendNotification);
    volumeSlider_.onValueChange = [this]
    {
        shell::AppController::instance().setPlaybackVolume(static_cast<float>(volumeSlider_.getValue()));
    };
    playerBar_.addAndMakeVisible(volumeSlider_);

    addAndMakeVisible(playerBar_);

    playbarSplitter_ = std::make_unique<PlaybarSplitter>(*this);
    addAndMakeVisible(*playbarSplitter_);
    playbarSplitter_->toFront(false);

    shell::AppController::instance().addListener(this);
    onAppStateChanged();
    startTimerHz(30);
}

BottomStudioBar::~BottomStudioBar()
{
    stopTimer();
    shell::AppController::instance().removeListener(this);
}

void BottomStudioBar::updateTabButtonStyles()
{
    btnToggleWaveform_.setExpandedState(waveformExpanded_);
    btnToggleWaveform_.setButtonText(waveformExpanded_ ? "3-Band Wave v" : "3-Band Wave >");

    btnToggleEq_.setExpandedState(eqExpanded_);
    btnToggleEq_.setButtonText(eqExpanded_ ? "Visual EQ v" : "Visual EQ >");
}

void BottomStudioBar::syncShellBottomHeight()
{
    constexpr int kBarH = 44;
    int targetH = kBarH;
    if (waveformExpanded_)
        targetH += wavePanelHeight_;
    if (eqExpanded_)
        targetH += eqPanelHeight_;

    if (auto* sw = dynamic_cast<app::ShellWindow*>(getTopLevelComponent()))
        sw->setBottomPaneHeight(targetH);
}

void BottomStudioBar::onAppStateChanged()
{
    const auto& pal = shell::AppController::instance().paletteTokens();
    btnMarkSpot_.setColour(juce::TextButton::buttonColourId, pal.secondaryContainer);
    btnMarkSpot_.setColour(juce::TextButton::textColourOffId, pal.onSecondaryContainer);
    lblTrackTitle_.setColour(juce::Label::textColourId, pal.textPrimary);
    lblTimecode_.setColour(juce::Label::textColourId, pal.accent);
    lblVolIcon_.setColour(juce::Label::textColourId, pal.textMuted);
    updateTabButtonStyles();

    syncTransportUi();
    spectrumCanvas_.repaint();
    playbarWaveform_.repaint();
    repaint();
}

void BottomStudioBar::timerCallback()
{
    syncTransportUi();
    if (eqExpanded_)
        spectrumCanvas_.tickLiveAnalyzer();
    if (waveformExpanded_ && shell::AppController::instance().player().isPlaying())
        playbarWaveform_.repaint();
}

void BottomStudioBar::syncTransportUi()
{
    const auto& ctrl = shell::AppController::instance();
    const auto& p = ctrl.player();
    btnPlay_.setPlayingState(p.isPlaying());
    btnPlay_.setButtonText(p.isPlaying() ? "Pause" : "Play");

    const albummodel::TrackView* displayTrack = nullptr;
    if (p.isLoaded() && p.currentTrackId() > 0)
    {
        for (const auto& t : ctrl.snapshot().tracks)
        {
            if (t.trackId == p.currentTrackId())
            {
                displayTrack = &t;
                break;
            }
        }
    }
    if (displayTrack == nullptr)
        displayTrack = ctrl.selectedTrack();

    if (displayTrack != nullptr)
        lblTrackTitle_.setText(juce::String::fromUTF8(displayTrack->displayName.c_str()), juce::dontSendNotification);
    else
        lblTrackTitle_.setText("No track selected", juce::dontSendNotification);

    double pos = p.positionSeconds();
    double dur = p.durationSeconds();
    if (!p.isLoaded())
    {
        pos = 0.0;
        if (displayTrack != nullptr)
            dur = displayTrack->full.durationSeconds;
    }
    lblTimecode_.setText(fmtTime(pos) + " / " + fmtTime(dur), juce::dontSendNotification);
}

void BottomStudioBar::paint(juce::Graphics& g)
{
    const auto& pal = shell::AppController::instance().paletteTokens();
    palette::paintStudioBackdrop(g, *this, pal, 0.22f);

    // Top panel separator
    g.setColour(pal.border);
    g.drawLine(0.0f, 0.0f, static_cast<float>(getWidth()), 0.0f, 1.0f);

    // Persistent top transport & collapsible tabs shelf
    const auto pb = playerBar_.getBounds().toFloat();
    g.setColour(pal.bgSurface.withAlpha(0.92f));
    g.fillRect(pb);
    g.setColour(pal.borderSubtle);
    g.drawLine(0.0f, pb.getBottom() - 1.0f, static_cast<float>(getWidth()), pb.getBottom() - 1.0f, 1.0f);

    // 3-Band DJ Playback Waveform inline header & tri-band legend
    if (waveformExpanded_ && !waveHeaderBounds_.isEmpty())
    {
        auto hr = waveHeaderBounds_.toFloat();
        g.setColour(pal.bgPanel.withAlpha(0.88f));
        g.fillRect(hr);

        auto left = hr.reduced(12.0f, 0.0f);
        g.setFont(palette::studioMonoFont(9.5f, true));
        g.setColour(pal.textMuted);
        g.drawText("3-BAND DJ PLAYBACK WAVEFORM", left.removeFromLeft(184.0f), juce::Justification::centredLeft);

        auto drawLegendDot = [&](juce::Colour c, const char* label, float w)
        {
            auto seg = left.removeFromLeft(w);
            g.setColour(c);
            g.fillEllipse(seg.getX(), seg.getCentreY() - 3.0f, 6.0f, 6.0f);
            g.drawText(label, seg.withTrimmedLeft(9.0f), juce::Justification::centredLeft);
        };
        drawLegendDot(pal.djLow,  "LOW 20-250Hz",  86.0f);
        drawLegendDot(pal.djMid,  "MID 250-6kHz",  86.0f);
        drawLegendDot(pal.djHigh, "HIGH 6-20kHz",  86.0f);

        g.setFont(palette::studioFont(10.0f, false));
        g.setColour(pal.textMuted.withAlpha(0.8f));
        g.drawText("Click / Drag to Scrub  |  Drag handles to Trim",
                   hr.reduced(12.0f, 0.0f), juce::Justification::centredRight);
    }
}

void BottomStudioBar::resized()
{
    auto r = getLocalBounds();
    constexpr int kBarH = 44;
    auto pb = r.removeFromTop(std::min(kBarH, r.getHeight()));
    playerBar_.setBounds(pb);

    // Layout persistent transport & collapsible tab toggles bar
    {
        auto pr = pb.withZeroOrigin().reduced(12, 6);
        auto transport = pr.removeFromLeft(138);
        const int btnY = (transport.getHeight() - 30) / 2;
        btnPrev_.setBounds(transport.getX(),       transport.getY() + btnY + 1, 28, 28);
        btnPlay_.setBounds(transport.getX() + 32,  transport.getY() + btnY,     32, 30);
        btnStop_.setBounds(transport.getX() + 68,  transport.getY() + btnY + 1, 28, 28);
        btnNext_.setBounds(transport.getX() + 100, transport.getY() + btnY + 1, 28, 28);

        // Right cluster: Volume + Visual EQ tab + 3-Band Wave tab
        volumeSlider_.setBounds(pr.removeFromRight(84).withSizeKeepingCentre(84, 22));
        lblVolIcon_.setBounds(pr.removeFromRight(28).withSizeKeepingCentre(28, 22));
        pr.removeFromRight(10);
        btnToggleEq_.setBounds(pr.removeFromRight(106).withSizeKeepingCentre(106, 26));
        pr.removeFromRight(6);
        btnToggleWaveform_.setBounds(pr.removeFromRight(132).withSizeKeepingCentre(132, 26));
        pr.removeFromRight(10);

        // Center-left: Track title, timecode, + Spot (S)
        const int titleW = std::clamp(pr.getWidth() - 210, 90, 240);
        lblTrackTitle_.setBounds(pr.removeFromLeft(titleW));
        pr.removeFromLeft(8);
        lblTimecode_.setBounds(pr.removeFromLeft(102));
        pr.removeFromLeft(8);
        btnMarkSpot_.setBounds(pr.removeFromLeft(88).withSizeKeepingCentre(88, 26));
    }

    // Collapsible panels below transport bar
    playbarWaveform_.setVisible(waveformExpanded_);
    spectrumCanvas_.setVisible(eqExpanded_);
    waveHeaderBounds_ = {};

    if (waveformExpanded_ && eqExpanded_)
    {
        const int clampedW = std::clamp(wavePanelHeight_, 56, std::max(56, r.getHeight() - 56));
        auto waveArea = r.removeFromTop(clampedW);
        waveHeaderBounds_ = waveArea.removeFromTop(18);
        playbarWaveform_.setBounds(waveArea.reduced(10, 4));
        spectrumCanvas_.setBounds(r);

        if (playbarSplitter_ != nullptr)
        {
            playbarSplitter_->setVisible(true);
            playbarSplitter_->setBounds(0, r.getY() - 3, getWidth(), 6);
            playbarSplitter_->toFront(false);
        }
    }
    else if (waveformExpanded_)
    {
        waveHeaderBounds_ = r.removeFromTop(18);
        playbarWaveform_.setBounds(r.reduced(10, 4));
        spectrumCanvas_.setBounds({});
        if (playbarSplitter_ != nullptr)
            playbarSplitter_->setVisible(false);
    }
    else if (eqExpanded_)
    {
        playbarWaveform_.setBounds({});
        spectrumCanvas_.setBounds(r);
        if (playbarSplitter_ != nullptr)
            playbarSplitter_->setVisible(false);
    }
    else
    {
        playbarWaveform_.setBounds({});
        spectrumCanvas_.setBounds({});
        if (playbarSplitter_ != nullptr)
            playbarSplitter_->setVisible(false);
    }
}

namespace
{
void registerBottomStudioBar()
{
    app::PanelSlotRegistry::instance().registerPanel({
        "ui-bottom-studio-bar",
        app::PanelSlot::bottomBar,
        "Visual EQ Spectrum & Audio Player",
        [] { return std::make_unique<BottomStudioBar>(); },
    });
}
MM_REGISTER_FEATURE(registerBottomStudioBar)
} // namespace

} // namespace mm::ui::spectrum
