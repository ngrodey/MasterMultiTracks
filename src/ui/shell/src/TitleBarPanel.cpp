// src/ui/shell — TitleBarPanel implementation + titleActions slot registration.
#include "mm/ui/shell/TitleBarPanel.h"

#include "mm/app/PanelSlot.h"
#include "mm/app/RegisterFeature.h"
#include "mm/app/ShellModel.h"
#include "mm/ui/palette/StudioLookAndFeel.h"

#include <cstdio>

namespace mm::ui::shell
{

TitleBarPanel::TitleBarPanel()
{
    setComponentID("ui-shell-title-bar");

    auto setupBtn = [this](juce::TextButton& b, const char* cid, std::function<void()> cb)
    {
        b.setComponentID(cid);
        b.onClick = std::move(cb);
        addAndMakeVisible(b);
    };

    setupBtn(btnToggleSidebar_, "ui-btn-toggle-sidebar", [this]
    {
        if (auto* sw = dynamic_cast<app::ShellWindow*>(getTopLevelComponent()))
        {
            sw->toggleLeftPaneCollapsed();
            syncFromState();
        }
    });
    setupBtn(btnAnalyzeFolder_, "am-btn-analyze-folder", [this] { openFolderPicker(); });
    setupBtn(btnAnalyzeFiles_,  "am-btn-analyze-files",  [this] { openFilesPicker(); });
    setupBtn(btnNewAlbum_,      "wf-btn-new-album",      [] { AppController::instance().createNewAlbum({}); });
    setupBtn(btnAddTracks_,     "wf-btn-add-tracks",     [this] { openAddTracksPicker(); });
    setupBtn(btnRefresh_,       "am-btn-refresh",        [] { AppController::instance().refreshCurrentAlbum(); });
    setupBtn(btnExportHtml_,    "wf-btn-export-html",    [this] { openExportHtmlDialog(); });
    setupBtn(btnExportZip_,     "wf-btn-export-zip",     [this] { openExportZipDialog(); });
    setupBtn(btnCopyReport_,    "wf-btn-copy-report",    [] { AppController::instance().copySpotReportText(); });
    setupBtn(btnCloudStatus_,   "wf-btn-cloud-status",   [] { AppController::instance().syncCurrentAlbumToCloud(); });

    setupBtn(btnTargetDisplay_, "cc-target-display", [this]
    {
        editingTarget_ = true;
        const auto& s = AppController::instance().snapshot().stats;
        char buf[32];
        std::snprintf(buf, sizeof(buf), "%.1f", s.hasCustomTarget ? s.customTargetLufs : s.meanIntegratedLufs);
        targetEditor_.setText(buf, false);
        targetEditor_.setVisible(true);
        targetEditor_.grabKeyboardFocus();
        targetEditor_.selectAll();
        resized();
    });

    targetEditor_.setComponentID("cc-target-editor");
    targetEditor_.setMultiLine(false);
    targetEditor_.setReturnKeyStartsNewLine(false);
    targetEditor_.onReturnKey = [this]
    {
        const auto res = AppController::instance().setCustomTarget(targetEditor_.getText().toStdString());
        if (res.ok)
        {
            editingTarget_ = false;
            targetEditor_.setVisible(false);
        }
        resized();
    };
    targetEditor_.onEscapeKey = [this]
    {
        editingTarget_ = false;
        targetEditor_.setVisible(false);
        resized();
    };
    addChildComponent(targetEditor_);

    setupBtn(btnTargetReset_, "cc-target-reset", [this]
    {
        editingTarget_ = false;
        targetEditor_.setVisible(false);
        AppController::instance().resetCustomTarget();
    });

    lblSpread_.setComponentID("am-album-spread");
    lblSpread_.setJustificationType(juce::Justification::centredLeft);
    addAndMakeVisible(lblSpread_);

    lblMixedChip_.setComponentID("am-chip-mixed-formats");
    lblMixedChip_.setText("MIXED FORMATS", juce::dontSendNotification);
    lblMixedChip_.setJustificationType(juce::Justification::centred);
    addChildComponent(lblMixedChip_);

    lblTargetError_.setComponentID("cc-target-error");
    lblTargetError_.setJustificationType(juce::Justification::centredLeft);
    addChildComponent(lblTargetError_);

    setupBtn(btnAbExclude_, "cc-ab-exclude-toggle", [] { AppController::instance().toggleAbExcludeOff(); });
    setupBtn(chipLoud_,     "cc-chip-loud",         [] { AppController::instance().toggleFilterLoud(); });
    setupBtn(chipQuiet_,    "cc-chip-quiet",        [] { AppController::instance().toggleFilterQuiet(); });
    setupBtn(chipClip_,     "cc-chip-clip",         [] { AppController::instance().toggleFilterClip(); });

    // M3 shape roles: Filter Chips use 8dp rounded shape; Outlined secondary controls get hairline borders
    for (auto* chip : { &btnToggleSidebar_, &btnTargetDisplay_, &btnAbExclude_, &chipLoud_, &chipQuiet_, &chipClip_, &btnCloudStatus_ })
        chip->getProperties().set("mmShape", "chip");
    for (auto* outBtn : { &btnExportHtml_, &btnExportZip_, &btnCopyReport_, &btnViews_, &btnTheme_, &btnZoomOut_, &btnZoomReset_, &btnZoomIn_ })
        outBtn->getProperties().set("mmOutlined", true);

    setupBtn(btnViews_, "vz-btn-views", [this] { showViewsPopup(); });

    paletteBox_.setComponentID("vz-palette-picker");
    int itemId = 1;
    for (const auto& p : palette::stockPalettes())
        paletteBox_.addItem(p.displayName, itemId++);
    // EC-VZ-03: disabled Custom (Pro) entry
    paletteBox_.addSeparator();
    paletteBox_.addItem(palette::kCustomPaletteLabel, 99);
    paletteBox_.setItemEnabled(99, false);
    paletteBox_.setTooltip(palette::kCustomPaletteTooltip);
    paletteBox_.onChange = [this]
    {
        const int sel = paletteBox_.getSelectedId();
        if (sel >= 1 && sel <= static_cast<int>(palette::stockPalettes().size()))
            AppController::instance().setPalette(palette::stockPalettes()[static_cast<std::size_t>(sel - 1)].id);
    };
    addAndMakeVisible(paletteBox_);

    setupBtn(btnTheme_,     "vz-theme-toggle", [] { AppController::instance().toggleThemeMode(); });
    setupBtn(btnZoomOut_,   "vz-zoom-out",     [] { AppController::instance().zoomOut(); });
    setupBtn(btnZoomReset_, "vz-zoom-reset",   [] { AppController::instance().zoomReset(); });
    setupBtn(btnZoomIn_,    "vz-zoom-in",      [] { AppController::instance().zoomIn(); });

    AppController::instance().addListener(this);
    syncFromState();
}

TitleBarPanel::~TitleBarPanel()
{
    AppController::instance().removeListener(this);
}

void TitleBarPanel::parentHierarchyChanged()
{
    if (auto* sw = dynamic_cast<app::ShellWindow*>(getTopLevelComponent()))
    {
        const float scale = AppController::instance().zoomScale();
        if (std::abs(sw->uiScaleFactor() - scale) > 0.001f)
            sw->setUiScaleFactor(scale);
    }
}

void TitleBarPanel::onAppStateChanged()
{
    syncFromState();
    repaint();
}

void TitleBarPanel::syncFromState()
{
    const auto& ctrl = AppController::instance();
    const auto& pal = ctrl.paletteTokens();
    palette::installGlobalStudioLookAndFeel(pal);
    const auto& snap = ctrl.snapshot();
    const auto& s = snap.stats;

    auto styleButton = [&](juce::TextButton& b, juce::Colour bg, juce::Colour fg)
    {
        b.setColour(juce::TextButton::buttonColourId, bg);
        b.setColour(juce::TextButton::textColourOffId, fg);
        b.setColour(juce::TextButton::textColourOnId, fg);
    };

    // M3 Button Hierarchy:
    // - Primary Filled Pill (Analyze Folder): primary + onPrimary
    // - Tonal Pills (Files, +Tracks, Refresh): secondaryContainer + onSecondaryContainer
    // - Outlined Pills (Export, Copy, Views, Theme, Zoom): surfaceContainer + onSurface
    const bool sidebarOpen = [this]() -> bool
    {
        if (auto* sw = dynamic_cast<app::ShellWindow*>(getTopLevelComponent()))
            return !sw->isLeftPaneCollapsed();
        return false;
    }();
    btnToggleSidebar_.setButtonText(sidebarOpen ? "Library v" : "Library >");
    styleButton(btnToggleSidebar_,
                sidebarOpen ? pal.primaryContainer : pal.bgSurface,
                sidebarOpen ? pal.onPrimaryContainer : pal.textPrimary);

    styleButton(btnAnalyzeFolder_, pal.accent, pal.onAccent);

    for (auto* b : { &btnAnalyzeFiles_, &btnNewAlbum_, &btnAddTracks_, &btnRefresh_, &btnTargetReset_ })
        styleButton(*b, pal.secondaryContainer, pal.onSecondaryContainer);

    for (auto* b : { &btnExportHtml_, &btnExportZip_, &btnCopyReport_, &btnViews_, &btnTheme_,
                     &btnZoomOut_, &btnZoomReset_, &btnZoomIn_ })
        styleButton(*b, pal.bgSurface, pal.textPrimary);

    const auto eff = ctrl.effectiveAlbumStorage();
    const auto albLoc = ctrl.currentAlbumCloudLocation();
    if (eff.cloudEnabled && eff.provider != release::CloudProvider::none)
    {
        juce::String label = "Sync: " + release::cloudProviderDisplayName(eff.provider);
        if (eff.isCustom && !albLoc.subfolder.empty())
            label += " / " + juce::String::fromUTF8(albLoc.subfolder.c_str());
        else if (eff.isCustom)
            label += "*";
        btnCloudStatus_.setButtonText(label);
        btnCloudStatus_.setTooltip(juce::String::fromUTF8(eff.targetFolder.c_str()));
        styleButton(btnCloudStatus_, pal.primaryContainer, pal.onPrimaryContainer);
    }
    else if (eff.isCustom)
    {
        btnCloudStatus_.setButtonText("Local: Custom");
        btnCloudStatus_.setTooltip(juce::String::fromUTF8(eff.targetFolder.c_str()));
        styleButton(btnCloudStatus_, pal.secondaryContainer, pal.onSecondaryContainer);
    }
    else
    {
        btnCloudStatus_.setButtonText("Storage: Local");
        btnCloudStatus_.setTooltip(juce::String::fromUTF8(eff.storageRoot.c_str()));
        styleButton(btnCloudStatus_, pal.bgSurface, pal.textMuted);
    }

    if (ctrl.hasOpenAlbum() && (s.valid || s.hasCustomTarget))
    {
        char buf[64];
        if (s.hasCustomTarget)
            std::snprintf(buf, sizeof(buf), "Target: %.2f LUFS*", s.customTargetLufs);
        else
            std::snprintf(buf, sizeof(buf), "Avg: %.2f LUFS", s.meanIntegratedLufs);
        btnTargetDisplay_.setButtonText(buf);

        char spBuf[48];
        if (s.valid)
            std::snprintf(spBuf, sizeof(spBuf), "Spread %.1f LU  (%d/%d)",
                          s.spreadLu, s.includedTracks, s.totalTracks);
        else
            std::snprintf(spBuf, sizeof(spBuf), "All excluded (n/a)");
        lblSpread_.setText(spBuf, juce::dontSendNotification);
    }
    else
    {
        btnTargetDisplay_.setButtonText("Avg: -- LUFS");
        lblSpread_.setText("Drop an album folder to start", juce::dontSendNotification);
    }

    styleButton(btnTargetDisplay_,
                s.hasCustomTarget ? pal.primaryContainer : pal.bgSurface,
                s.hasCustomTarget ? pal.onPrimaryContainer : pal.textPrimary);
    btnTargetReset_.setVisible(s.hasCustomTarget);

    lblSpread_.setColour(juce::Label::textColourId, pal.textMuted);
    lblSpread_.setFont(palette::studioFont(12.2f, false));
    lblMixedChip_.setVisible(snap.hasMixedFormats);
    lblMixedChip_.setColour(juce::Label::backgroundColourId, pal.waveHot.withAlpha(0.20f));
    lblMixedChip_.setColour(juce::Label::textColourId, pal.waveHot);
    lblMixedChip_.setFont(palette::studioFont(10.5f, true));

    const bool hasErr = !ctrl.lastTargetError().empty();
    lblTargetError_.setVisible(hasErr);
    lblTargetError_.setText(ctrl.lastTargetError(), juce::dontSendNotification);
    lblTargetError_.setColour(juce::Label::textColourId, pal.waveClip);

    btnAbExclude_.setButtonText(snap.abExcludeOff ? "Excl: B (OFF)" : "Excl: A (ON)");
    styleButton(btnAbExclude_,
                snap.abExcludeOff ? pal.primaryContainer : pal.bgSurface,
                snap.abExcludeOff ? pal.onPrimaryContainer : pal.textPrimary);

    const auto& c = ctrl.alertCounts();
    chipLoud_.setButtonText("Loud " + juce::String(c.loud));
    chipQuiet_.setButtonText("Quiet " + juce::String(c.quiet));
    chipClip_.setButtonText("Clip " + juce::String(c.clip));

    // M3 Filter Chips: selected uses solid semantic fill + high-contrast ink; unselected uses subtle tonal container
    styleButton(chipLoud_,
                ctrl.filterLoud() ? pal.chipLoud : pal.chipLoud.withAlpha(0.12f),
                ctrl.filterLoud() ? juce::Colours::black : pal.chipLoud);
    styleButton(chipQuiet_,
                ctrl.filterQuiet() ? pal.chipQuiet : pal.chipQuiet.withAlpha(0.12f),
                ctrl.filterQuiet() ? juce::Colours::black : pal.chipQuiet);
    styleButton(chipClip_,
                ctrl.filterClip() ? pal.chipClip : pal.chipClip.withAlpha(0.12f),
                ctrl.filterClip() ? juce::Colours::white : pal.chipClip);

    const auto& stock = palette::stockPalettes();
    int selectedItemId = 1;
    for (std::size_t i = 0; i < stock.size(); ++i)
    {
        if (stock[i].id == pal.id)
        {
            selectedItemId = static_cast<int>(i) + 1;
            break;
        }
    }
    paletteBox_.setSelectedId(selectedItemId, juce::dontSendNotification);
    btnTheme_.setButtonText(pal.mode == palette::ThemeMode::dark ? "Dark" : "Light");
    btnZoomReset_.setButtonText(juce::String(ctrl.zoomPercent()) + "%");

    if (auto* sw = dynamic_cast<app::ShellWindow*>(getTopLevelComponent()))
    {
        if (std::abs(sw->uiScaleFactor() - ctrl.zoomScale()) > 0.001f)
            sw->setUiScaleFactor(ctrl.zoomScale());
    }

    resized();
}

void TitleBarPanel::paint(juce::Graphics& g)
{
    const auto& pal = AppController::instance().paletteTokens();
    const auto b = getLocalBounds().toFloat();

    // Seamless ambient window gradient + M3 surfaceContainerLow veil
    palette::paintStudioBackdrop(g, *this, pal, 0.24f);

    g.setColour(pal.borderSubtle);
    g.drawLine(0.0f, b.getBottom() - 1.0f, b.getWidth(), b.getBottom() - 1.0f, 1.0f);
}

void TitleBarPanel::resized()
{
    auto r = getLocalBounds().reduced(12, 8);
    auto top = r.removeFromTop(30);

    btnToggleSidebar_.setBounds(top.removeFromLeft(78));  top.removeFromLeft(6);
    btnAnalyzeFolder_.setBounds(top.removeFromLeft(108)); top.removeFromLeft(5);
    btnAnalyzeFiles_.setBounds(top.removeFromLeft(46));   top.removeFromLeft(5);
    btnNewAlbum_.setBounds(top.removeFromLeft(80));       top.removeFromLeft(5);
    btnAddTracks_.setBounds(top.removeFromLeft(68));      top.removeFromLeft(5);
    btnRefresh_.setBounds(top.removeFromLeft(62));        top.removeFromLeft(8);
    btnExportHtml_.setBounds(top.removeFromLeft(82));     top.removeFromLeft(5);
    btnExportZip_.setBounds(top.removeFromLeft(78));      top.removeFromLeft(5);
    btnCopyReport_.setBounds(top.removeFromLeft(84));

    // Right side: M3 Zoom cluster + Theme + Palette + Views
    btnZoomIn_.setBounds(top.removeFromRight(26));        top.removeFromRight(3);
    btnZoomReset_.setBounds(top.removeFromRight(46));     top.removeFromRight(3);
    btnZoomOut_.setBounds(top.removeFromRight(26));       top.removeFromRight(8);
    btnTheme_.setBounds(top.removeFromRight(52));         top.removeFromRight(5);
    paletteBox_.setBounds(top.removeFromRight(126));      top.removeFromRight(5);
    btnViews_.setBounds(top.removeFromRight(56));

    r.removeFromTop(8);
    auto bot = r.removeFromTop(26);
    if (editingTarget_)
    {
        btnTargetDisplay_.setBounds({});
        targetEditor_.setBounds(bot.removeFromLeft(138));
    }
    else
    {
        btnTargetDisplay_.setBounds(bot.removeFromLeft(138));
    }
    bot.removeFromLeft(6);
    if (btnTargetReset_.isVisible())
    {
        btnTargetReset_.setBounds(bot.removeFromLeft(54));
        bot.removeFromLeft(8);
    }
    lblSpread_.setBounds(bot.removeFromLeft(180));
    bot.removeFromLeft(8);
    if (lblMixedChip_.isVisible())
    {
        lblMixedChip_.setBounds(bot.removeFromLeft(102));
        bot.removeFromLeft(8);
    }
    btnAbExclude_.setBounds(bot.removeFromLeft(102));     bot.removeFromLeft(8);
    chipLoud_.setBounds(bot.removeFromLeft(70));          bot.removeFromLeft(5);
    chipQuiet_.setBounds(bot.removeFromLeft(72));         bot.removeFromLeft(5);
    chipClip_.setBounds(bot.removeFromLeft(66));          bot.removeFromLeft(8);
    btnCloudStatus_.setBounds(bot.removeFromRight(185));
    if (lblTargetError_.isVisible())
        lblTargetError_.setBounds(bot);
}

void TitleBarPanel::showViewsPopup()
{
    const auto& vc = AppController::instance().visibleColumns();
    juce::PopupMenu menu;
    menu.addItem(1,  "Integrated LUFS", true, vc.lufs);
    menu.addItem(2,  "Gain Offset",     true, vc.gain);
    menu.addItem(11, "Genre",           true, vc.genre);
    menu.addItem(12, "vs Genre Avg",    true, vc.genreDelta);
    menu.addItem(3,  "True Peak (dBTP)",true, vc.truePeak);
    menu.addItem(4,  "LRA",             true, vc.lra);
    menu.addItem(5,  "PSR",             true, vc.psr);
    menu.addSeparator();
    menu.addItem(6,  "Sub (20-60 Hz)",      true, vc.sub);
    menu.addItem(7,  "Bass (60-250 Hz)",    true, vc.bass);
    menu.addItem(8,  "Low-Mid (250-2k)",    true, vc.lowMid);
    menu.addItem(9,  "High-Mid (2k-6k)",    true, vc.highMid);
    menu.addItem(10, "High (6k-20k)",       true, vc.high);

    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&btnViews_),
                       [vc](int r)
    {
        auto& ctrl = AppController::instance();
        switch (r)
        {
            case 1:  ctrl.setColumnVisible("lufs", !vc.lufs); break;
            case 2:  ctrl.setColumnVisible("gain", !vc.gain); break;
            case 3:  ctrl.setColumnVisible("tp", !vc.truePeak); break;
            case 4:  ctrl.setColumnVisible("lra", !vc.lra); break;
            case 5:  ctrl.setColumnVisible("psr", !vc.psr); break;
            case 6:  ctrl.setColumnVisible("sub", !vc.sub); break;
            case 7:  ctrl.setColumnVisible("bass", !vc.bass); break;
            case 8:  ctrl.setColumnVisible("lowmid", !vc.lowMid); break;
            case 9:  ctrl.setColumnVisible("highmid", !vc.highMid); break;
            case 10: ctrl.setColumnVisible("high", !vc.high); break;
            case 11: ctrl.setColumnVisible("genre", !vc.genre); break;
            case 12: ctrl.setColumnVisible("genredelta", !vc.genreDelta); break;
            default: break;
        }
    });
}

void TitleBarPanel::openFolderPicker()
{
    fileChooser_ = std::make_unique<juce::FileChooser>("Select Album or Discography Folder");
    fileChooser_->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                              [](const juce::FileChooser& fc)
    {
        const auto f = fc.getResult();
        if (f.exists())
            AppController::instance().analyzePaths({ f.getFullPathName().toStdString() });
    });
}

void TitleBarPanel::openFilesPicker()
{
    fileChooser_ = std::make_unique<juce::FileChooser>("Select Audio Files", juce::File{}, "*.wav;*.aiff;*.aif;*.flac;*.mp3");
    fileChooser_->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles
                                  | juce::FileBrowserComponent::canSelectMultipleItems,
                              [](const juce::FileChooser& fc)
    {
        std::vector<std::string> paths;
        for (const auto& f : fc.getResults())
            paths.push_back(f.getFullPathName().toStdString());
        if (!paths.empty())
            AppController::instance().analyzePaths(paths);
    });
}

void TitleBarPanel::openAddTracksPicker()
{
    fileChooser_ = std::make_unique<juce::FileChooser>("Add Tracks or Folder to Open Album");
    fileChooser_->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles
                                  | juce::FileBrowserComponent::canSelectDirectories
                                  | juce::FileBrowserComponent::canSelectMultipleItems,
                              [](const juce::FileChooser& fc)
    {
        std::vector<std::string> paths;
        for (const auto& f : fc.getResults())
            paths.push_back(f.getFullPathName().toStdString());
        if (!paths.empty())
            AppController::instance().addTracksToCurrentAlbum(paths);
    });
}

void TitleBarPanel::openExportHtmlDialog()
{
    fileChooser_ = std::make_unique<juce::FileChooser>("Export Interactive Spot Report (.html)", juce::File{}, "*.html");
    fileChooser_->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles,
                              [](const juce::FileChooser& fc)
    {
        auto f = fc.getResult();
        if (f != juce::File{})
        {
            if (!f.hasFileExtension(".html"))
                f = f.withFileExtension(".html");
            AppController::instance().exportSpotReportHtml(f.getFullPathName().toStdString());
        }
    });
}

void TitleBarPanel::openExportZipDialog()
{
    const auto& snap = AppController::instance().snapshot();
    const juce::String defName = snap.name.empty() ? "ReleaseAlbum.zip"
                                                   : (juce::String::fromUTF8(snap.name.c_str()) + "_Release.zip");
    const juce::File startDir(juce::String::fromUTF8(AppController::instance().effectiveStorageRoot().c_str()));
    fileChooser_ = std::make_unique<juce::FileChooser>("Export Release Album ZIP (.zip)",
                                                       startDir.getChildFile(defName), "*.zip");
    fileChooser_->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles,
                              [](const juce::FileChooser& fc)
    {
        auto f = fc.getResult();
        if (f != juce::File{})
        {
            if (!f.hasFileExtension(".zip"))
                f = f.withFileExtension(".zip");
            AppController::instance().exportCurrentAlbumZip(f.getFullPathName().toStdString());
        }
    });
}

namespace
{
void registerTitleBarPanel()
{
    app::PanelSlotRegistry::instance().registerPanel({
        "ui-shell-title-bar",
        app::PanelSlot::titleActions,
        "Title & Actions Bar",
        [] { return std::make_unique<TitleBarPanel>(); },
    });
}
MM_REGISTER_FEATURE(registerTitleBarPanel)
} // namespace

} // namespace mm::ui::shell
