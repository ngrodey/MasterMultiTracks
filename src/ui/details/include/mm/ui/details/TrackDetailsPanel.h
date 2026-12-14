// src/ui/details — MM-T14 Track Details pane + MM-T27b Suggestions + Release
// Tagging, Artwork Upload/Preview & Album Builder Controls in detailsSide slot.
#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include "mm/ui/shell/AppController.h"
#include "mm/ui/spots/SpotsPanel.h"
#include "mm/ui/trim/TrimWaveformComponent.h"

namespace mm::ui::details
{

class ArtworkPreviewComponent : public juce::Component
{
public:
    ArtworkPreviewComponent();
    void setArtworkPath(const std::string& utf8Path, const std::string& fallbackLabel = {});
    void paint(juce::Graphics& g) override;

private:
    std::string artworkPath_;
    std::string fallbackLabel_;
    juce::Image cachedImage_;
};

class TrackDetailsPanel : public juce::Component,
                          private shell::AppController::Listener
{
public:
    TrackDetailsPanel();
    ~TrackDetailsPanel() override;

    void paint(juce::Graphics& g) override;
    void resized() override;

private:
    enum class DetailsTab { analysis = 0, releaseTags };

    void onAppStateChanged() override;
    void setActiveTab(DetailsTab tab);
    void rebuildSuggestionsUi();
    void loadTagFieldsFromController();
    void commitTagsFromUi();
    void openArtworkPicker(bool forAlbum);
    void openZipExportPicker();

    DetailsTab activeTab_ = DetailsTab::analysis;

    juce::Label lblTitle_;
    juce::Label lblMeta_;
    juce::ComboBox genreQuickBox_;
    juce::TextButton btnExclude_{ "Exclude" };
    juce::TextButton btnPairToggle_{ "View MP3" };
    juce::Label lblPairDiff_;

    // M3 segmented view switch: Analysis | Release & Tags
    juce::TextButton tabAnalysis_{ "Analysis" };
    juce::TextButton tabRelease_{ "Release & Tags" };

    // Analysis view widgets (scrollable viewport for spacious Mix Suggestions & Spots)
    class AnalysisContainer;
    juce::Viewport analysisViewport_;
    std::unique_ptr<AnalysisContainer> analysisContainer_;
    trim::TrimWaveformComponent trimWave_;
    juce::Label lblStats_;
    juce::Label lblSugHeader_;
    juce::TextButton btnToggleDismissed_{ "Dismissed (0)" };
    juce::Component sugContainer_;
    std::vector<std::unique_ptr<juce::Label>> sugLabels_;
    std::vector<std::unique_ptr<juce::TextButton>> sugButtons_;
    bool showDismissedSuggestions_ = false;
    spots::SpotsPanel spotsPanel_;
    bool showingSecondaryPair_ = false;

    // Release & Tags view widgets (scrollable card panel)
    juce::Viewport releaseViewport_;
    juce::Component releaseContainer_;
    ArtworkPreviewComponent artworkPreview_;
    juce::TextButton btnUploadTrackArt_{ "Track Art" };
    juce::TextButton btnUploadAlbumArt_{ "Album Cover" };
    juce::TextButton btnClearArt_{ "Clear" };

    juce::Label lblTagTitle_, lblTagArtist_, lblTagAlbum_, lblTagAlbumArtist_;
    juce::Label lblTagTrackNum_, lblTagYear_, lblTagGenre_, lblTagIsrc_, lblTagComment_;
    juce::TextEditor edTitle_, edArtist_, edAlbum_, edAlbumArtist_;
    juce::TextEditor edTrackNum_, edYear_, edGenre_, edIsrc_, edComment_;
    juce::ToggleButton btnExplicit_{ "Explicit Content" };

    juce::TextButton btnSaveTags_{ "Save Tags" };
    juce::TextButton btnApplyAlbumTags_{ "Apply to All" };
    juce::TextButton btnMoveUp_{ "Up" };
    juce::TextButton btnMoveDown_{ "Down" };
    juce::TextButton btnRemoveTrack_{ "Remove" };
    juce::TextButton btnExportAlbumZip_{ "Export ZIP" };

    std::int64_t loadedTagTrackId_ = -1;
    std::int64_t loadedTagAlbumId_ = -1;
    std::unique_ptr<juce::FileChooser> fileChooser_;
};

} // namespace mm::ui::details
