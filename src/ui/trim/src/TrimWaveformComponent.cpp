// src/ui/trim — Compact Trim Controls card in TrackDetailsPanel (waveform visual
// now lives in the bottom playbar; trim A/B, album apply/clear, and live diff
// readout stay right here in Track Details).
#include "mm/ui/trim/TrimWaveformComponent.h"

#include "mm/ui/palette/Palette.h"
#include "mm/ui/palette/StudioLookAndFeel.h"

#include <cstdio>

namespace mm::ui::trim
{

TrimWaveformComponent::TrimWaveformComponent()
{
    setComponentID("wf-trim-waveform");

    // Zero-visual handle proxies preserved for componentID compatibility.
    inHandleProxy_.setComponentID("wf-trim-in-handle");
    inHandleProxy_.setInterceptsMouseClicks(false, false);
    addChildComponent(inHandleProxy_);

    outHandleProxy_.setComponentID("wf-trim-out-handle");
    outHandleProxy_.setInterceptsMouseClicks(false, false);
    addChildComponent(outHandleProxy_);

    btnTrimAb_.setComponentID("wf-trim-ab-toggle");
    btnTrimAb_.onClick = []
    {
        auto& ctrl = shell::AppController::instance();
        if (ctrl.selectedTrackId() > 0)
            ctrl.toggleTrackTrimAb(ctrl.selectedTrackId());
    };
    addAndMakeVisible(btnTrimAb_);

    btnApplyAlbum_.setComponentID("wf-trim-album-apply");
    btnApplyAlbum_.onClick = []
    {
        auto& ctrl = shell::AppController::instance();
        if (ctrl.selectedTrackId() > 0)
            ctrl.applyTrackTrimAcrossAlbum(ctrl.selectedTrackId());
    };
    addAndMakeVisible(btnApplyAlbum_);

    btnClearAlbum_.setComponentID("wf-trim-album-clear");
    btnClearAlbum_.onClick = [] { shell::AppController::instance().clearAllAlbumTrims(); };
    addAndMakeVisible(btnClearAlbum_);

    lblDiffStrip_.setComponentID("wf-trim-diff-strip");
    lblDiffStrip_.setFont(palette::studioFont(11.8f, false));
    lblDiffStrip_.setJustificationType(juce::Justification::centredLeft);
    addAndMakeVisible(lblDiffStrip_);

    lblError_.setComponentID("wf-trim-error");
    lblError_.setFont(palette::studioFont(11.5f, false));
    lblError_.setJustificationType(juce::Justification::centredLeft);
    addChildComponent(lblError_);

    shell::AppController::instance().addListener(this);
    onAppStateChanged();
}

TrimWaveformComponent::~TrimWaveformComponent()
{
    shell::AppController::instance().removeListener(this);
}

void TrimWaveformComponent::onAppStateChanged()
{
    const auto& ctrl = shell::AppController::instance();
    const auto& pal = ctrl.paletteTokens();
    const auto* tv = ctrl.selectedTrack();

    for (auto* b : { &btnTrimAb_, &btnApplyAlbum_, &btnClearAlbum_ })
    {
        b->setColour(juce::TextButton::buttonColourId, pal.secondaryContainer);
        b->setColour(juce::TextButton::textColourOffId, pal.onSecondaryContainer);
    }

    if (tv != nullptr && tv->hasTrim() && tv->trimmed.valid)
    {
        btnTrimAb_.setEnabled(true);
        btnTrimAb_.setButtonText(tv->trimAbShowingFull ? "Trim: B (Full)" : "Trim: A (Trimmed)");
        btnTrimAb_.setColour(juce::TextButton::buttonColourId,
                             tv->trimAbShowingFull ? pal.secondaryContainer : pal.primaryContainer);
        btnTrimAb_.setColour(juce::TextButton::textColourOffId,
                             tv->trimAbShowingFull ? pal.onSecondaryContainer : pal.onPrimaryContainer);
        char buf[128];
        std::snprintf(buf, sizeof(buf), "Trimmed %.2f LUFS | Full %.2f LUFS (in %.1fs, out %.1fs)",
                      tv->trimmed.integratedLufs, tv->full.integratedLufs,
                      static_cast<double>(tv->trimInMs.value_or(0)) / 1000.0,
                      static_cast<double>(tv->trimOutMs.value_or(0)) / 1000.0);
        lblDiffStrip_.setText(buf, juce::dontSendNotification);
    }
    else
    {
        btnTrimAb_.setEnabled(false);
        btnTrimAb_.setButtonText("Trim: Full");
        lblDiffStrip_.setText("Drag playbar waveform edges to trim intro/outro", juce::dontSendNotification);
    }
    lblDiffStrip_.setColour(juce::Label::textColourId, pal.textMuted);

    const bool hasErr = !ctrl.lastTrimError().empty();
    lblError_.setVisible(hasErr);
    lblError_.setText(ctrl.lastTrimError(), juce::dontSendNotification);
    lblError_.setColour(juce::Label::textColourId, pal.waveClip);

    resized();
    repaint();
}

juce::Rectangle<int> TrimWaveformComponent::waveArea() const
{
    return {};
}

double TrimWaveformComponent::xToSeconds(int, double) const
{
    return 0.0;
}

int TrimWaveformComponent::secondsToX(double, double) const
{
    return 0;
}

void TrimWaveformComponent::resized()
{
    auto r = getLocalBounds().reduced(6, 5);
    auto row = r.removeFromTop(24);
    btnTrimAb_.setBounds(row.removeFromLeft(118));     row.removeFromLeft(5);
    btnApplyAlbum_.setBounds(row.removeFromLeft(90));  row.removeFromLeft(5);
    btnClearAlbum_.setBounds(row.removeFromLeft(74));

    r.removeFromTop(3);
    lblDiffStrip_.setBounds(r.removeFromTop(17));
    if (lblError_.isVisible())
        lblError_.setBounds(r.removeFromTop(15));

    inHandleProxy_.setBounds(0, 0, 0, 0);
    outHandleProxy_.setBounds(0, 0, 0, 0);
}

void TrimWaveformComponent::paint(juce::Graphics& g)
{
    const auto& pal = shell::AppController::instance().paletteTokens();
    const auto b = getLocalBounds().toFloat();
    // M3 12dp tonal surfaceContainer card
    g.setColour(pal.bgSurface);
    g.fillRoundedRectangle(b, 12.0f);
}

void TrimWaveformComponent::mouseDown(const juce::MouseEvent&) {}
void TrimWaveformComponent::mouseDrag(const juce::MouseEvent&) {}
void TrimWaveformComponent::mouseUp(const juce::MouseEvent&) { dragging_ = DragTarget::none; }

} // namespace mm::ui::trim
