// src/ui/spectrum — bottomBar PanelSlot: Always-on Visual EQ Spectrum (MM-T20,
// REQ-VZ-03, AC-VZ-006/007) + Integrated Audio Player with Track Waveform
// Playbar (MM-T23, REQ-WF-03, AC-WF-008) + hover frequency spot marking.
#pragma once

#include <optional>
#include <juce_gui_basics/juce_gui_basics.h>

#include "mm/ui/shell/AppController.h"

namespace mm::ui::spectrum
{

class SpectrumCanvas : public juce::Component
{
public:
    SpectrumCanvas();

    void paint(juce::Graphics& g) override;
    void mouseMove(const juce::MouseEvent& e) override;
    void mouseExit(const juce::MouseEvent& e) override;
    void mouseDown(const juce::MouseEvent& e) override;

    // Advance live RTA FFT spectrum & peak-hold ballistics at 30 Hz.
    void tickLiveAnalyzer();
    void resetLiveAnalyzer() noexcept;

    static double xToFreqHz(int x, int width) noexcept;
    static float freqHzToX(double hz, float x0, float width) noexcept;

private:
    const albummodel::TrackView* resolveDisplayTrack() const;

    std::optional<double> hoverHz_;
    std::array<float, 256> smoothedLiveDb_{};
    std::array<float, 256> peakHoldDb_{};
    bool liveActive_ = false;
    bool liveDecaying_ = false;
    std::int64_t lastTrackId_ = 0;
    std::uint64_t lastTapGen_ = 0;
};

// Interactive waveform playbar showing the active/selected track's full
// loudness-tinted peak+RMS visual, played/unplayed split, glowing playhead,
// trim shading, spot pins, and click/drag scrubbing with hover timecode preview.
class TrackPlaybarWaveform : public juce::Component
{
public:
    TrackPlaybarWaveform();

    void paint(juce::Graphics& g) override;
    void mouseMove(const juce::MouseEvent& e) override;
    void mouseExit(const juce::MouseEvent& e) override;
    void mouseDown(const juce::MouseEvent& e) override;
    void mouseDrag(const juce::MouseEvent& e) override;
    void mouseUp(const juce::MouseEvent& e) override;

private:
    const albummodel::TrackView* resolveDisplayTrack() const;
    void scrubToX(int x);
    double xToSeconds(int x, double duration) const;
    float secondsToX(double sec, double duration) const;

    enum class DragMode { none, scrub, trimIn, trimOut };
    DragMode dragMode_ = DragMode::none;
    std::optional<int> hoverX_;
};

// Crisp vector-icon transport button inheriting TextButton so componentIDs and
// button semantics remain 100% standard.
class TransportIconButton : public juce::TextButton
{
public:
    enum class Kind { prev, playPause, stop, next };
    explicit TransportIconButton(Kind k, const juce::String& label = {});

    void setPlayingState(bool playing) noexcept { isPlaying_ = playing; repaint(); }
    void paintButton(juce::Graphics& g, bool shouldDrawButtonAsHighlighted,
                     bool shouldDrawButtonAsDown) override;

private:
    Kind kind_;
    bool isPlaying_ = false;
};

// Collapsible bottom-deck tab button with tri-band / EQ indicator dots (Concept B v2).
class DeckTabToggleButton : public juce::TextButton
{
public:
    enum class Style { triBandWave, visualEq };
    DeckTabToggleButton(Style s, const juce::String& label);

    void setExpandedState(bool expanded) noexcept { expanded_ = expanded; repaint(); }
    void paintButton(juce::Graphics& g, bool shouldDrawButtonAsHighlighted,
                     bool shouldDrawButtonAsDown) override;

private:
    Style style_;
    bool expanded_ = true;
};

class BottomStudioBar : public juce::Component,
                        private shell::AppController::Listener,
                        private juce::Timer
{
public:
    BottomStudioBar();
    ~BottomStudioBar() override;

    void paint(juce::Graphics& g) override;
    void resized() override;

private:
    void onAppStateChanged() override;
    void timerCallback() override;
    void syncTransportUi();
    void updateTabButtonStyles();
    void syncShellBottomHeight();

    class PlaybarSplitter;

    SpectrumCanvas spectrumCanvas_;
    std::unique_ptr<PlaybarSplitter> playbarSplitter_;
    bool waveformExpanded_ = true;
    bool eqExpanded_ = true;
    int wavePanelHeight_ = 88;
    int eqPanelHeight_ = 124;
    juce::Rectangle<int> waveHeaderBounds_;

    juce::Component playerBar_;
    TransportIconButton btnPrev_{ TransportIconButton::Kind::prev, "|<" };
    TransportIconButton btnPlay_{ TransportIconButton::Kind::playPause, "Play" };
    TransportIconButton btnStop_{ TransportIconButton::Kind::stop, "Stop" };
    TransportIconButton btnNext_{ TransportIconButton::Kind::next, ">|" };
    juce::Label lblTrackTitle_;
    juce::Label lblTimecode_;
    DeckTabToggleButton btnToggleWaveform_{ DeckTabToggleButton::Style::triBandWave, "3-Band Wave v" };
    DeckTabToggleButton btnToggleEq_{ DeckTabToggleButton::Style::visualEq, "Visual EQ v" };
    TrackPlaybarWaveform playbarWaveform_;
    juce::Label lblVolIcon_;
    juce::Slider volumeSlider_;
    juce::TextButton btnMarkSpot_{ "+ Spot (S)" };
};

} // namespace mm::ui::spectrum
