// src/ui/compare — leftRail PanelSlot: Recent Albums (MM-T29b), Reference
// Tracks/Albums (MM-T19b), Alerts & Acknowledged panel (MM-T15b), and
// Run History + Two-Run Diff (MM-T30).
#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include "mm/ui/shell/AppController.h"

namespace mm::ui::compare
{

class CompareRailPanel : public juce::Component,
                         private shell::AppController::Listener
{
public:
    CompareRailPanel();
    ~CompareRailPanel() override;

    void paint(juce::Graphics& g) override;
    void resized() override;

private:
    enum class Tab { recents = 0, refs, genres, alerts, history, cloud };

    void onAppStateChanged() override;
    void setActiveTab(Tab t);
    void rebuildContent();
    void openRefPicker(bool directory);
    void showBulkGenreMenu();
    void openRelocatePicker(std::int64_t albumId);
    void openCloudFolderPicker();
    void openAlbumCloudFolderPicker();
    void commitAlbumCloudFromEditors();
    void openSharedAlbumImportPicker();
    void openLocalStoragePicker();
    void openRestoreFilePicker();

    Tab activeTab_ = Tab::recents;

    juce::ComboBox tabSelector_;
    juce::TextButton tabRecents_{ "Recents" };
    juce::TextButton tabRefs_{ "Refs" };
    juce::TextButton tabGenres_{ "Genres" };
    juce::TextButton tabAlerts_{ "Alerts" };
    juce::TextButton tabHistory_{ "History" };
    juce::TextButton tabCloud_{ "Cloud" };

    // References toolbar
    juce::TextButton btnLoadRefFile_{ "+ File" };
    juce::TextButton btnLoadRefFolder_{ "+ Folder" };
    juce::ComboBox refModeBox_;

    // Genres toolbar & comparison controls
    juce::ComboBox genreBasisBox_;
    juce::TextButton btnBulkGenre_{ "Assign Genre..." };
    juce::TextButton btnClearGenreFilter_{ "Clear Filter" };

    // History diff selectors
    juce::ComboBox runABox_;
    juce::ComboBox runBBox_;

    // Per-album cloud/storage location override
    juce::ToggleButton chkAlbumCustomCloud_{ "Custom Location for This Album" };
    juce::ComboBox albumProviderBox_;
    juce::TextButton btnAlbumCloudDetect_{ "Auto-Detect" };
    juce::TextButton btnAlbumCloudBrowse_{ "Browse..." };
    juce::TextEditor albumSubfolderEditor_;
    juce::TextButton btnAlbumCloudSave_{ "Save" };
    juce::TextButton btnAlbumCloudReset_{ "Use Default" };

    // Cloud, Local Documents Storage & Album Backup controls
    juce::ToggleButton chkCloudEnabled_{ "Enable Cloud Sync" };
    juce::ComboBox cloudProviderBox_;
    juce::TextButton btnCloudDetect_{ "Auto-Detect" };
    juce::TextButton btnCloudBrowse_{ "Cloud Folder..." };
    juce::TextButton btnCloudSync_{ "Sync Album + DB" };
    juce::TextButton btnCloudImport_{ "Import Shared..." };
    juce::TextButton btnLocalBrowse_{ "Change Dir..." };
    juce::TextButton btnLocalReset_{ "Documents" };
    juce::TextButton btnBackupAlbum_{ "Backup Album" };
    juce::TextButton btnRestoreAlbum_{ "Restore File..." };

    juce::Viewport viewport_;
    juce::Component listContainer_;
    std::vector<std::unique_ptr<juce::Component>> dynamicWidgets_;
    std::unique_ptr<juce::FileChooser> fileChooser_;
};

} // namespace mm::ui::compare
