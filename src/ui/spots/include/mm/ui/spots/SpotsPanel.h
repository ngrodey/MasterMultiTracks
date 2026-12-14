// src/ui/spots — MM-T26 Spot Markers panel (timestamp & frequency markers,
// jump-to-playhead on click, inline 2000-char note editing, delete).
#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include "mm/ui/shell/AppController.h"

namespace mm::ui::spots
{

class SpotsPanel : public juce::Component,
                   private juce::ListBoxModel,
                   private shell::AppController::Listener
{
public:
    SpotsPanel();
    ~SpotsPanel() override;

    void paint(juce::Graphics& g) override;
    void resized() override;

    int getNumRows() override;
    void paintListBoxItem(int rowNumber, juce::Graphics& g, int width, int height, bool rowIsSelected) override;
    void listBoxItemClicked(int row, const juce::MouseEvent& e) override;

private:
    void onAppStateChanged() override;

    juce::Label headerLabel_;
    juce::TextButton btnAddSpot_{ "+ Mark (S)" };
    juce::TextButton btnDeleteSpot_{ "Del" };
    juce::ListBox listBox_{ "Spots", this };
    juce::TextEditor noteEditor_;
    juce::TextButton btnSaveNote_{ "Save Note" };

    std::vector<store::SpotRow> currentSpots_;
    std::int64_t selectedSpotId_ = 0;
};

} // namespace mm::ui::spots
