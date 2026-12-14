// src/ui/details — TrackDetailsPanel implementation + Release Tagging & Artwork.
#include "mm/ui/details/TrackDetailsPanel.h"

#include "mm/app/PanelSlot.h"
#include "mm/app/RegisterFeature.h"
#include "mm/ui/palette/StudioLookAndFeel.h"

#include <cstdio>
#include <sstream>

namespace mm::ui::details
{
namespace
{
std::string fmtNum(double v, int prec = 2)
{
    char buf[48];
    std::snprintf(buf, sizeof(buf), "%.*f", prec, v);
    return buf;
}

std::string fmtSigned(double v, int prec = 2)
{
    char buf[48];
    std::snprintf(buf, sizeof(buf), "%+.*f", prec, v);
    return buf;
}
} // namespace

// ============================================================================
// ArtworkPreviewComponent
// ============================================================================
ArtworkPreviewComponent::ArtworkPreviewComponent()
{
    setComponentID("wf-artwork-preview");
}

void ArtworkPreviewComponent::setArtworkPath(const std::string& utf8Path, const std::string& fallbackLabel)
{
    fallbackLabel_ = fallbackLabel;
    if (artworkPath_ == utf8Path)
    {
        repaint();
        return;
    }
    artworkPath_ = utf8Path;
    cachedImage_ = {};
    if (!artworkPath_.empty())
    {
        const juce::File f(juce::String::fromUTF8(artworkPath_.c_str()));
        if (f.existsAsFile())
            cachedImage_ = juce::ImageFileFormat::loadFrom(f);
    }
    repaint();
}

void ArtworkPreviewComponent::paint(juce::Graphics& g)
{
    const auto& pal = shell::AppController::instance().paletteTokens();
    const auto b = getLocalBounds().toFloat();
    g.setColour(pal.bgWindow);
    g.fillRoundedRectangle(b, 12.0f);

    if (cachedImage_.isValid())
    {
        juce::Graphics::ScopedSaveState clipState(g);
        juce::Path p;
        p.addRoundedRectangle(b.reduced(1.0f), 11.0f);
        g.reduceClipRegion(p);
        g.drawImageWithin(cachedImage_, 0, 0, getWidth(), getHeight(),
                          juce::RectanglePlacement::centred | juce::RectanglePlacement::fillDestination);
    }
    else
    {
        g.setColour(pal.textMuted);
        g.setFont(palette::studioFont(11.0f, true));
        g.drawFittedText(fallbackLabel_.empty() ? "No Artwork" : fallbackLabel_,
                         getLocalBounds().reduced(6), juce::Justification::centred, 2);
    }

    g.setColour(pal.borderSubtle);
    g.drawRoundedRectangle(b.reduced(0.5f), 12.0f, 1.0f);
}

// ============================================================================
// TrackDetailsPanel::AnalysisContainer — scrollable Analysis surface + sub-cards
// ============================================================================
class TrackDetailsPanel::AnalysisContainer : public juce::Component
{
public:
    explicit AnalysisContainer(TrackDetailsPanel& owner) : owner_(owner) {}

    void paint(juce::Graphics& g) override
    {
        const auto& pal = shell::AppController::instance().paletteTokens();

        if (!owner_.lblStats_.getBounds().isEmpty())
        {
            const auto card = owner_.lblStats_.getBounds().toFloat().expanded(6.0f, 4.0f);
            g.setColour(pal.bgElevated);
            g.fillRoundedRectangle(card, 10.0f);
            g.setColour(pal.spectrumAlbumMean.withAlpha(0.38f));
            g.drawRoundedRectangle(card, 10.0f, 1.0f);
        }

        if (!owner_.sugContainer_.getBounds().isEmpty())
        {
            const auto card = owner_.sugContainer_.getBounds().toFloat().expanded(6.0f, 4.0f);
            g.setColour(pal.waveClip.withAlpha(0.08f).overlaidWith(pal.bgWindow.withAlpha(0.85f)));
            g.fillRoundedRectangle(card, 10.0f);
            g.setColour(pal.waveClip.withAlpha(0.35f));
            g.drawRoundedRectangle(card, 10.0f, 1.0f);
        }
    }

private:
    TrackDetailsPanel& owner_;
};

// ============================================================================
// TrackDetailsPanel
// ============================================================================
TrackDetailsPanel::TrackDetailsPanel()
{
    setComponentID("ui-details-panel");

    lblTitle_.setComponentID("vz-details-title");
    lblTitle_.setFont(palette::studioFont(16.0f, true));
    addAndMakeVisible(lblTitle_);

    lblMeta_.setComponentID("vz-details-meta");
    lblMeta_.setFont(palette::studioFont(12.2f, false));
    addAndMakeVisible(lblMeta_);

    genreQuickBox_.setComponentID("wf-details-genre-picker");
    genreQuickBox_.setEditableText(true);
    genreQuickBox_.setTextWhenNothingSelected("Assign genre...");
    int gItem = 1;
    for (const auto& gb : albummodel::stockGenreBenchmarks())
        genreQuickBox_.addItem(gb.name, gItem++);
    genreQuickBox_.onChange = [this]
    {
        auto& ctrl = shell::AppController::instance();
        if (ctrl.selectedTrackId() <= 0)
            return;
        const int sel = genreQuickBox_.getSelectedId();
        const auto& stockG = albummodel::stockGenreBenchmarks();
        std::string gText;
        if (sel >= 1 && sel <= static_cast<int>(stockG.size()))
            gText = stockG[static_cast<std::size_t>(sel - 1)].name;
        else
            gText = genreQuickBox_.getText().trim().toStdString();
        const auto* curTv = ctrl.selectedTrack();
        if (curTv != nullptr && curTv->genre == gText)
            return;
        ctrl.setTrackGenre(ctrl.selectedTrackId(), gText);
    };
    addAndMakeVisible(genreQuickBox_);

    btnExclude_.setComponentID("cc-btn-exclude-track");
    btnExclude_.onClick = []
    {
        auto& ctrl = shell::AppController::instance();
        if (ctrl.selectedTrackId() > 0)
            ctrl.toggleTrackExcluded(ctrl.selectedTrackId());
    };
    addAndMakeVisible(btnExclude_);

    btnPairToggle_.setComponentID("am-btn-pair-toggle");
    btnPairToggle_.onClick = [this]
    {
        showingSecondaryPair_ = !showingSecondaryPair_;
        onAppStateChanged();
    };
    addChildComponent(btnPairToggle_);

    lblPairDiff_.setComponentID("am-pair-diff");
    lblPairDiff_.setFont(palette::studioFont(12.2f, false));
    addChildComponent(lblPairDiff_);

    tabAnalysis_.setComponentID("vz-details-tab-analysis");
    tabAnalysis_.onClick = [this] { setActiveTab(DetailsTab::analysis); };
    addAndMakeVisible(tabAnalysis_);

    tabRelease_.setComponentID("wf-details-tab-release");
    tabRelease_.onClick = [this] { setActiveTab(DetailsTab::releaseTags); };
    addAndMakeVisible(tabRelease_);

    // Analysis widgets inside scrollable viewport so Mix Suggestions & Spots have generous space
    analysisContainer_ = std::make_unique<AnalysisContainer>(*this);
    analysisContainer_->setComponentID("vz-analysis-scroll-content");
    analysisViewport_.setComponentID("vz-analysis-viewport");
    analysisViewport_.setViewedComponent(analysisContainer_.get(), false);
    analysisViewport_.setScrollBarsShown(true, false, true, false);
    analysisViewport_.setSingleStepSizes(16, 28);
    addAndMakeVisible(analysisViewport_);

    analysisContainer_->addAndMakeVisible(trimWave_);

    lblStats_.setComponentID("vz-details-stats");
    lblStats_.setFont(palette::studioMonoFont(12.2f, false));
    lblStats_.setJustificationType(juce::Justification::topLeft);
    analysisContainer_->addAndMakeVisible(lblStats_);

    lblSugHeader_.setText("Mix Suggestions & Track Tips", juce::dontSendNotification);
    lblSugHeader_.setFont(palette::studioFont(13.5f, true));
    analysisContainer_->addAndMakeVisible(lblSugHeader_);

    btnToggleDismissed_.setComponentID("wf-suggestions-toggle-dismissed");
    btnToggleDismissed_.onClick = [this]
    {
        showDismissedSuggestions_ = !showDismissedSuggestions_;
        rebuildSuggestionsUi();
        resized();
    };
    analysisContainer_->addAndMakeVisible(btnToggleDismissed_);

    sugContainer_.setComponentID("wf-suggestions-panel");
    analysisContainer_->addAndMakeVisible(sugContainer_);

    analysisContainer_->addAndMakeVisible(spotsPanel_);

    // Release & Tags widgets (kept mounted inside viewport; hidden when Analysis tab is active)
    releaseContainer_.setComponentID("wf-release-tags-panel");
    releaseViewport_.setViewedComponent(&releaseContainer_, false);
    releaseViewport_.setScrollBarsShown(true, false, true, false);
    releaseViewport_.setSingleStepSizes(16, 28);
    addChildComponent(releaseViewport_);

    releaseContainer_.addAndMakeVisible(artworkPreview_);

    auto wireRelBtn = [this](juce::TextButton& b, const char* cid, std::function<void()> cb)
    {
        b.setComponentID(cid);
        b.onClick = std::move(cb);
        releaseContainer_.addAndMakeVisible(b);
    };
    wireRelBtn(btnUploadTrackArt_, "wf-btn-upload-track-art", [this] { openArtworkPicker(false); });
    wireRelBtn(btnUploadAlbumArt_, "wf-btn-upload-album-art", [this] { openArtworkPicker(true); });
    wireRelBtn(btnClearArt_,       "wf-btn-clear-art", [this]
    {
        auto& ctrl = shell::AppController::instance();
        if (ctrl.selectedTrackId() > 0)
            ctrl.clearTrackArtwork(ctrl.selectedTrackId());
        else
            ctrl.clearAlbumArtwork();
    });

    auto setupField = [this](juce::Label& lbl, const char* name, juce::TextEditor& ed, const char* cid)
    {
        lbl.setText(name, juce::dontSendNotification);
        lbl.setFont(palette::studioFont(11.0f, true));
        lbl.setJustificationType(juce::Justification::centredLeft);
        releaseContainer_.addAndMakeVisible(lbl);

        ed.setComponentID(cid);
        ed.setMultiLine(false);
        ed.setReturnKeyStartsNewLine(false);
        ed.setFont(palette::studioFont(12.0f, false));
        ed.onReturnKey = [this] { commitTagsFromUi(); };
        releaseContainer_.addAndMakeVisible(ed);
    };

    setupField(lblTagTitle_,       "Title",        edTitle_,       "wf-tag-title");
    setupField(lblTagArtist_,      "Artist",       edArtist_,      "wf-tag-artist");
    setupField(lblTagAlbum_,       "Album",        edAlbum_,       "wf-tag-album");
    setupField(lblTagAlbumArtist_, "Album Artist", edAlbumArtist_, "wf-tag-album-artist");
    setupField(lblTagTrackNum_,    "Track #",      edTrackNum_,    "wf-tag-track-num");
    setupField(lblTagYear_,        "Year",         edYear_,        "wf-tag-year");
    setupField(lblTagGenre_,       "Genre",        edGenre_,       "wf-tag-genre");
    setupField(lblTagIsrc_,        "ISRC",         edIsrc_,        "wf-tag-isrc");
    setupField(lblTagComment_,     "Comment",      edComment_,     "wf-tag-comment");

    btnExplicit_.setComponentID("wf-tag-explicit");
    releaseContainer_.addAndMakeVisible(btnExplicit_);

    wireRelBtn(btnSaveTags_,       "wf-btn-save-tags",        [this] { commitTagsFromUi(); });
    wireRelBtn(btnApplyAlbumTags_, "wf-btn-apply-album-tags", [this]
    {
        commitTagsFromUi();
        shell::AppController::instance().applyAlbumMetaToAllTracks();
    });
    wireRelBtn(btnMoveUp_,         "wf-btn-track-up",         []
    {
        auto& ctrl = shell::AppController::instance();
        if (ctrl.selectedTrackId() > 0)
            ctrl.moveTrackOrder(ctrl.selectedTrackId(), -1);
    });
    wireRelBtn(btnMoveDown_,       "wf-btn-track-down",       []
    {
        auto& ctrl = shell::AppController::instance();
        if (ctrl.selectedTrackId() > 0)
            ctrl.moveTrackOrder(ctrl.selectedTrackId(), +1);
    });
    wireRelBtn(btnRemoveTrack_,    "wf-btn-track-remove",     []
    {
        auto& ctrl = shell::AppController::instance();
        if (ctrl.selectedTrackId() > 0)
            ctrl.removeTrackFromAlbum(ctrl.selectedTrackId());
    });
    wireRelBtn(btnExportAlbumZip_, "wf-btn-release-zip",      [this] { openZipExportPicker(); });

    shell::AppController::instance().addListener(this);
    onAppStateChanged();
}

TrackDetailsPanel::~TrackDetailsPanel()
{
    shell::AppController::instance().removeListener(this);
}

void TrackDetailsPanel::setActiveTab(DetailsTab tab)
{
    activeTab_ = tab;
    onAppStateChanged();
}

void TrackDetailsPanel::onAppStateChanged()
{
    const auto& ctrl = shell::AppController::instance();
    const auto& pal = ctrl.paletteTokens();
    const auto& vc = ctrl.visibleColumns();
    const auto* tv = ctrl.selectedTrack();

    lblTitle_.setColour(juce::Label::textColourId, pal.textPrimary);
    lblMeta_.setColour(juce::Label::textColourId, pal.textMuted);
    lblStats_.setColour(juce::Label::textColourId, pal.textPrimary);
    lblSugHeader_.setColour(juce::Label::textColourId, pal.textPrimary);
    lblPairDiff_.setColour(juce::Label::textColourId, pal.waveHot);

    for (auto* l : { &lblTagTitle_, &lblTagArtist_, &lblTagAlbum_, &lblTagAlbumArtist_,
                     &lblTagTrackNum_, &lblTagYear_, &lblTagGenre_, &lblTagIsrc_, &lblTagComment_ })
        l->setColour(juce::Label::textColourId, pal.textMuted);

    auto styleTabBtn = [&](juce::TextButton& b, bool active)
    {
        b.setColour(juce::TextButton::buttonColourId, active ? pal.primaryContainer : pal.bgSurface);
        b.setColour(juce::TextButton::textColourOffId, active ? pal.onPrimaryContainer : pal.textMuted);
    };
    styleTabBtn(tabAnalysis_, activeTab_ == DetailsTab::analysis);
    styleTabBtn(tabRelease_,  activeTab_ == DetailsTab::releaseTags);

    const bool showAnalysis = (activeTab_ == DetailsTab::analysis);
    analysisViewport_.setVisible(showAnalysis);
    releaseViewport_.setVisible(!showAnalysis);

    for (auto* b : { &btnExclude_, &btnPairToggle_, &btnToggleDismissed_,
                     &btnUploadTrackArt_, &btnUploadAlbumArt_, &btnClearArt_,
                     &btnApplyAlbumTags_, &btnMoveUp_, &btnMoveDown_ })
    {
        b->setColour(juce::TextButton::buttonColourId, pal.bgElevated);
        b->setColour(juce::TextButton::textColourOffId, pal.textPrimary);
    }
    btnSaveTags_.setColour(juce::TextButton::buttonColourId, pal.accent);
    btnSaveTags_.setColour(juce::TextButton::textColourOffId, pal.onAccent);
    btnExportAlbumZip_.setColour(juce::TextButton::buttonColourId, pal.primaryContainer);
    btnExportAlbumZip_.setColour(juce::TextButton::textColourOffId, pal.onPrimaryContainer);
    btnRemoveTrack_.setColour(juce::TextButton::buttonColourId, pal.waveClip.withAlpha(0.18f));
    btnRemoveTrack_.setColour(juce::TextButton::textColourOffId, pal.waveClip);

    if (tv == nullptr)
    {
        lblTitle_.setText(ctrl.hasOpenAlbum() ? ctrl.snapshot().name : "No Track Selected",
                          juce::dontSendNotification);
        lblMeta_.setText(ctrl.hasOpenAlbum()
                             ? "Drop audio files or click + Tracks to add songs to this album."
                             : "Select a track to inspect stats, trim, tags, and spots.",
                         juce::dontSendNotification);
        lblStats_.setText("", juce::dontSendNotification);
        btnPairToggle_.setVisible(false);
        lblPairDiff_.setVisible(false);
        genreQuickBox_.setEnabled(false);
        if (!genreQuickBox_.hasKeyboardFocus(true))
            genreQuickBox_.setText("", juce::dontSendNotification);
    }
    else
    {
        lblTitle_.setText(tv->displayName, juce::dontSendNotification);
        char metaBuf[128];
        std::snprintf(metaBuf, sizeof(metaBuf), "%s | %d Hz | %d ch | %.1f s%s",
                      tv->primaryFormat.c_str(), tv->active.sampleRate, tv->active.channels,
                      tv->active.durationSeconds, tv->isTrimActive() ? " [TRIMMED]" : "");
        lblMeta_.setText(metaBuf, juce::dontSendNotification);
        genreQuickBox_.setEnabled(true);
        if (!genreQuickBox_.hasKeyboardFocus(true))
            genreQuickBox_.setText(juce::String::fromUTF8(tv->genre.c_str()), juce::dontSendNotification);

        btnExclude_.setButtonText(tv->excluded ? "Excluded" : "Exclude");
        btnExclude_.setColour(juce::TextButton::buttonColourId,
                              tv->excluded ? pal.waveHot.withAlpha(0.26f) : pal.bgElevated);
        btnExclude_.setColour(juce::TextButton::textColourOffId,
                              tv->excluded ? pal.waveHot : pal.textPrimary);

        const bool hasSec = tv->hasPair && tv->hasSecondaryMetrics;
        btnPairToggle_.setVisible(hasSec && showAnalysis);
        lblPairDiff_.setVisible(hasSec && showAnalysis);
        if (hasSec)
        {
            btnPairToggle_.setButtonText(showingSecondaryPair_ ? "View Primary" : "View Secondary");
            const double dLufs = tv->secondary.integratedLufs - tv->full.integratedLufs;
            const double dTp = tv->secondary.truePeakDbtp - tv->full.truePeakDbtp;
            lblPairDiff_.setText("Pair (" + juce::String(tv->secondaryFormat).toUpperCase()
                                     + " vs primary): " + fmtSigned(dLufs) + " LU, " + fmtSigned(dTp) + " dBTP",
                                 juce::dontSendNotification);
        }
        else
        {
            showingSecondaryPair_ = false;
        }

        const auto& m = (hasSec && showingSecondaryPair_) ? tv->secondary : tv->active;
        std::ostringstream st;
        if (vc.lufs)     st << "Integrated: " << fmtNum(m.integratedLufs) << " LUFS   ";
        if (vc.gain)     st << "Gain vs Target: " << fmtSigned(tv->gainOffsetLu) << " LU\n";
        else if (vc.lufs) st << "\n";
        if (vc.truePeak) st << "True Peak: " << fmtNum(m.truePeakDbtp) << " dBTP   ";
        if (vc.lra)      st << "LRA: " << fmtNum(m.lraLu, 1) << " LU   ";
        if (vc.psr)      st << "PSR: " << fmtNum(m.psrDb, 1) << " LU";
        if (vc.truePeak || vc.lra || vc.psr) st << "\n";

        std::ostringstream bands;
        if (vc.sub)     bands << "Sub: " << fmtNum(m.bandsDb[0], 1) << " (" << fmtSigned(tv->bandDeltasDb[0], 1) << ")  ";
        if (vc.bass)    bands << "Bass: " << fmtNum(m.bandsDb[1], 1) << " (" << fmtSigned(tv->bandDeltasDb[1], 1) << ")\n";
        if (vc.lowMid)  bands << "LMid: " << fmtNum(m.bandsDb[2], 1) << "  ";
        if (vc.highMid) bands << "HMid: " << fmtNum(m.bandsDb[3], 1) << "  ";
        if (vc.high)    bands << "High: " << fmtNum(m.bandsDb[4], 1);
        st << bands.str();

        if (tv->hasGenreComparison)
        {
            st << "\nGenre (" << tv->genre << "): "
               << (tv->genreAvgFromBenchmark ? "Ref " : "Avg ")
               << fmtNum(tv->genreAvgLufs) << " LUFS (" << fmtSigned(tv->genreDeltaLu) << " LU";
            if (!tv->genreAvgFromBenchmark && tv->genrePeerCount > 0)
                st << ", " << tv->genrePeerCount << " trk";
            st << ")";
            if (!tv->genreAvgFromBenchmark && tv->hasGenreRef)
                st << " | Ref " << fmtNum(tv->genreRefLufs, 1) << " (" << fmtSigned(tv->genreRefDeltaLu, 1) << ")";
        }
        else if (!tv->genre.empty())
        {
            st << "\nGenre: " << tv->genre << " (awaiting measurement)";
        }

        lblStats_.setText(st.str(), juce::dontSendNotification);
    }

    loadTagFieldsFromController();
    rebuildSuggestionsUi();
    resized();
    repaint();
}

void TrackDetailsPanel::loadTagFieldsFromController()
{
    const auto& ctrl = shell::AppController::instance();
    const auto albMeta = ctrl.albumReleaseMeta();
    const auto* tv = ctrl.selectedTrack();
    const std::int64_t curTid = tv != nullptr ? tv->trackId : 0;
    const std::int64_t curAid = ctrl.snapshot().albumId;

    const auto tags = curTid > 0 ? ctrl.trackTags(curTid) : release::TrackReleaseTags{};
    const std::string effArt = !tags.artworkPath.empty() ? tags.artworkPath : albMeta.coverArtPath;
    artworkPreview_.setArtworkPath(effArt, ctrl.hasOpenAlbum() ? "Drop / Upload\nCover Art" : "No Album");

    // Refresh editors whenever track or album changes (without clobbering mid-typing)
    if (curTid != loadedTagTrackId_ || curAid != loadedTagAlbumId_)
    {
        loadedTagTrackId_ = curTid;
        loadedTagAlbumId_ = curAid;

        edTitle_.setText(tags.title, false);
        edArtist_.setText(!tags.artist.empty() ? tags.artist : albMeta.artist, false);
        edAlbum_.setText(!tags.album.empty() ? tags.album : albMeta.title, false);
        edAlbumArtist_.setText(!tags.albumArtist.empty() ? tags.albumArtist : albMeta.artist, false);
        edTrackNum_.setText(tags.trackNumber > 0 ? juce::String(tags.trackNumber) : juce::String{}, false);
        edYear_.setText(!tags.year.empty() ? tags.year : albMeta.year, false);
        edGenre_.setText(!tags.genre.empty() ? tags.genre : albMeta.genre, false);
        edIsrc_.setText(tags.isrc, false);
        edComment_.setText(tags.comment, false);
        btnExplicit_.setToggleState(tags.explicitContent, juce::dontSendNotification);
    }
    else if (!edGenre_.hasKeyboardFocus(true))
    {
        const std::string desiredGenre = !tags.genre.empty() ? tags.genre : albMeta.genre;
        if (edGenre_.getText().toStdString() != desiredGenre)
            edGenre_.setText(juce::String::fromUTF8(desiredGenre.c_str()), false);
    }
}

void TrackDetailsPanel::commitTagsFromUi()
{
    auto& ctrl = shell::AppController::instance();
    if (!ctrl.hasOpenAlbum())
        return;

    // Save album-level metadata first
    auto albMeta = ctrl.albumReleaseMeta();
    if (!edAlbum_.getText().isEmpty())
        albMeta.title = edAlbum_.getText().toStdString();
    albMeta.artist = edAlbumArtist_.getText().isEmpty()
                         ? edArtist_.getText().toStdString()
                         : edAlbumArtist_.getText().toStdString();
    albMeta.year = edYear_.getText().toStdString();
    albMeta.genre = edGenre_.getText().toStdString();
    ctrl.saveAlbumReleaseMeta(albMeta);

    if (const auto* tv = ctrl.selectedTrack())
    {
        auto tags = ctrl.trackTags(tv->trackId);
        tags.trackId = tv->trackId;
        tags.title = edTitle_.getText().isEmpty() ? tv->displayName : edTitle_.getText().toStdString();
        tags.artist = edArtist_.getText().toStdString();
        tags.album = edAlbum_.getText().toStdString();
        tags.albumArtist = edAlbumArtist_.getText().toStdString();
        tags.trackNumber = std::max(0, edTrackNum_.getText().getIntValue());
        tags.year = edYear_.getText().toStdString();
        tags.genre = edGenre_.getText().toStdString();
        tags.isrc = edIsrc_.getText().toStdString();
        tags.comment = edComment_.getText().toStdString();
        tags.explicitContent = btnExplicit_.getToggleState();
        loadedTagTrackId_ = -1; // allow reload of updated values
        ctrl.saveTrackTags(tags);
    }
}

void TrackDetailsPanel::openArtworkPicker(bool forAlbum)
{
    auto& ctrl = shell::AppController::instance();
    if (!ctrl.hasOpenAlbum())
        return;
    const std::int64_t tid = ctrl.selectedTrackId();
    fileChooser_ = std::make_unique<juce::FileChooser>(
        forAlbum ? "Select Album Cover Image" : "Select Track Artwork Image",
        juce::File{}, "*.png;*.jpg;*.jpeg;*.bmp;*.gif");
    fileChooser_->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                              [forAlbum, tid](const juce::FileChooser& fc)
    {
        const auto f = fc.getResult();
        if (!f.existsAsFile())
            return;
        auto& c = shell::AppController::instance();
        if (forAlbum || tid <= 0)
            c.uploadAlbumArtwork(f.getFullPathName().toStdString());
        else
            c.uploadTrackArtwork(tid, f.getFullPathName().toStdString());
    });
}

void TrackDetailsPanel::openZipExportPicker()
{
    auto& ctrl = shell::AppController::instance();
    if (!ctrl.hasOpenAlbum())
        return;
    const juce::String defName = juce::String::fromUTF8(ctrl.snapshot().name.c_str()) + "_Release.zip";
    const juce::File startDir(juce::String::fromUTF8(ctrl.effectiveStorageRoot().c_str()));
    fileChooser_ = std::make_unique<juce::FileChooser>("Export Release Album ZIP",
                                                       startDir.getChildFile(defName), "*.zip");
    fileChooser_->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles,
                              [](const juce::FileChooser& fc)
    {
        auto f = fc.getResult();
        if (f != juce::File{})
        {
            if (!f.hasFileExtension(".zip"))
                f = f.withFileExtension(".zip");
            shell::AppController::instance().exportCurrentAlbumZip(f.getFullPathName().toStdString());
        }
    });
}

void TrackDetailsPanel::rebuildSuggestionsUi()
{
    sugLabels_.clear();
    sugButtons_.clear();
    sugContainer_.removeAllChildren();

    const auto& ctrl = shell::AppController::instance();
    const auto& pal = ctrl.paletteTokens();
    const auto sugs = ctrl.suggestionsForTrack(ctrl.selectedTrackId());

    int dismissedCount = 0;
    for (const auto& sg : sugs)
        if (sg.dismissed)
            ++dismissedCount;
    btnToggleDismissed_.setButtonText(showDismissedSuggestions_
                                          ? "Hide Dismissed"
                                          : ("Dismissed (" + juce::String(dismissedCount) + ")"));

    int row = 0;
    for (const auto& sg : sugs)
    {
        if (sg.dismissed != showDismissedSuggestions_)
            continue;
        auto lbl = std::make_unique<juce::Label>();
        lbl->setText(sg.body, juce::dontSendNotification);
        lbl->setFont(palette::studioFont(12.2f, false));
        lbl->setJustificationType(juce::Justification::centredLeft);
        lbl->setMinimumHorizontalScale(1.0f);
        lbl->setColour(juce::Label::textColourId, sg.dismissed ? pal.textMuted : pal.textPrimary);
        lbl->setComponentID("wf-sug-item-" + juce::String(sg.ruleKind));
        sugContainer_.addAndMakeVisible(*lbl);

        auto btn = std::make_unique<juce::TextButton>(sg.dismissed ? "Restore" : "Dismiss");
        btn->setComponentID(juce::String(sg.dismissed ? "wf-sug-restore-" : "wf-sug-dismiss-") + sg.ruleKind);
        btn->setColour(juce::TextButton::buttonColourId, pal.bgRow);
        btn->setColour(juce::TextButton::textColourOffId, pal.textPrimary);
        const auto tid = sg.trackId;
        const auto kind = sg.ruleKind;
        const auto body = sg.body;
        const bool nextDismissed = !sg.dismissed;
        btn->onClick = [tid, kind, body, nextDismissed]
        {
            shell::AppController::instance().setSuggestionDismissed(tid, kind, body, nextDismissed);
        };
        sugContainer_.addAndMakeVisible(*btn);

        sugLabels_.push_back(std::move(lbl));
        sugButtons_.push_back(std::move(btn));
        ++row;
    }

    if (row == 0)
    {
        auto empty = std::make_unique<juce::Label>();
        empty->setText(showDismissedSuggestions_ ? "No dismissed suggestions." : "No active mix suggestions.",
                       juce::dontSendNotification);
        empty->setFont(palette::studioFont(12.2f, false));
        empty->setColour(juce::Label::textColourId, pal.textMuted);
        sugContainer_.addAndMakeVisible(*empty);
        sugLabels_.push_back(std::move(empty));
    }
}

void TrackDetailsPanel::paint(juce::Graphics& g)
{
    const auto& pal = shell::AppController::instance().paletteTokens();
    palette::paintStudioBackdrop(g, *this, pal, 0.0f);

    // Concept B v2 Floating Track Deep-Dive outer card
    const auto outerCard = getLocalBounds().toFloat().reduced(8.0f, 6.0f);
    g.setColour(pal.bgSurface);
    g.fillRoundedRectangle(outerCard, 14.0f);
    g.setColour(pal.border);
    g.drawRoundedRectangle(outerCard, 14.0f, 1.0f);

    // Eyebrow: TRACK DEEP-DIVE
    g.setColour(pal.accentHover);
    g.setFont(palette::studioMonoFont(9.5f, true));
    g.drawText("TRACK DEEP-DIVE",
               static_cast<int>(outerCard.getX()) + 14, static_cast<int>(outerCard.getY()) + 10,
               200, 14, juce::Justification::centredLeft);

    if (activeTab_ == DetailsTab::releaseTags)
    {
        const auto card = releaseViewport_.getBounds().toFloat();
        g.setColour(pal.bgWindow.withAlpha(0.75f));
        g.fillRoundedRectangle(card, 10.0f);
        g.setColour(pal.borderSubtle);
        g.drawRoundedRectangle(card, 10.0f, 1.0f);
    }
}

void TrackDetailsPanel::resized()
{
    auto r = getLocalBounds().reduced(20, 14);
    r.removeFromTop(14); // Room for "TRACK DEEP-DIVE" eyebrow

    auto top = r.removeFromTop(26);
    btnExclude_.setBounds(top.removeFromRight(82));
    if (btnPairToggle_.isVisible())
    {
        top.removeFromRight(6);
        btnPairToggle_.setBounds(top.removeFromRight(98));
    }
    lblTitle_.setBounds(top);

    auto metaRow = r.removeFromTop(22);
    genreQuickBox_.setBounds(metaRow.removeFromRight(142).reduced(0, 1));
    lblMeta_.setBounds(metaRow);
    if (lblPairDiff_.isVisible())
        lblPairDiff_.setBounds(r.removeFromTop(18));

    r.removeFromTop(6);
    auto tabsRow = r.removeFromTop(28);
    tabAnalysis_.setBounds(tabsRow.removeFromLeft(tabsRow.getWidth() / 2).reduced(2, 0));
    tabRelease_.setBounds(tabsRow.reduced(2, 0));
    r.removeFromTop(8);

    // Analysis tab layout (scrollable viewport with spacious Mix Suggestions & Tips)
    {
        analysisViewport_.setBounds(r);
        const int aw = std::max(220, r.getWidth() - 14);
        int ay = 4;

        const int trimH = shell::AppController::instance().lastTrimError().empty() ? 66 : 82;
        trimWave_.setBounds(2, ay, aw - 4, trimH);
        ay += trimH + 12;

        lblStats_.setBounds(8, ay, aw - 16, 118);
        ay += 118 + 14;

        auto sh = juce::Rectangle<int>(2, ay, aw - 4, 26);
        btnToggleDismissed_.setBounds(sh.removeFromRight(116));
        lblSugHeader_.setBounds(sh);
        ay += 30;

        // Generous per-tip height (54px per suggestion) so helpful mix tips never truncate
        const int rowH = 54;
        const int sugCount = std::max(1, static_cast<int>(sugLabels_.size()));
        const int sugH = std::max(96, sugCount * rowH + 12);
        auto sugRect = juce::Rectangle<int>(8, ay, aw - 16, sugH);
        sugContainer_.setBounds(sugRect);
        auto sr = sugRect.withZeroOrigin().reduced(2, 6);
        for (std::size_t i = 0; i < sugLabels_.size(); ++i)
        {
            auto row = sr.removeFromTop(rowH);
            if (i < sugButtons_.size())
                sugButtons_[i]->setBounds(row.removeFromRight(68).withSizeKeepingCentre(64, 26));
            row.removeFromRight(6);
            sugLabels_[i]->setBounds(row);
        }
        ay += sugH + 16;

        const int spotsH = std::max(220, r.getHeight() - ay);
        spotsPanel_.setBounds(2, ay, aw - 4, spotsH);
        ay += spotsH + 10;

        if (analysisContainer_ != nullptr)
        {
            analysisContainer_->setSize(aw, std::max(ay, r.getHeight()));
            analysisContainer_->repaint();
        }
    }

    // Release & Tags tab layout
    releaseViewport_.setBounds(r);
    const int cw = std::max(220, r.getWidth() - 14);
    int y = 8;

    // Artwork header row
    artworkPreview_.setBounds(8, y, 88, 88);
    const int bx = 104;
    const int bw = std::max(80, cw - bx - 4);
    btnUploadTrackArt_.setBounds(bx, y + 2, bw, 26);
    btnUploadAlbumArt_.setBounds(bx, y + 31, bw, 26);
    btnClearArt_.setBounds(bx, y + 60, bw, 26);
    y += 98;

    auto placeField = [&](juce::Label& lbl, juce::TextEditor& ed)
    {
        lbl.setBounds(8, y, 84, 24);
        ed.setBounds(94, y, std::max(90, cw - 98), 24);
        y += 30;
    };
    placeField(lblTagTitle_,       edTitle_);
    placeField(lblTagArtist_,      edArtist_);
    placeField(lblTagAlbum_,       edAlbum_);
    placeField(lblTagAlbumArtist_, edAlbumArtist_);

    // Compact row: Track # + Year
    lblTagTrackNum_.setBounds(8, y, 60, 24);
    edTrackNum_.setBounds(70, y, 48, 24);
    lblTagYear_.setBounds(126, y, 40, 24);
    edYear_.setBounds(168, y, std::max(56, cw - 172), 24);
    y += 30;

    placeField(lblTagGenre_,   edGenre_);
    placeField(lblTagIsrc_,    edIsrc_);
    placeField(lblTagComment_, edComment_);

    btnExplicit_.setBounds(8, y, cw - 12, 24);
    y += 30;

    // Action row 1: Save Tags + Apply to All
    const int halfW = (cw - 20) / 2;
    btnSaveTags_.setBounds(8, y, halfW, 28);
    btnApplyAlbumTags_.setBounds(14 + halfW, y, halfW, 28);
    y += 34;

    // Action row 2: Album Builder ordering & removal
    const int thirdW = (cw - 24) / 3;
    btnMoveUp_.setBounds(8, y, thirdW, 26);
    btnMoveDown_.setBounds(12 + thirdW, y, thirdW, 26);
    btnRemoveTrack_.setBounds(16 + thirdW * 2, y, thirdW, 26);
    y += 32;

    // Action row 3: Package & Export Release ZIP
    btnExportAlbumZip_.setBounds(8, y, cw - 12, 30);
    y += 38;

    releaseContainer_.setSize(cw, std::max(y, r.getHeight()));
}

namespace
{
void registerTrackDetailsPanel()
{
    app::PanelSlotRegistry::instance().registerPanel({
        "ui-details-panel",
        app::PanelSlot::detailsSide,
        "Track Details, Trim, Suggestions, Spots & Release Tags",
        [] { return std::make_unique<TrackDetailsPanel>(); },
    });
}
MM_REGISTER_FEATURE(registerTrackDetailsPanel)
} // namespace

} // namespace mm::ui::details
