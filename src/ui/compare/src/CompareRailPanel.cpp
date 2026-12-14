// src/ui/compare — CompareRailPanel implementation + leftRail registration.
#include "mm/ui/compare/CompareRailPanel.h"

#include "mm/app/PanelSlot.h"
#include "mm/app/RegisterFeature.h"
#include "mm/ui/palette/StudioLookAndFeel.h"

#include <cstdio>

namespace mm::ui::compare
{
namespace
{
juce::String fmtSigned1(double v)
{
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%+.1f", v);
    return buf;
}
} // namespace

CompareRailPanel::CompareRailPanel()
{
    setComponentID("ui-compare-rail");

    tabSelector_.setComponentID("cc-left-rail-selector");
    tabSelector_.addItem("Recent Albums",         1);
    tabSelector_.addItem("Reference Tracks",      2);
    tabSelector_.addItem("Genre Comparison",      3);
    tabSelector_.addItem("Alerts & Acknowledged", 4);
    tabSelector_.addItem("Run History & Diff",    5);
    tabSelector_.addItem("Cloud & Backup",        6);
    tabSelector_.setSelectedId(1, juce::dontSendNotification);
    tabSelector_.onChange = [this]
    {
        const int sel = tabSelector_.getSelectedId();
        if (sel >= 1 && sel <= 6)
            setActiveTab(static_cast<Tab>(sel - 1));
    };
    addAndMakeVisible(tabSelector_);

    // Keep legacy tab buttons mounted (hidden) for E2E componentID compatibility
    auto wireTab = [this](juce::TextButton& b, const char* cid, Tab t)
    {
        b.setComponentID(cid);
        b.onClick = [this, t] { setActiveTab(t); };
        addChildComponent(b);
    };
    wireTab(tabRecents_, "wf-tab-recents", Tab::recents);
    wireTab(tabRefs_,    "cc-tab-refs",    Tab::refs);
    wireTab(tabGenres_,  "cc-tab-genres",  Tab::genres);
    wireTab(tabAlerts_,  "cc-tab-alerts",  Tab::alerts);
    wireTab(tabHistory_, "wf-tab-history", Tab::history);
    wireTab(tabCloud_,   "wf-tab-cloud",   Tab::cloud);

    // Genres comparison controls
    genreBasisBox_.setComponentID("cc-genre-basis");
    genreBasisBox_.addItem("Auto (Peers -> Ref)", 1);
    genreBasisBox_.addItem("Album Genre Avg",     2);
    genreBasisBox_.addItem("Genre Industry Ref",  3);
    genreBasisBox_.onChange = [this]
    {
        const int sel = genreBasisBox_.getSelectedId();
        auto basis = albummodel::GenreCompareBasis::genreAverage;
        if (sel == 2) basis = albummodel::GenreCompareBasis::albumGenreOnly;
        else if (sel == 3) basis = albummodel::GenreCompareBasis::industryBenchmark;
        shell::AppController::instance().setGenreCompareBasis(basis);
    };
    listContainer_.addChildComponent(genreBasisBox_);

    btnBulkGenre_.setComponentID("wf-genre-bulk-assign");
    btnBulkGenre_.onClick = [this] { showBulkGenreMenu(); };
    listContainer_.addChildComponent(btnBulkGenre_);

    btnClearGenreFilter_.setComponentID("cc-genre-clear-filter");
    btnClearGenreFilter_.onClick = [] { shell::AppController::instance().clearGenreFilter(); };
    listContainer_.addChildComponent(btnClearGenreFilter_);

    // Per-album custom cloud/storage location controls
    chkAlbumCustomCloud_.setComponentID("wf-album-cloud-custom");
    chkAlbumCustomCloud_.onClick = [this]
    {
        auto& ctrl = shell::AppController::instance();
        if (!ctrl.hasOpenAlbum())
            return;
        auto loc = ctrl.currentAlbumCloudLocation();
        const auto globalCfg = ctrl.storageConfig();
        const bool enable = chkAlbumCustomCloud_.getToggleState();
        loc.useCustom = enable;
        if (enable)
        {
            if (loc.provider == release::CloudProvider::none)
                loc.provider = (globalCfg.provider != release::CloudProvider::none)
                                   ? globalCfg.provider
                                   : release::CloudProvider::googleDrive;
            loc.cloudEnabled = (loc.provider != release::CloudProvider::none);
            if (loc.cloudFolder.empty())
            {
                if (loc.provider == globalCfg.provider && !globalCfg.cloudFolder.empty())
                    loc.cloudFolder = globalCfg.cloudFolder;
                else
                    loc.cloudFolder = ctrl.autoDetectCloudFolder(loc.provider);
            }
            if (loc.subfolder.empty())
                loc.subfolder = albumSubfolderEditor_.getText().trim().toStdString();
        }
        ctrl.setCurrentAlbumCloudLocation(loc);
    };
    listContainer_.addChildComponent(chkAlbumCustomCloud_);

    albumProviderBox_.setComponentID("wf-album-cloud-provider");
    albumProviderBox_.addItem("Local Only", 1);
    albumProviderBox_.addItem("Dropbox", 2);
    albumProviderBox_.addItem("Google Drive", 3);
    albumProviderBox_.addItem("Proton Drive", 4);
    albumProviderBox_.addItem("Microsoft OneDrive", 5);
    albumProviderBox_.onChange = [this]
    {
        auto& ctrl = shell::AppController::instance();
        if (!ctrl.hasOpenAlbum())
            return;
        const int sel = albumProviderBox_.getSelectedId();
        const auto prov = static_cast<release::CloudProvider>(std::clamp(sel - 1, 0, 4));
        auto loc = ctrl.currentAlbumCloudLocation();
        loc.useCustom = true;
        loc.provider = prov;
        loc.cloudEnabled = (prov != release::CloudProvider::none);
        if (prov != release::CloudProvider::none)
        {
            const std::string detected = ctrl.autoDetectCloudFolder(prov);
            if (!detected.empty())
                loc.cloudFolder = detected;
            else if (prov == ctrl.storageConfig().provider && !ctrl.storageConfig().cloudFolder.empty())
                loc.cloudFolder = ctrl.storageConfig().cloudFolder;
            else
                loc.cloudFolder.clear();
        }
        else if (loc.cloudFolder.empty())
        {
            loc.cloudFolder = ctrl.storageConfig().localStorageDir;
        }
        const std::string typedSub = albumSubfolderEditor_.getText().trim().toStdString();
        if (!typedSub.empty())
            loc.subfolder = typedSub;
        ctrl.setCurrentAlbumCloudLocation(loc);
    };
    listContainer_.addChildComponent(albumProviderBox_);

    albumSubfolderEditor_.setComponentID("wf-album-cloud-subfolder");
    albumSubfolderEditor_.setMultiLine(false);
    albumSubfolderEditor_.setReturnKeyStartsNewLine(false);
    albumSubfolderEditor_.setTextToShowWhenEmpty("Subfolder (e.g. album3)", juce::Colours::grey);
    albumSubfolderEditor_.onReturnKey = [this] { commitAlbumCloudFromEditors(); };
    albumSubfolderEditor_.onFocusLost = [this] { commitAlbumCloudFromEditors(); };
    listContainer_.addChildComponent(albumSubfolderEditor_);

    // Global Cloud Sync + Local Storage + Backup/Restore controls (mounted cleanly for discoverability)
    chkCloudEnabled_.setComponentID("wf-cloud-enable");
    chkCloudEnabled_.onClick = [this]
    {
        auto& ctrl = shell::AppController::instance();
        const int sel = cloudProviderBox_.getSelectedId();
        const auto prov = static_cast<release::CloudProvider>(std::clamp(sel - 1, 0, 4));
        auto cfg = ctrl.storageConfig();
        std::string folder = cfg.cloudFolder;
        if (chkCloudEnabled_.getToggleState() && folder.empty() && prov != release::CloudProvider::none)
            folder = ctrl.autoDetectCloudFolder(prov);
        ctrl.setCloudConfig(chkCloudEnabled_.getToggleState(), prov, folder);
    };
    listContainer_.addChildComponent(chkCloudEnabled_);

    cloudProviderBox_.setComponentID("wf-cloud-provider");
    cloudProviderBox_.addItem("Local Only", 1);
    cloudProviderBox_.addItem("Dropbox", 2);
    cloudProviderBox_.addItem("Google Drive", 3);
    cloudProviderBox_.addItem("Proton Drive", 4);
    cloudProviderBox_.addItem("Microsoft OneDrive", 5);
    cloudProviderBox_.onChange = [this]
    {
        auto& ctrl = shell::AppController::instance();
        const int sel = cloudProviderBox_.getSelectedId();
        const auto prov = static_cast<release::CloudProvider>(std::clamp(sel - 1, 0, 4));
        std::string folder = ctrl.autoDetectCloudFolder(prov);
        if (folder.empty())
            folder = ctrl.storageConfig().cloudFolder;
        ctrl.setCloudConfig(prov != release::CloudProvider::none && chkCloudEnabled_.getToggleState(), prov, folder);
    };
    listContainer_.addChildComponent(cloudProviderBox_);

    auto wireCloudBtn = [this](juce::TextButton& b, const char* cid, std::function<void()> cb)
    {
        b.setComponentID(cid);
        b.onClick = std::move(cb);
        listContainer_.addChildComponent(b);
    };
    wireCloudBtn(btnAlbumCloudDetect_, "wf-album-cloud-autodetect", []
    {
        auto& ctrl = shell::AppController::instance();
        if (!ctrl.hasOpenAlbum())
            return;
        auto loc = ctrl.currentAlbumCloudLocation();
        if (loc.provider == release::CloudProvider::none)
            loc.provider = release::CloudProvider::googleDrive;
        const auto detected = ctrl.autoDetectCloudFolder(loc.provider);
        if (!detected.empty())
        {
            loc.useCustom = true;
            loc.cloudEnabled = true;
            loc.cloudFolder = detected;
            ctrl.setCurrentAlbumCloudLocation(loc);
        }
    });
    wireCloudBtn(btnAlbumCloudBrowse_, "wf-album-cloud-browse", [this] { openAlbumCloudFolderPicker(); });
    wireCloudBtn(btnAlbumCloudSave_,   "wf-album-cloud-save",   [this] { commitAlbumCloudFromEditors(); });
    wireCloudBtn(btnAlbumCloudReset_,  "wf-album-cloud-reset",  [] { shell::AppController::instance().resetCurrentAlbumCloudLocation(); });
    wireCloudBtn(btnCloudDetect_, "wf-cloud-autodetect", []
    {
        auto& ctrl = shell::AppController::instance();
        auto cfg = ctrl.storageConfig();
        const auto detected = ctrl.autoDetectCloudFolder(cfg.provider);
        if (!detected.empty())
            ctrl.setCloudConfig(true, cfg.provider, detected);
    });
    wireCloudBtn(btnCloudBrowse_,  "wf-cloud-browse",    [this] { openCloudFolderPicker(); });
    wireCloudBtn(btnCloudSync_,    "wf-cloud-sync-now",  [] { shell::AppController::instance().syncCurrentAlbumToCloud(); });
    wireCloudBtn(btnCloudImport_,  "wf-cloud-import",    [this] { openSharedAlbumImportPicker(); });
    wireCloudBtn(btnLocalBrowse_,  "wf-storage-browse",  [this] { openLocalStoragePicker(); });
    wireCloudBtn(btnLocalReset_,   "wf-storage-reset",   [] { shell::AppController::instance().resetLocalStorageDirectory(); });
    wireCloudBtn(btnBackupAlbum_,  "wf-backup-album",    [] { shell::AppController::instance().backupCurrentAlbum(); });
    wireCloudBtn(btnRestoreAlbum_, "wf-restore-album",   [this] { openRestoreFilePicker(); });

    btnLoadRefFile_.setComponentID("cc-btn-load-ref-file");
    btnLoadRefFile_.onClick = [this] { openRefPicker(false); };
    addChildComponent(btnLoadRefFile_);

    btnLoadRefFolder_.setComponentID("cc-btn-load-ref-folder");
    btnLoadRefFolder_.onClick = [this] { openRefPicker(true); };
    addChildComponent(btnLoadRefFolder_);

    refModeBox_.setComponentID("cc-ref-mode");
    refModeBox_.addItem("Spectrum", 1);
    refModeBox_.addItem("Loudness", 2);
    refModeBox_.addItem("Both",     3);
    refModeBox_.setSelectedId(3, juce::dontSendNotification);
    refModeBox_.onChange = [this]
    {
        const int id = refModeBox_.getSelectedId();
        auto mode = albummodel::ReferenceViewMode::both;
        if (id == 1) mode = albummodel::ReferenceViewMode::spectrum;
        else if (id == 2) mode = albummodel::ReferenceViewMode::loudness;
        shell::AppController::instance().setReferenceViewMode(mode);
    };
    addChildComponent(refModeBox_);

    runABox_.setComponentID("wf-history-run-a");
    runBBox_.setComponentID("wf-history-run-b");
    runABox_.onChange = [this] { rebuildContent(); resized(); };
    runBBox_.onChange = [this] { rebuildContent(); resized(); };
    addChildComponent(runABox_);
    addChildComponent(runBBox_);

    viewport_.setViewedComponent(&listContainer_, false);
    viewport_.setScrollBarsShown(true, false, true, false);
    viewport_.setSingleStepSizes(16, 28);
    addAndMakeVisible(viewport_);

    shell::AppController::instance().addListener(this);
    onAppStateChanged();
}

CompareRailPanel::~CompareRailPanel()
{
    shell::AppController::instance().removeListener(this);
}

void CompareRailPanel::setActiveTab(Tab t)
{
    activeTab_ = t;
    const int targetId = static_cast<int>(t) + 1;
    if (tabSelector_.getSelectedId() != targetId)
        tabSelector_.setSelectedId(targetId, juce::dontSendNotification);
    onAppStateChanged();
}

void CompareRailPanel::onAppStateChanged()
{
    const auto& ctrl = shell::AppController::instance();
    const auto& pal = ctrl.paletteTokens();

    auto styleTab = [&](juce::TextButton& b, bool active)
    {
        b.setColour(juce::TextButton::buttonColourId, active ? pal.primaryContainer : juce::Colours::transparentBlack);
        b.setColour(juce::TextButton::textColourOffId, active ? pal.onPrimaryContainer : pal.textMuted);
    };
    styleTab(tabRecents_, activeTab_ == Tab::recents);
    styleTab(tabRefs_,    activeTab_ == Tab::refs);
    styleTab(tabGenres_,  activeTab_ == Tab::genres);
    styleTab(tabAlerts_,  activeTab_ == Tab::alerts);
    styleTab(tabHistory_, activeTab_ == Tab::history);
    styleTab(tabCloud_,   activeTab_ == Tab::cloud);

    btnLoadRefFile_.setVisible(activeTab_ == Tab::refs);
    btnLoadRefFolder_.setVisible(activeTab_ == Tab::refs);
    refModeBox_.setVisible(activeTab_ == Tab::refs);
    btnLoadRefFile_.setColour(juce::TextButton::buttonColourId, pal.secondaryContainer);
    btnLoadRefFile_.setColour(juce::TextButton::textColourOffId, pal.onSecondaryContainer);
    btnLoadRefFolder_.setColour(juce::TextButton::buttonColourId, pal.secondaryContainer);
    btnLoadRefFolder_.setColour(juce::TextButton::textColourOffId, pal.onSecondaryContainer);

    runABox_.setVisible(activeTab_ == Tab::history);
    runBBox_.setVisible(activeTab_ == Tab::history);

    // Sync run selectors
    if (activeTab_ == Tab::history)
    {
        const auto& runs = ctrl.snapshot().runs;
        const int prevA = runABox_.getSelectedId();
        const int prevB = runBBox_.getSelectedId();
        runABox_.clear(juce::dontSendNotification);
        runBBox_.clear(juce::dontSendNotification);
        for (std::size_t i = 0; i < runs.size(); ++i)
        {
            const juce::String lbl = "Run #" + juce::String(runs[i].id)
                                     + " (" + juce::String(runs[i].trigger) + ")";
            runABox_.addItem(lbl, static_cast<int>(runs[i].id));
            runBBox_.addItem(lbl, static_cast<int>(runs[i].id));
        }
        if (runs.size() >= 2)
        {
            runABox_.setSelectedId(prevA > 0 ? prevA : static_cast<int>(runs[1].id), juce::dontSendNotification);
            runBBox_.setSelectedId(prevB > 0 ? prevB : static_cast<int>(runs[0].id), juce::dontSendNotification);
        }
        else if (runs.size() == 1)
        {
            runABox_.setSelectedId(static_cast<int>(runs[0].id), juce::dontSendNotification);
            runBBox_.setSelectedId(static_cast<int>(runs[0].id), juce::dontSendNotification);
        }
    }

    rebuildContent();
    resized();
    repaint();
}

void CompareRailPanel::rebuildContent()
{
    dynamicWidgets_.clear();
    // Preserve static Cloud tab widgets while clearing dynamic rows from listContainer_
    for (int i = listContainer_.getNumChildComponents() - 1; i >= 0; --i)
    {
        auto* ch = listContainer_.getChildComponent(i);
        if (ch != &genreBasisBox_ && ch != &btnBulkGenre_ && ch != &btnClearGenreFilter_
            && ch != &chkAlbumCustomCloud_ && ch != &albumProviderBox_ && ch != &btnAlbumCloudDetect_
            && ch != &btnAlbumCloudBrowse_ && ch != &albumSubfolderEditor_
            && ch != &btnAlbumCloudSave_ && ch != &btnAlbumCloudReset_
            && ch != &chkCloudEnabled_ && ch != &cloudProviderBox_ && ch != &btnCloudDetect_
            && ch != &btnCloudBrowse_ && ch != &btnCloudSync_ && ch != &btnCloudImport_
            && ch != &btnLocalBrowse_ && ch != &btnLocalReset_
            && ch != &btnBackupAlbum_ && ch != &btnRestoreAlbum_)
        {
            listContainer_.removeChildComponent(ch);
        }
    }

    const bool showGenres = (activeTab_ == Tab::genres);
    for (juce::Component* gw : std::initializer_list<juce::Component*>{
             &genreBasisBox_, &btnBulkGenre_, &btnClearGenreFilter_ })
    {
        gw->setVisible(showGenres);
    }

    const bool showCloud = (activeTab_ == Tab::cloud);
    for (juce::Component* cw : std::initializer_list<juce::Component*>{
             &chkAlbumCustomCloud_, &albumProviderBox_, &btnAlbumCloudDetect_, &btnAlbumCloudBrowse_,
             &albumSubfolderEditor_, &btnAlbumCloudSave_, &btnAlbumCloudReset_,
             &chkCloudEnabled_, &cloudProviderBox_, &btnCloudDetect_, &btnCloudBrowse_,
             &btnCloudSync_, &btnCloudImport_, &btnLocalBrowse_, &btnLocalReset_,
             &btnBackupAlbum_, &btnRestoreAlbum_ })
    {
        cw->setVisible(showCloud);
    }

    const auto& ctrl = shell::AppController::instance();
    const auto& pal = ctrl.paletteTokens();
    int y = 4;
    const int w = std::max(180, viewport_.getWidth() - 12);

    auto addLabel = [&](const juce::String& text, juce::Colour col, int h = 22, bool bold = false, const char* cid = nullptr)
    {
        auto lbl = std::make_unique<juce::Label>();
        if (cid != nullptr) lbl->setComponentID(cid);
        lbl->setText(text, juce::dontSendNotification);
        lbl->setColour(juce::Label::textColourId, col);
        lbl->setFont(palette::studioFont(12.5f, bold));
        lbl->setBounds(4, y, w - 8, h);
        listContainer_.addAndMakeVisible(*lbl);
        dynamicWidgets_.push_back(std::move(lbl));
        y += h + 2;
    };

    if (activeTab_ == Tab::recents)
    {
        listContainer_.setComponentID("wf-recent-albums-list");
        const auto recents = ctrl.recentAlbums();
        if (recents.empty())
            addLabel("No recent albums yet.", pal.textMuted);

        for (const auto& r : recents)
        {
            const bool isActiveAlb = (r.albumId == ctrl.snapshot().albumId);
            auto btn = std::make_unique<juce::TextButton>(
                juce::String(r.name) + (r.pathMissing ? " [MISSING]" : ""));
            btn->setComponentID("wf-recent-album-" + juce::String(r.albumId));
            const auto rLoc = ctrl.albumCloudLocation(r.albumId);
            const auto rEff = ctrl.effectiveAlbumStorage(r.albumId, r.name);
            if (rLoc.useCustom)
            {
                btn->setTooltip(juce::String(release::cloudProviderDisplayName(rEff.provider))
                                + " -> " + juce::String(rEff.targetFolder));
            }
            btn->getProperties().set("mmShape", "card");
            btn->setColour(juce::TextButton::buttonColourId,
                           isActiveAlb ? pal.secondaryContainer : pal.bgSurface);
            btn->setColour(juce::TextButton::textColourOffId,
                           r.pathMissing ? pal.waveHot
                                         : (isActiveAlb ? pal.onSecondaryContainer : pal.textPrimary));
            const auto aid = r.albumId;
            const bool missing = r.pathMissing;
            btn->onClick = [this, aid, missing]
            {
                if (missing)
                    openRelocatePicker(aid);
                else
                    shell::AppController::instance().openAlbumById(aid);
            };
            btn->setBounds(4, y, w - 8, 34);
            listContainer_.addAndMakeVisible(*btn);
            dynamicWidgets_.push_back(std::move(btn));
            y += 40;
        }
    }
    else if (activeTab_ == Tab::refs)
    {
        listContainer_.setComponentID("cc-ref-panel");
        const auto& refs = ctrl.snapshot().references;
        if (refs.empty())
            addLabel("Load a reference track or album folder.", pal.textMuted, 36);

        for (const auto& r : refs)
        {
            auto toggle = std::make_unique<juce::ToggleButton>(r.name);
            toggle->setComponentID("cc-ref-toggle-" + juce::String(r.id));
            toggle->setToggleState(r.enabled, juce::dontSendNotification);
            toggle->setColour(juce::ToggleButton::textColourId, pal.textPrimary);
            const auto rid = r.id;
            toggle->onClick = [rid, ptr = toggle.get()]
            {
                shell::AppController::instance().toggleReference(rid, ptr->getToggleState());
            };
            toggle->setBounds(4, y, w - 42, 24);
            listContainer_.addAndMakeVisible(*toggle);

            auto del = std::make_unique<juce::TextButton>("X");
            del->setComponentID("cc-ref-remove-" + juce::String(r.id));
            del->setColour(juce::TextButton::buttonColourId, pal.bgRow);
            del->onClick = [rid] { shell::AppController::instance().removeReference(rid); };
            del->setBounds(w - 34, y, 28, 24);
            listContainer_.addAndMakeVisible(*del);

            dynamicWidgets_.push_back(std::move(toggle));
            dynamicWidgets_.push_back(std::move(del));
            y += 26;

            if (ctrl.snapshot().referenceViewMode != albummodel::ReferenceViewMode::spectrum)
            {
                char buf[128];
                std::snprintf(buf, sizeof(buf), "  dLUFS %+.1f | dPSR %+.1f | dBass %+.1f | dSub %+.1f",
                              r.deltaLufs, r.deltaPsrDb, r.deltaBassDb, r.deltaSubDb);
                addLabel(buf, pal.textMuted, 20);
            }
            else
            {
                addLabel("  Spectrum overlay active", pal.textMuted, 18);
            }
            y += 4;
        }
    }
    else if (activeTab_ == Tab::genres)
    {
        listContainer_.setComponentID("wf-genres-panel");
        const int halfW = (w - 14) / 2;

        addLabel("Genre LUFS Comparison", pal.textPrimary, 22, true);

        const int basisId = static_cast<int>(ctrl.genreCompareBasis()) + 1;
        genreBasisBox_.setSelectedId(basisId, juce::dontSendNotification);
        genreBasisBox_.setBounds(4, y, w - 8, 28);
        y += 32;

        btnBulkGenre_.setColour(juce::TextButton::buttonColourId, pal.secondaryContainer);
        btnBulkGenre_.setColour(juce::TextButton::textColourOffId, pal.onSecondaryContainer);
        btnBulkGenre_.setEnabled(ctrl.hasOpenAlbum());
        btnClearGenreFilter_.setColour(juce::TextButton::buttonColourId, pal.bgSurface);
        btnClearGenreFilter_.setColour(juce::TextButton::textColourOffId,
                                       ctrl.genreFilter().empty() ? pal.textMuted : pal.textPrimary);
        btnClearGenreFilter_.setEnabled(!ctrl.genreFilter().empty());

        btnBulkGenre_.setBounds(4, y, halfW, 26);
        btnClearGenreFilter_.setBounds(8 + halfW, y, halfW, 26);
        y += 32;

        const auto& summaries = ctrl.snapshot().genreSummaries;
        if (summaries.empty())
        {
            addLabel("Assign genres in Tracklist or Details to compare LUFS.", pal.textMuted, 34);
        }
        else
        {
            addLabel("Assigned Genres (click to filter):", pal.textPrimary, 20, true);
            const std::string activeKey = albummodel::normalizeGenreKey(ctrl.genreFilter());
            for (const auto& s : summaries)
            {
                const bool isFilt = (!activeKey.empty() && albummodel::normalizeGenreKey(s.genre) == activeKey);
                char headerBuf[96];
                std::snprintf(headerBuf, sizeof(headerBuf), "%s (%d trk)  Avg: %.1f LUFS",
                              s.genre.c_str(), s.trackCount, s.albumMeanLufs);
                auto btn = std::make_unique<juce::TextButton>(headerBuf);
                btn->getProperties().set("mmShape", "card");
                btn->setColour(juce::TextButton::buttonColourId,
                               isFilt ? pal.primaryContainer : pal.bgSurface);
                btn->setColour(juce::TextButton::textColourOffId,
                               isFilt ? pal.onPrimaryContainer : pal.textPrimary);
                const std::string gName = s.genre;
                btn->onClick = [gName] { shell::AppController::instance().setGenreFilter(gName); };
                btn->setBounds(4, y, w - 8, 30);
                listContainer_.addAndMakeVisible(*btn);
                dynamicWidgets_.push_back(std::move(btn));
                y += 32;

                std::string detailLine = "  Spread " + juce::String(s.spreadLu, 1).toStdString() + " LU";
                if (s.hasLibraryAvg && s.libraryTrackCount > s.includedCount)
                {
                    char libBuf[48];
                    std::snprintf(libBuf, sizeof(libBuf), " | Lib %.1f (%d)", s.libraryMeanLufs, s.libraryTrackCount);
                    detailLine += libBuf;
                }
                if (s.hasReferenceLufs && s.albumMeanLufs > -99.0)
                {
                    char refBuf[64];
                    std::snprintf(refBuf, sizeof(refBuf), " | Ref %.1f (%+.1f)",
                                  s.referenceLufs, s.albumMeanLufs - s.referenceLufs);
                    detailLine += refBuf;
                }
                addLabel(detailLine, pal.textMuted, 18);
                y += 2;
            }
        }

        y += 6;
        addLabel("Benchmarks (click -> assign selected):", pal.textMuted, 20, true);
        for (const auto& b : albummodel::stockGenreBenchmarks())
        {
            char rowBuf[80];
            std::snprintf(rowBuf, sizeof(rowBuf), "%s   (Ref %.1f LUFS)", b.name, b.referenceLufs);
            auto btn = std::make_unique<juce::TextButton>(rowBuf);
            btn->setColour(juce::TextButton::buttonColourId, pal.bgRow);
            btn->setColour(juce::TextButton::textColourOffId, pal.textPrimary);
            const std::string gName = b.name;
            btn->onClick = [gName]
            {
                auto& c = shell::AppController::instance();
                if (c.selectedTrackId() > 0)
                    c.setTrackGenre(c.selectedTrackId(), gName);
            };
            btn->setBounds(4, y, w - 8, 24);
            listContainer_.addAndMakeVisible(*btn);
            dynamicWidgets_.push_back(std::move(btn));
            y += 26;
        }
    }
    else if (activeTab_ == Tab::alerts)
    {
        listContainer_.setComponentID("cc-alerts-panel");
        const auto& c = ctrl.alertCounts();
        addLabel("Active Alerts: " + juce::String(c.totalChips())
                     + " (L:" + juce::String(c.loud)
                     + " Q:" + juce::String(c.quiet)
                     + " C:" + juce::String(c.clip) + ")",
                 pal.textPrimary, 24, true);

        addLabel("Acknowledged (click to restore):", pal.textMuted, 20, true);
        const auto& acks = ctrl.acknowledgedEntries();
        if (acks.empty())
            addLabel("None acknowledged.", pal.textMuted);

        for (const auto& a : acks)
        {
            auto btn = std::make_unique<juce::TextButton>(a.trackName + " — " + a.detail);
            btn->setComponentID("cc-acked-" + juce::String(a.trackId) + "-" + a.alertKind + "-" + a.column);
            btn->getProperties().set("mmShape", "chip");
            btn->setColour(juce::TextButton::buttonColourId, pal.bgSurface);
            btn->setColour(juce::TextButton::textColourOffId, pal.textMuted);
            const auto tid = a.trackId;
            const auto kind = a.alertKind;
            const auto col = a.column;
            btn->onClick = [tid, kind, col]
            {
                shell::AppController::instance().toggleAcknowledge(tid, kind, col);
            };
            btn->setBounds(4, y, w - 8, 28);
            listContainer_.addAndMakeVisible(*btn);
            dynamicWidgets_.push_back(std::move(btn));
            y += 34;
        }
    }
    else if (activeTab_ == Tab::history)
    {
        listContainer_.setComponentID("wf-history-panel");
        const auto& runs = ctrl.snapshot().runs;
        if (runs.empty())
        {
            addLabel("No analysis runs recorded yet.", pal.textMuted);
        }
        else
        {
            addLabel("Runs (" + juce::String(static_cast<int>(runs.size())) + "):", pal.textPrimary, 20, true);
            for (const auto& r : runs)
            {
                addLabel("#" + juce::String(r.id) + " [" + r.trigger + "] M:"
                             + juce::String(r.measured) + " R:" + juce::String(r.reused)
                             + " F:" + juce::String(r.failed),
                         pal.textMuted, 18);
            }

            const std::int64_t rA = runABox_.getSelectedId();
            const std::int64_t rB = runBBox_.getSelectedId();
            if (rA > 0 && rB > 0)
            {
                addLabel("Diff (Run #" + juce::String(rA) + " -> #" + juce::String(rB) + "):",
                         pal.textPrimary, 22, true);
                const auto diffs = ctrl.computeRunDiff(rA, rB);
                for (const auto& d : diffs)
                {
                    const bool changed = std::fabs(d.deltaLufs) > 0.005 || std::fabs(d.deltaTpDb) > 0.005;
                    addLabel(juce::String(d.displayName) + ": dI " + fmtSigned1(d.deltaLufs)
                                 + " dTP " + fmtSigned1(d.deltaTpDb) + " dLRA " + fmtSigned1(d.deltaLraLu),
                             changed ? pal.waveHot : pal.textMuted, 18);
                }
            }
        }
    }
    else if (activeTab_ == Tab::cloud)
    {
        listContainer_.setComponentID("wf-cloud-panel");
        const auto cfg = ctrl.storageConfig();
        const auto albLoc = ctrl.currentAlbumCloudLocation();
        const auto eff = ctrl.effectiveAlbumStorage();
        const int halfW = (w - 14) / 2;

        for (auto* b : { &btnAlbumCloudDetect_, &btnAlbumCloudBrowse_, &btnAlbumCloudSave_, &btnAlbumCloudReset_,
                         &btnCloudDetect_, &btnCloudBrowse_, &btnCloudSync_, &btnCloudImport_,
                         &btnLocalBrowse_, &btnLocalReset_, &btnBackupAlbum_, &btnRestoreAlbum_ })
        {
            b->setColour(juce::TextButton::buttonColourId, pal.secondaryContainer);
            b->setColour(juce::TextButton::textColourOffId, pal.onSecondaryContainer);
        }
        btnCloudSync_.setColour(juce::TextButton::buttonColourId, pal.accent);
        btnCloudSync_.setColour(juce::TextButton::textColourOffId, pal.onAccent);
        btnBackupAlbum_.setColour(juce::TextButton::buttonColourId, pal.primaryContainer);
        btnBackupAlbum_.setColour(juce::TextButton::textColourOffId, pal.onPrimaryContainer);

        // ---- Per-Album Cloud / Storage Override ----
        addLabel("This Album's Storage Location", pal.textPrimary, 22, true);
        addLabel(ctrl.hasOpenAlbum() ? ("Album: " + juce::String(ctrl.snapshot().name))
                                     : "Open an album to set a per-album folder",
                 ctrl.hasOpenAlbum() ? pal.textPrimary : pal.textMuted, 20);

        chkAlbumCustomCloud_.setEnabled(ctrl.hasOpenAlbum());
        chkAlbumCustomCloud_.setToggleState(albLoc.useCustom, juce::dontSendNotification);
        chkAlbumCustomCloud_.setBounds(4, y, w - 8, 26);
        y += 30;

        const bool customActive = ctrl.hasOpenAlbum() && albLoc.useCustom;
        const release::CloudProvider uiProv = albLoc.useCustom ? albLoc.provider : cfg.provider;
        albumProviderBox_.setEnabled(customActive);
        albumProviderBox_.setSelectedId(static_cast<int>(uiProv) + 1, juce::dontSendNotification);
        albumProviderBox_.setBounds(4, y, w - 8, 28);
        y += 32;

        btnAlbumCloudDetect_.setEnabled(customActive);
        btnAlbumCloudBrowse_.setEnabled(customActive);
        btnAlbumCloudDetect_.setBounds(4, y, halfW, 26);
        btnAlbumCloudBrowse_.setBounds(8 + halfW, y, halfW, 26);
        y += 30;

        if (!albumSubfolderEditor_.hasKeyboardFocus(true))
            albumSubfolderEditor_.setText(juce::String::fromUTF8(albLoc.subfolder.c_str()), juce::dontSendNotification);
        albumSubfolderEditor_.setColour(juce::TextEditor::backgroundColourId, pal.bgSurface);
        albumSubfolderEditor_.setColour(juce::TextEditor::textColourId, pal.textPrimary);
        albumSubfolderEditor_.setColour(juce::TextEditor::outlineColourId, pal.borderSubtle);
        albumSubfolderEditor_.setEnabled(customActive);
        btnAlbumCloudSave_.setEnabled(customActive);
        btnAlbumCloudReset_.setEnabled(customActive);

        const int saveBtnW = 54;
        const int resetBtnW = 86;
        const int subW = std::max(60, w - 16 - saveBtnW - resetBtnW);
        albumSubfolderEditor_.setBounds(4, y, subW, 26);
        btnAlbumCloudSave_.setBounds(8 + subW, y, saveBtnW, 26);
        btnAlbumCloudReset_.setBounds(12 + subW + saveBtnW, y, resetBtnW, 26);
        y += 30;

        const juce::String targetSummary = eff.targetFolder.empty()
                                               ? "Target: (select provider/folder)"
                                               : ("Target: " + juce::String::fromUTF8(eff.targetFolder.c_str()));
        addLabel(targetSummary,
                 eff.isCustom ? pal.accent : pal.textMuted,
                 22, false, "wf-album-cloud-resolved");

        btnCloudSync_.setBounds(4, y, halfW, 28);
        btnCloudImport_.setBounds(8 + halfW, y, halfW, 28);
        y += 36;

        // ---- Global Default Cloud Settings ----
        addLabel("Global Default Cloud Storage", pal.textPrimary, 22, true);
        chkCloudEnabled_.setToggleState(cfg.cloudEnabled, juce::dontSendNotification);
        chkCloudEnabled_.setBounds(4, y, w - 8, 26);
        y += 30;

        cloudProviderBox_.setSelectedId(static_cast<int>(cfg.provider) + 1, juce::dontSendNotification);
        cloudProviderBox_.setBounds(4, y, w - 8, 28);
        y += 34;

        btnCloudDetect_.setBounds(4, y, halfW, 26);
        btnCloudBrowse_.setBounds(8 + halfW, y, halfW, 26);
        y += 30;

        addLabel(cfg.cloudFolder.empty() ? "Default Folder: (not set — select or auto-detect)"
                                         : ("Default Folder: " + juce::String(cfg.cloudFolder)),
                 cfg.cloudFolder.empty() ? pal.textMuted : pal.textPrimary, 20);
        y += 6;

        addLabel("Local Documents Storage", pal.textPrimary, 22, true);
        addLabel(cfg.localStorageDir, pal.textMuted, 28);
        btnLocalBrowse_.setBounds(4, y, halfW, 26);
        btnLocalReset_.setBounds(8 + halfW, y, halfW, 26);
        y += 36;

        addLabel("Album Backup & Restore", pal.textPrimary, 22, true);
        btnBackupAlbum_.setBounds(4, y, halfW, 28);
        btnRestoreAlbum_.setBounds(8 + halfW, y, halfW, 28);
        y += 34;

        const auto backups = ctrl.listAlbumBackups();
        if (backups.empty())
        {
            addLabel("No album backups in storage yet.", pal.textMuted, 20);
        }
        else
        {
            addLabel("Saved Album Backups (click to restore):", pal.textMuted, 20, true);
            for (const auto& b : backups)
            {
                const juce::String label = juce::String(b.albumName)
                                           + (b.timestamp.empty() ? "" : (" (" + juce::String(b.timestamp) + ")"));
                auto btn = std::make_unique<juce::TextButton>(label);
                btn->getProperties().set("mmShape", "card");
                btn->setColour(juce::TextButton::buttonColourId, pal.bgSurface);
                btn->setColour(juce::TextButton::textColourOffId, pal.textPrimary);
                const std::string archPath = b.archivePath;
                btn->onClick = [archPath]
                {
                    shell::AppController::instance().restoreAlbumBackup(archPath);
                };
                btn->setBounds(4, y, w - 8, 30);
                listContainer_.addAndMakeVisible(*btn);
                dynamicWidgets_.push_back(std::move(btn));
                y += 34;
            }
        }
    }

    listContainer_.setSize(w, std::max(y + 8, viewport_.getHeight()));
}

void CompareRailPanel::openCloudFolderPicker()
{
    fileChooser_ = std::make_unique<juce::FileChooser>("Select Cloud Sync Folder (Dropbox / Google Drive / Proton Drive / OneDrive)");
    fileChooser_->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                              [](const juce::FileChooser& fc)
    {
        const auto f = fc.getResult();
        if (!f.exists())
            return;
        auto& ctrl = shell::AppController::instance();
        auto cfg = ctrl.storageConfig();
        if (cfg.provider == release::CloudProvider::none)
            cfg.provider = release::CloudProvider::googleDrive;
        ctrl.setCloudConfig(true, cfg.provider, f.getFullPathName().toStdString());
    });
}

void CompareRailPanel::openAlbumCloudFolderPicker()
{
    auto& ctrl = shell::AppController::instance();
    if (!ctrl.hasOpenAlbum())
        return;
    const auto loc = ctrl.currentAlbumCloudLocation();
    const auto eff = ctrl.effectiveAlbumStorage();
    const std::string seed = !loc.cloudFolder.empty() ? loc.cloudFolder : eff.targetFolder;
    const juce::File startDir(juce::String::fromUTF8(seed.c_str()));
    fileChooser_ = std::make_unique<juce::FileChooser>(
        "Select Cloud or Local Destination Folder for This Album", startDir);
    fileChooser_->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                              [](const juce::FileChooser& fc)
    {
        const auto f = fc.getResult();
        if (!f.exists())
            return;
        auto& c = shell::AppController::instance();
        if (!c.hasOpenAlbum())
            return;
        auto cur = c.currentAlbumCloudLocation();
        cur.useCustom = true;
        if (cur.provider == release::CloudProvider::none)
        {
            const auto gprov = c.storageConfig().provider;
            cur.provider = (gprov != release::CloudProvider::none)
                               ? gprov
                               : release::CloudProvider::googleDrive;
        }
        cur.cloudEnabled = (cur.provider != release::CloudProvider::none);
        cur.cloudFolder = f.getFullPathName().toStdString();
        c.setCurrentAlbumCloudLocation(cur);
    });
}

void CompareRailPanel::commitAlbumCloudFromEditors()
{
    auto& ctrl = shell::AppController::instance();
    if (!ctrl.hasOpenAlbum())
        return;
    auto loc = ctrl.currentAlbumCloudLocation();
    if (!chkAlbumCustomCloud_.getToggleState() && !loc.useCustom)
        return;
    const std::string newSub = albumSubfolderEditor_.getText().trim().toStdString();
    if (loc.useCustom && loc.subfolder == newSub)
        return;
    loc.useCustom = true;
    const int sel = albumProviderBox_.getSelectedId();
    const auto prov = static_cast<release::CloudProvider>(std::clamp(sel - 1, 0, 4));
    loc.provider = prov;
    loc.cloudEnabled = (prov != release::CloudProvider::none);
    if (loc.cloudFolder.empty() && prov != release::CloudProvider::none)
    {
        const auto gcfg = ctrl.storageConfig();
        if (prov == gcfg.provider && !gcfg.cloudFolder.empty())
            loc.cloudFolder = gcfg.cloudFolder;
        else
            loc.cloudFolder = ctrl.autoDetectCloudFolder(prov);
    }
    loc.subfolder = newSub;
    ctrl.setCurrentAlbumCloudLocation(loc);
}

void CompareRailPanel::openSharedAlbumImportPicker()
{
    const auto& ctrl = shell::AppController::instance();
    const auto cfg = ctrl.storageConfig();
    const auto eff = ctrl.effectiveAlbumStorage();
    const std::string seed = !eff.targetFolder.empty() ? eff.targetFolder : cfg.cloudFolder;
    const juce::File startDir(juce::String::fromUTF8(seed.c_str()));
    fileChooser_ = std::make_unique<juce::FileChooser>("Import Shared Cloud Album Folder", startDir);
    fileChooser_->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                              [](const juce::FileChooser& fc)
    {
        const auto f = fc.getResult();
        if (f.exists())
            shell::AppController::instance().importSharedCloudAlbum(f.getFullPathName().toStdString());
    });
}

void CompareRailPanel::openLocalStoragePicker()
{
    const auto cfg = shell::AppController::instance().storageConfig();
    const juce::File startDir(juce::String::fromUTF8(cfg.localStorageDir.c_str()));
    fileChooser_ = std::make_unique<juce::FileChooser>("Choose Local Storage Directory", startDir);
    fileChooser_->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                              [](const juce::FileChooser& fc)
    {
        const auto f = fc.getResult();
        if (f.exists())
            shell::AppController::instance().setLocalStorageDirectory(f.getFullPathName().toStdString());
    });
}

void CompareRailPanel::openRestoreFilePicker()
{
    const juce::File startDir(juce::String::fromUTF8(shell::AppController::instance().effectiveStorageRoot().c_str()));
    fileChooser_ = std::make_unique<juce::FileChooser>("Restore Album Backup (.mmbackup.zip)", startDir, "*.zip");
    fileChooser_->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                              [](const juce::FileChooser& fc)
    {
        const auto f = fc.getResult();
        if (f.existsAsFile())
            shell::AppController::instance().restoreAlbumBackup(f.getFullPathName().toStdString());
    });
}

void CompareRailPanel::showBulkGenreMenu()
{
    auto& ctrl = shell::AppController::instance();
    if (!ctrl.hasOpenAlbum())
        return;

    juce::PopupMenu m;
    juce::PopupMenu mAll;
    juce::PopupMenu mUnassigned;
    const auto& stockG = albummodel::stockGenreBenchmarks();
    for (std::size_t i = 0; i < stockG.size(); ++i)
    {
        char buf[64];
        std::snprintf(buf, sizeof(buf), "%s (%.1f LUFS)", stockG[i].name, stockG[i].referenceLufs);
        mAll.addItem(100 + static_cast<int>(i), buf);
        mUnassigned.addItem(200 + static_cast<int>(i), buf);
    }
    m.addSubMenu("Assign Genre to All Tracks", mAll);
    m.addSubMenu("Fill Unassigned Tracks Only", mUnassigned);
    m.addSeparator();
    m.addItem(900, "Clear All Track Genres");

    m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&btnBulkGenre_), [](int r)
    {
        auto& c = shell::AppController::instance();
        const auto& sg = albummodel::stockGenreBenchmarks();
        if (r >= 100 && r < 100 + static_cast<int>(sg.size()))
            c.setAlbumTracksGenre(sg[static_cast<std::size_t>(r - 100)].name, false);
        else if (r >= 200 && r < 200 + static_cast<int>(sg.size()))
            c.setAlbumTracksGenre(sg[static_cast<std::size_t>(r - 200)].name, true);
        else if (r == 900)
            c.setAlbumTracksGenre({}, false);
    });
}

void CompareRailPanel::openRefPicker(bool directory)
{
    fileChooser_ = std::make_unique<juce::FileChooser>(
        directory ? "Select Reference Album Folder" : "Select Reference Track",
        juce::File{}, directory ? "" : "*.wav;*.aiff;*.aif;*.flac;*.mp3");
    const int chooserFlags = juce::FileBrowserComponent::openMode
                             | (directory ? juce::FileBrowserComponent::canSelectDirectories
                                          : juce::FileBrowserComponent::canSelectFiles);
    fileChooser_->launchAsync(chooserFlags, [](const juce::FileChooser& fc)
    {
        const auto f = fc.getResult();
        if (f.exists())
            shell::AppController::instance().addReferencePath(f.getFullPathName().toStdString());
    });
}

void CompareRailPanel::openRelocatePicker(std::int64_t albumId)
{
    fileChooser_ = std::make_unique<juce::FileChooser>("Relocate Missing Album Folder");
    fileChooser_->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                              [albumId](const juce::FileChooser& fc)
    {
        const auto f = fc.getResult();
        if (f.exists())
            shell::AppController::instance().relocateAlbumFolder(albumId, f.getFullPathName().toStdString());
    });
}

void CompareRailPanel::paint(juce::Graphics& g)
{
    const auto& pal = shell::AppController::instance().paletteTokens();
    palette::paintStudioBackdrop(g, *this, pal, 0.0f);

    // Floating Library card matching Concept B v2 Deep-Dive card
    const auto card = getLocalBounds().toFloat().reduced(8.0f, 6.0f);
    g.setColour(pal.bgSurface);
    g.fillRoundedRectangle(card, 14.0f);
    g.setColour(pal.border);
    g.drawRoundedRectangle(card, 14.0f, 1.0f);

    g.setColour(pal.accentHover);
    g.setFont(palette::studioMonoFont(9.5f, true));
    g.drawText("LIBRARY",
               static_cast<int>(card.getX()) + 14, static_cast<int>(card.getY()) + 10,
               160, 14, juce::Justification::centredLeft);
}

void CompareRailPanel::resized()
{
    auto r = getLocalBounds().reduced(18, 14);
    r.removeFromTop(16); // Room for "LIBRARY" eyebrow

    tabSelector_.setBounds(r.removeFromTop(32));
    tabRecents_.setBounds({});
    tabRefs_.setBounds({});
    tabGenres_.setBounds({});
    tabAlerts_.setBounds({});
    tabHistory_.setBounds({});
    tabCloud_.setBounds({});

    r.removeFromTop(10);
    if (activeTab_ == Tab::refs)
    {
        auto tb = r.removeFromTop(30);
        btnLoadRefFile_.setBounds(tb.removeFromLeft(66).reduced(1));
        btnLoadRefFolder_.setBounds(tb.removeFromLeft(78).reduced(1));
        refModeBox_.setBounds(tb.reduced(1));
        r.removeFromTop(8);
    }
    else if (activeTab_ == Tab::history)
    {
        auto tb = r.removeFromTop(30);
        runABox_.setBounds(tb.removeFromLeft(tb.getWidth() / 2).reduced(2, 1));
        runBBox_.setBounds(tb.reduced(2, 1));
        r.removeFromTop(8);
    }

    viewport_.setBounds(r);
    listContainer_.setSize(std::max(180, viewport_.getWidth() - 12),
                           std::max(listContainer_.getHeight(), viewport_.getHeight()));
}

namespace
{
void registerCompareRailPanel()
{
    app::PanelSlotRegistry::instance().registerPanel({
        "ui-compare-rail",
        app::PanelSlot::leftRail,
        "Recents, References, Alerts & History",
        [] { return std::make_unique<CompareRailPanel>(); },
    });
}
MM_REGISTER_FEATURE(registerCompareRailPanel)
} // namespace

} // namespace mm::ui::compare
