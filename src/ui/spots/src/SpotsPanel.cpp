// src/ui/spots — SpotsPanel implementation.
#include "mm/ui/spots/SpotsPanel.h"
#include "mm/ui/palette/StudioLookAndFeel.h"

#include <cstdio>

namespace mm::ui::spots
{
namespace
{
juce::String fmtSpotTime(std::int64_t ms)
{
    const auto s = ms / 1000;
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%lld:%02lld.%lld",
                  static_cast<long long>(s / 60),
                  static_cast<long long>(s % 60),
                  static_cast<long long>((ms % 1000) / 100));
    return buf;
}
} // namespace

SpotsPanel::SpotsPanel()
{
    setComponentID("wf-spots-panel");

    headerLabel_.setText("Spot Markers", juce::dontSendNotification);
    headerLabel_.setFont(palette::studioFont(13.5f, true));
    addAndMakeVisible(headerLabel_);

    btnAddSpot_.setComponentID("wf-spots-add");
    btnAddSpot_.onClick = [] { shell::AppController::instance().handlePressSKey(); };
    addAndMakeVisible(btnAddSpot_);

    btnDeleteSpot_.setComponentID("wf-spots-delete");
    btnDeleteSpot_.onClick = [this]
    {
        if (selectedSpotId_ > 0)
        {
            shell::AppController::instance().deleteSpot(selectedSpotId_);
            selectedSpotId_ = 0;
        }
    };
    addAndMakeVisible(btnDeleteSpot_);

    listBox_.setComponentID("wf-spots-list");
    listBox_.setRowHeight(24);
    addAndMakeVisible(listBox_);

    noteEditor_.setComponentID("wf-spots-note-editor");
    noteEditor_.setMultiLine(false);
    noteEditor_.setTextToShowWhenEmpty("Attach note to selected spot (max 2000 chars)...", juce::Colours::grey);
    addAndMakeVisible(noteEditor_);

    btnSaveNote_.setComponentID("wf-spots-save-note");
    btnSaveNote_.onClick = [this]
    {
        if (selectedSpotId_ > 0)
            shell::AppController::instance().updateSpotNote(selectedSpotId_, noteEditor_.getText().toStdString());
    };
    addAndMakeVisible(btnSaveNote_);

    shell::AppController::instance().addListener(this);
    onAppStateChanged();
}

SpotsPanel::~SpotsPanel()
{
    shell::AppController::instance().removeListener(this);
}

void SpotsPanel::onAppStateChanged()
{
    const auto& ctrl = shell::AppController::instance();
    const auto& pal = ctrl.paletteTokens();

    headerLabel_.setColour(juce::Label::textColourId, pal.textPrimary);
    listBox_.setColour(juce::ListBox::backgroundColourId, pal.bgSurface);
    for (auto* b : { &btnAddSpot_, &btnDeleteSpot_, &btnSaveNote_ })
    {
        b->setColour(juce::TextButton::buttonColourId, pal.secondaryContainer);
        b->setColour(juce::TextButton::textColourOffId, pal.onSecondaryContainer);
    }

    currentSpots_ = ctrl.spotsForTrack(ctrl.selectedTrackId());
    bool stillPresent = false;
    for (const auto& sp : currentSpots_)
    {
        if (sp.id == selectedSpotId_)
        {
            stillPresent = true;
            noteEditor_.setText(sp.note, false);
            break;
        }
    }
    if (!stillPresent)
    {
        selectedSpotId_ = currentSpots_.empty() ? 0 : currentSpots_.front().id;
        noteEditor_.setText(currentSpots_.empty() ? "" : currentSpots_.front().note, false);
    }
    listBox_.updateContent();
    repaint();
}

void SpotsPanel::paint(juce::Graphics& g)
{
    const auto& pal = shell::AppController::instance().paletteTokens();
    const auto b = getLocalBounds().toFloat();
    // M3 12dp surfaceContainer card
    g.setColour(pal.bgSurface);
    g.fillRoundedRectangle(b, 12.0f);
}

void SpotsPanel::resized()
{
    auto r = getLocalBounds().reduced(8, 6);
    auto top = r.removeFromTop(26);
    headerLabel_.setBounds(top.removeFromLeft(110));
    btnDeleteSpot_.setBounds(top.removeFromRight(48));
    top.removeFromRight(4);
    btnAddSpot_.setBounds(top.removeFromRight(82));

    auto bot = r.removeFromBottom(26);
    btnSaveNote_.setBounds(bot.removeFromRight(76));
    bot.removeFromRight(6);
    noteEditor_.setBounds(bot);

    r.removeFromBottom(6);
    r.removeFromTop(4);
    listBox_.setBounds(r);
}

int SpotsPanel::getNumRows()
{
    return static_cast<int>(currentSpots_.size());
}

void SpotsPanel::paintListBoxItem(int rowNumber, juce::Graphics& g,
                                  int width, int height, bool rowIsSelected)
{
    if (rowNumber < 0 || rowNumber >= static_cast<int>(currentSpots_.size()))
        return;
    const auto& pal = shell::AppController::instance().paletteTokens();
    const auto& sp = currentSpots_[static_cast<std::size_t>(rowNumber)];

    g.fillAll(rowIsSelected || sp.id == selectedSpotId_ ? pal.bgRowSelected : pal.bgRow);
    g.setColour(sp.freqHz.has_value() ? pal.markerFrequency : pal.markerTimestamp);
    g.fillRect(0, 2, 4, height - 4);

    juce::String text = fmtSpotTime(sp.tMs);
    if (sp.freqHz.has_value())
        text += "  [" + juce::String(static_cast<int>(std::llround(*sp.freqHz))) + " Hz]";
    if (!sp.note.empty())
        text += " — " + juce::String(sp.note);

    g.setColour(pal.textPrimary);
    g.setFont(palette::studioFont(12.5f, false));
    g.drawFittedText(text, 8, 0, width - 12, height, juce::Justification::centredLeft, 1);
}

void SpotsPanel::listBoxItemClicked(int row, const juce::MouseEvent&)
{
    if (row < 0 || row >= static_cast<int>(currentSpots_.size()))
        return;
    const auto& sp = currentSpots_[static_cast<std::size_t>(row)];
    selectedSpotId_ = sp.id;
    noteEditor_.setText(sp.note, false);

    auto& ctrl = shell::AppController::instance();
    if (ctrl.player().currentTrackId() != sp.trackId)
        ctrl.playTrack(sp.trackId);
    ctrl.seekPlayback(static_cast<double>(sp.tMs) / 1000.0);
    listBox_.repaint();
}

} // namespace mm::ui::spots
