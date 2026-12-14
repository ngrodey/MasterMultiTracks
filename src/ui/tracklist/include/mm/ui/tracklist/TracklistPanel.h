// src/ui/tracklist — MM-T11/T13/T15b/T16/T18 virtualized sortable tracklist
// with loudness-tinted DJ-style waveforms, pair/exclusion badges, alert chips,
// clickable colored values (acknowledge/undo), mixed-folder prompt, and
// failed/skipped/missing summary footer.
#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include "mm/ui/shell/AppController.h"

namespace mm::ui::tracklist
{

class TracklistPanel : public juce::Component,
                       private juce::ListBoxModel,
                       private shell::AppController::Listener,
                       private juce::Timer
{
public:
    TracklistPanel();
    ~TracklistPanel() override;

    void paint(juce::Graphics& g) override;
    void resized() override;

    // ListBoxModel
    int getNumRows() override;
    void paintListBoxItem(int rowNumber, juce::Graphics& g, int width, int height, bool rowIsSelected) override;
    void listBoxItemClicked(int row, const juce::MouseEvent& e) override;
    void listBoxItemDoubleClicked(int row, const juce::MouseEvent& e) override;
    void selectedRowsChanged(int lastRowSelected) override;

private:
    void onAppStateChanged() override;
    void timerCallback() override;
    void showRowContextMenu(const albummodel::TrackView& tv);
    void showGenrePickerMenu(std::int64_t trackId);

    struct ColumnLayout
    {
        juce::Rectangle<int> name;
        juce::Rectangle<int> genre;
        juce::Rectangle<int> wave;
        juce::Rectangle<int> lufs;
        juce::Rectangle<int> gain;
        juce::Rectangle<int> genreDelta;
        juce::Rectangle<int> tp;
        juce::Rectangle<int> lra;
        juce::Rectangle<int> psr;
        juce::Rectangle<int> sub;
        juce::Rectangle<int> bass;
        juce::Rectangle<int> lowMid;
        juce::Rectangle<int> highMid;
        juce::Rectangle<int> high;
        juce::Rectangle<int> chips;
    };
    ColumnLayout computeColumns(int width, int height) const;

    // Mixed-folder inline modal banner (REQ-AM-04 / AC-AM-011/012)
    juce::Component mixedPromptBox_;
    juce::Label mixedPromptLabel_;
    juce::TextButton btnMixedAll_{ "Analyze all" };
    juce::TextButton btnMixedLossless_{ "Lossless only" };
    juce::TextButton btnMixedCancel_{ "Cancel" };

    // Sortable header buttons
    juce::Component headerBar_;
    juce::TextButton hdrName_{ "Track" };
    juce::TextButton hdrGenre_{ "Genre" };
    juce::TextButton hdrLufs_{ "LUFS" };
    juce::TextButton hdrGain_{ "Gain" };
    juce::TextButton hdrGenreDelta_{ "vs Gen" };
    juce::TextButton hdrTp_{ "TP" };
    juce::TextButton hdrLra_{ "LRA" };
    juce::TextButton hdrPsr_{ "PSR" };
    juce::TextButton hdrSub_{ "Sub" };
    juce::TextButton hdrBass_{ "Bass" };
    juce::TextButton hdrLowMid_{ "LMid" };
    juce::TextButton hdrHighMid_{ "HMid" };
    juce::TextButton hdrHigh_{ "High" };

    juce::ListBox listBox_{ "Tracklist", this };
    juce::Label footerLabel_;

    std::vector<std::size_t> visibleIndices_;
};

} // namespace mm::ui::tracklist
