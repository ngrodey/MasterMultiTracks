// src/ui/shell — TitleActionsPanel (titleActions PanelSlot):
// Analyze Folder/Files, Add Tracks, Refresh, Export/Copy Report, Album Avg +
// Custom Target inline editor, Spread, Exclusion A/B, Alert Filter Chips,
// Views column menu, 7-palette + Custom(Pro) picker, Dark/Light, Zoom.
#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include "mm/ui/shell/AppController.h"

namespace mm::ui::shell
{

class TitleBarPanel : public juce::Component, private AppController::Listener
{
public:
    TitleBarPanel();
    ~TitleBarPanel() override;

    void paint(juce::Graphics& g) override;
    void resized() override;
    void parentHierarchyChanged() override;

private:
    void onAppStateChanged() override;
    void syncFromState();
    void showViewsPopup();
    void showExportMenu();
    void showAddTracksMenu();
    void openFolderPicker();
    void openFilesPicker();
    void openAddTracksPicker();
    void openAddFolderPicker();
    void openExportHtmlDialog();
    void openExportZipDialog();

    juce::TextButton btnToggleSidebar_{ "Library >" };
    juce::TextButton btnAnalyzeFolder_{ "Analyze Folder" };
    juce::TextButton btnAnalyzeFiles_{ "Files" };
    juce::TextButton btnNewAlbum_{ "New Album" };
    juce::TextButton btnAddTracks_{ "+ Tracks" };
    juce::TextButton btnRefresh_{ "Refresh" };
    juce::TextButton btnExportMenu_{ "Export v" };
    juce::TextButton btnExportHtml_{ "Export HTML" };
    juce::TextButton btnExportZip_{ "Export ZIP" };
    juce::TextButton btnCopyReport_{ "Copy Report" };
    juce::TextButton btnCloudStatus_{ "Local" };

    juce::Rectangle<int> headerBarBounds_;
    juce::Rectangle<int> heroCardBounds_;

    // Album context + custom target inline editor
    juce::TextButton btnTargetDisplay_{ "Avg: -- LUFS" };
    juce::TextEditor targetEditor_;
    juce::TextButton btnTargetReset_{ "Reset" };
    juce::Label lblSpread_;
    juce::Label lblMixedChip_;
    juce::Label lblTargetError_;

    juce::TextButton btnAbExclude_{ "Excl: A" };
    juce::TextButton chipLoud_{ "Loud 0" };
    juce::TextButton chipQuiet_{ "Quiet 0" };
    juce::TextButton chipClip_{ "Clip 0" };

    // Viz controls
    juce::TextButton btnViews_{ "Views" };
    juce::ComboBox paletteBox_;
    juce::TextButton btnTheme_{ "Dark" };
    juce::TextButton btnZoomOut_{ "-" };
    juce::TextButton btnZoomReset_{ "100%" };
    juce::TextButton btnZoomIn_{ "+" };

    bool editingTarget_ = false;
    std::unique_ptr<juce::FileChooser> fileChooser_;
};

} // namespace mm::ui::shell
