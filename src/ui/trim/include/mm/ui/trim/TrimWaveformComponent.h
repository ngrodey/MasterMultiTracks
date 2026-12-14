// src/ui/trim — MM-T24/T25 interactive Trim waveform with draggable in/out
// handles, instant zero-decode recompute, Trim A/B diff strip, and album-wide
// trim shortcuts (REQ-WF-01, AC-WF-001..004, EC-WF-01..04).
#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include "mm/ui/shell/AppController.h"

namespace mm::ui::trim
{

class TrimWaveformComponent : public juce::Component,
                              private shell::AppController::Listener
{
public:
    TrimWaveformComponent();
    ~TrimWaveformComponent() override;

    void paint(juce::Graphics& g) override;
    void resized() override;
    void mouseDown(const juce::MouseEvent& e) override;
    void mouseDrag(const juce::MouseEvent& e) override;
    void mouseUp(const juce::MouseEvent& e) override;

private:
    void onAppStateChanged() override;
    juce::Rectangle<int> waveArea() const;
    double xToSeconds(int x, double duration) const;
    int secondsToX(double sec, double duration) const;

    enum class DragTarget { none, inHandle, outHandle };
    DragTarget dragging_ = DragTarget::none;

    juce::Component inHandleProxy_;
    juce::Component outHandleProxy_;
    juce::TextButton btnTrimAb_{ "Trim: A" };
    juce::TextButton btnApplyAlbum_{ "Trim Album" };
    juce::TextButton btnClearAlbum_{ "Clear All" };
    juce::Label lblDiffStrip_;
    juce::Label lblError_;
};

} // namespace mm::ui::trim
