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
    setupBtn(btnAddTracks_,     "wf-btn-add-tracks",     [this] { showAddTracksMenu(); });
    setupBtn(btnRefresh_,       "am-btn-refresh",        [] { AppController::instance().refreshCurrentAlbum(); });
    setupBtn(btnExportMenu_,    "wf-btn-export-menu",    [this] { showExportMenu(); });
    setupBtn(btnCloudStatus_,   "wf-btn-cloud-status",   [] { AppController::instance().syncCurrentAlbumToCloud(); });

    // Keep secondary/legacy action buttons mounted (hidden from top chrome, reachable via menus & E2E tests)
    auto setupHiddenBtn = [this](juce::TextButton& b, const char* cid, std::function<void()> cb)
    {
        b.setComponentID(cid);
        b.onClick = std::move(cb);
        addChildComponent(b);
    };
    setupHiddenBtn(btnAnalyzeFolder_, "am-btn-analyze-folder", [this] { openFolderPicker(); });
    setupHiddenBtn(btnAnalyzeFiles_,  "am-btn-analyze-files",  [this] { openFilesPicker(); });
    setupHiddenBtn(btnNewAlbum_,      "wf-btn-new-album",      [] { AppController::instance().createNewAlbum({}); });
    setupHiddenBtn(btnExportHtml_,    "wf-btn-export-html",    [this] { openExportHtmlDialog(); });
    setupHiddenBtn(btnExportZip_,     "wf-btn-export-zip",     [this] { openExportZipDialog(); });
    setupHiddenBtn(btnCopyReport_,    "wf-btn-copy-report",    [] { AppController::instance().copySpotReportText(); });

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
    for (auto* outBtn : { &btnRefresh_, &btnExportMenu_, &btnExportHtml_, &btnExportZip_, &btnCopyReport_, &btnViews_, &btnTheme_, &btnZoomOut_, &btnZoomReset_, &btnZoomIn_ })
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

    btnAddTracks_.setButtonText("+ Add Tracks v");
    styleButton(btnAddTracks_, pal.accent, pal.onAccent);
    styleButton(btnAnalyzeFolder_, pal.accent, pal.onAccent);

    for (auto* b : { &btnAnalyzeFiles_, &btnNewAlbum_, &btnTargetReset_ })
        styleButton(*b, pal.secondaryContainer, pal.onSecondaryContainer);

    for (auto* b : { &btnRefresh_, &btnExportMenu_, &btnExportHtml_, &btnExportZip_, &btnCopyReport_,
                     &btnViews_, &btnTheme_, &btnZoomOut_, &btnZoomReset_, &btnZoomIn_ })
        styleButton(*b, pal.secondaryContainer, pal.textPrimary);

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
    const auto& ctrl = AppController::instance();
    const auto& pal = ctrl.paletteTokens();
    const auto& snap = ctrl.snapshot();
    const auto& s = snap.stats;

    palette::paintStudioBackdrop(g, *this, pal, 0.0f);

    // 1. Floating Command Header bar (top 54px)
    if (!headerBarBounds_.isEmpty())
    {
        const auto hb = headerBarBounds_.toFloat();
        g.setColour(pal.bgPanel);
        g.fillRect(hb);
        g.setColour(pal.borderSubtle);
        g.drawLine(0.0f, hb.getBottom() - 1.0f, hb.getWidth(), hb.getBottom() - 1.0f, 1.0f);

        // Brand / Album Cover gradient square emblem (Concept B v2)
        const auto emblem = juce::Rectangle<float>(16.0f, hb.getCentreY() - 16.0f, 32.0f, 32.0f);
        juce::ColourGradient eg(juce::Colour(0xff6366f1), emblem.getX(), emblem.getY(),
                                pal.accent, emblem.getRight(), emblem.getBottom(), false);
        g.setGradientFill(eg);
        g.fillRoundedRectangle(emblem, 8.0f);

        // Mini waveform bars inside emblem
        g.setColour(juce::Colours::white.withAlpha(0.92f));
        const float barHeights[4] = { 8.0f, 15.0f, 11.0f, 17.0f };
        for (int i = 0; i < 4; ++i)
            g.fillRoundedRectangle(emblem.getX() + 7.0f + i * 5.0f, emblem.getBottom() - 7.0f - barHeights[i], 2.5f, barHeights[i], 1.0f);

        // Album Title + subtitle
        const juce::String albumTitle = snap.name.empty() ? "MasterMultiTracks"
                                                          : juce::String::fromUTF8(snap.name.c_str());
        double totalSec = 0.0;
        for (const auto& tr : snap.tracks)
            totalSec += std::max(0.0, tr.full.durationSeconds);
        const int totMin = static_cast<int>(totalSec) / 60;
        const int totRem = static_cast<int>(totalSec) % 60;
        char metaBuf[96];
        if (snap.tracks.empty())
            std::snprintf(metaBuf, sizeof(metaBuf), "Drop folder or click + Add Tracks");
        else
            std::snprintf(metaBuf, sizeof(metaBuf), "%zu Tracks  |  %d:%02d  |  Offline Studio",
                          snap.tracks.size(), totMin, totRem);

        const auto titleRect = juce::Rectangle<int>(58, 7, 236, 20);
        const auto subRect   = juce::Rectangle<int>(58, 27, 236, 16);
        g.setColour(pal.textPrimary);
        g.setFont(palette::studioFont(14.0f, true));
        g.drawText(albumTitle, titleRect, juce::Justification::centredLeft, true);
        g.setColour(pal.textMuted);
        g.setFont(palette::studioMonoFont(10.0f, false));
        g.drawText(metaBuf, subRect, juce::Justification::centredLeft, true);
    }

    // 2. Floating Album Health Hero Card (Concept B v2)
    if (!heroCardBounds_.isEmpty() && heroCardBounds_.getHeight() >= 44)
    {
        const auto hc = heroCardBounds_.toFloat();
        g.setColour(pal.bgSurface);
        g.fillRoundedRectangle(hc, 12.0f);
        g.setColour(pal.border);
        g.drawRoundedRectangle(hc, 12.0f, 1.0f);

        juce::Graphics::ScopedSaveState clipHero(g);
        g.reduceClipRegion(heroCardBounds_.reduced(2, 2));

        const int hy = heroCardBounds_.getY();
        const int hh = heroCardBounds_.getHeight();
        const bool showSub = (hh >= 62);
        const int eyeY = hy + (showSub ? 7 : 5);
        const int valY = hy + (showSub ? 22 : 19);
        const int subY = hy + 46;

        // Telemetry column 1 eyebrow: ALBUM TARGET
        auto col1 = juce::Rectangle<int>(heroCardBounds_.getX() + 18, eyeY, 178, 13);
        g.setColour(pal.textMuted);
        g.setFont(palette::studioMonoFont(9.0f, true));
        g.drawText(s.hasCustomTarget ? "CUSTOM TARGET (CLICK TO EDIT)" : "ALBUM TARGET (CLICK TO EDIT)",
                   col1, juce::Justification::centredLeft);

        // Telemetry column 2: LOUDNESS SPREAD
        const int col2X = heroCardBounds_.getX() + 216;
        g.setColour(pal.textMuted);
        g.setFont(palette::studioMonoFont(9.0f, true));
        g.drawText("LOUDNESS SPREAD", col2X, eyeY, 130, 13, juce::Justification::centredLeft);

        char spBuf[32];
        if (s.includedTracks > 0)
            std::snprintf(spBuf, sizeof(spBuf), "+/- %.1f LU", s.spreadLu * 0.5);
        else
            std::snprintf(spBuf, sizeof(spBuf), "-- LU");
        g.setColour(pal.textPrimary);
        g.setFont(palette::studioMonoFont(16.0f, true));
        g.drawText(spBuf, col2X, valY, 130, 22, juce::Justification::centredLeft);

        if (showSub)
        {
            char incBuf[48];
            std::snprintf(incBuf, sizeof(incBuf), "%d included  |  %d excl.", s.includedTracks, s.excludedTracks);
            g.setColour(pal.textMuted);
            g.setFont(palette::studioFont(10.0f, false));
            g.drawText(incBuf, col2X, subY, 148, 14, juce::Justification::centredLeft);
        }

        // Telemetry column 3: CONSISTENCY SCORE
        const int col3X = heroCardBounds_.getX() + 372;
        int cleanTracks = 0;
        int flaggedTracks = 0;
        for (const auto& tr : snap.tracks)
        {
            if (tr.excluded || tr.missing) continue;
            const auto* al = ctrl.alertsForTrack(tr.trackId);
            const bool hasAlert = (al != nullptr) && al->hasAnyActiveChip();
            if (hasAlert) ++flaggedTracks;
            else ++cleanTracks;
        }
        const int totalActive = cleanTracks + flaggedTracks;
        const int score = totalActive > 0 ? static_cast<int>(std::llround(100.0 * static_cast<double>(cleanTracks) / static_cast<double>(totalActive))) : 100;

        g.setColour(pal.textMuted);
        g.setFont(palette::studioMonoFont(9.0f, true));
        g.drawText("CONSISTENCY SCORE", col3X, eyeY, 140, 13, juce::Justification::centredLeft);

        g.setColour(pal.spectrumAlbumMean);
        g.setFont(palette::studioMonoFont(16.0f, true));
        g.drawText(totalActive > 0 ? (juce::String(score) + " / 100") : "-- / 100",
                   col3X, valY, 140, 22, juce::Justification::centredLeft);

        if (showSub)
        {
            g.setColour(pal.textMuted);
            g.setFont(palette::studioFont(10.0f, false));
            const juce::String scoreSub = (totalActive == 0) ? "No tracks loaded"
                                        : (flaggedTracks == 0 ? "All tracks on target"
                                                              : (juce::String(flaggedTracks) + (flaggedTracks == 1 ? " track needs attention" : " tracks need attention")));
            g.drawText(scoreSub, col3X, subY, 160, 14, juce::Justification::centredLeft);
        }
    }
}

void TitleBarPanel::resized()
{
    auto full = getLocalBounds();

    // Top 54px Floating Command Header
    headerBarBounds_ = full.removeFromTop(54);
    auto top = headerBarBounds_.reduced(16, 11);

    // Leave space for painted Album Emblem + Title on left (286px)
    top.removeFromLeft(286);
    btnToggleSidebar_.setBounds(top.removeFromLeft(80));  top.removeFromLeft(8);
    btnViews_.setBounds(top.removeFromLeft(58));          top.removeFromLeft(6);
    paletteBox_.setBounds(top.removeFromLeft(116));       top.removeFromLeft(6);
    btnTheme_.setBounds(top.removeFromLeft(50));          top.removeFromLeft(8);
    btnZoomOut_.setBounds(top.removeFromLeft(24));        top.removeFromLeft(2);
    btnZoomReset_.setBounds(top.removeFromLeft(44));      top.removeFromLeft(2);
    btnZoomIn_.setBounds(top.removeFromLeft(24));

    // Right side primary CTA cluster (Concept B v2 — + Add Tracks prompts Files vs Entire Folder)
    btnAddTracks_.setBounds(top.removeFromRight(118));  top.removeFromRight(6);
    btnExportMenu_.setBounds(top.removeFromRight(84));  top.removeFromRight(6);
    btnRefresh_.setBounds(top.removeFromRight(68));
    btnAnalyzeFolder_.setBounds({});

    // Bottom zone: Floating Album Health Hero Card
    heroCardBounds_ = full.reduced(16, 6);
    auto heroInner = heroCardBounds_.reduced(16, 6);

    // Target LUFS button sits cleanly inside Column 1 under the "ALBUM TARGET" eyebrow
    const int targetBtnH = std::min(28, std::max(22, heroCardBounds_.getHeight() - 32));
    auto col1Target = juce::Rectangle<int>(heroCardBounds_.getX() + 18, heroCardBounds_.getY() + 23, 134, targetBtnH);
    if (editingTarget_)
    {
        btnTargetDisplay_.setBounds({});
        targetEditor_.setBounds(col1Target);
    }
    else
    {
        btnTargetDisplay_.setBounds(col1Target);
    }
    if (btnTargetReset_.isVisible())
        btnTargetReset_.setBounds(col1Target.getRight() + 4, col1Target.getY() + 1, 46, targetBtnH - 2);

    // Keep lblSpread_ out of the visual way (spread is painted cleanly in Hero Col 2)
    lblSpread_.setBounds({});

    // Right side of Hero Card: vertically centered Alert Filter Pills + Excl A/B + Cloud + Mixed
    auto rightRow = heroInner.withSizeKeepingCentre(heroInner.getWidth(), std::min(28, heroInner.getHeight()));
    btnCloudStatus_.setBounds(rightRow.removeFromRight(136)); rightRow.removeFromRight(6);
    chipClip_.setBounds(rightRow.removeFromRight(66));        rightRow.removeFromRight(5);
    chipQuiet_.setBounds(rightRow.removeFromRight(70));       rightRow.removeFromRight(5);
    chipLoud_.setBounds(rightRow.removeFromRight(68));        rightRow.removeFromRight(8);
    btnAbExclude_.setBounds(rightRow.removeFromRight(92));    rightRow.removeFromRight(6);
    if (lblMixedChip_.isVisible())
        lblMixedChip_.setBounds(rightRow.removeFromRight(98));

    if (lblTargetError_.isVisible())
        lblTargetError_.setBounds(heroCardBounds_.getX() + 18, heroCardBounds_.getBottom() - 16, 360, 14);
}

void TitleBarPanel::showAddTracksMenu()
{
    const bool hasOpen = AppController::instance().hasOpenAlbum();
    juce::PopupMenu m;
    m.addItem(1, hasOpen ? "Add Audio Tracks (Files)..." : "Select Audio Tracks (Files)...");
    m.addItem(2, hasOpen ? "Add Entire Folder..."        : "Select Entire Folder...");
    if (hasOpen)
    {
        m.addSeparator();
        m.addItem(3, "Open Folder as New Album...");
        m.addItem(4, "Create New Empty Album");
    }

    m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&btnAddTracks_),
                    [this](int r)
    {
        switch (r)
        {
            case 1: openAddTracksPicker(); break;
            case 2: openAddFolderPicker(); break;
            case 3: openFolderPicker(); break;
            case 4: AppController::instance().createNewAlbum({}); break;
            default: break;
        }
    });
}

void TitleBarPanel::showExportMenu()
{
    juce::PopupMenu m;
    m.addItem(1, "Export Interactive Spot Report (.html)");
    m.addItem(2, "Export Release Album (.zip)");
    m.addItem(3, "Copy Plain-Text Report to Clipboard");
    m.addSeparator();
    m.addItem(4, "Analyze Individual Files...");
    m.addItem(5, "Create New Empty Album");

    m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&btnExportMenu_),
                    [this](int r)
    {
        switch (r)
        {
            case 1: openExportHtmlDialog(); break;
            case 2: openExportZipDialog(); break;
            case 3: AppController::instance().copySpotReportText(); break;
            case 4: openFilesPicker(); break;
            case 5: AppController::instance().createNewAlbum({}); break;
            default: break;
        }
    });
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
    fileChooser_ = std::make_unique<juce::FileChooser>(
        "Select Audio Tracks", juce::File{}, "*.wav;*.aiff;*.aif;*.flac;*.mp3");
    fileChooser_->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles
                                  | juce::FileBrowserComponent::canSelectMultipleItems,
                              [](const juce::FileChooser& fc)
    {
        std::vector<std::string> paths;
        for (const auto& f : fc.getResults())
            paths.push_back(f.getFullPathName().toStdString());
        if (paths.empty())
            return;
        auto& ctrl = AppController::instance();
        if (ctrl.hasOpenAlbum())
            ctrl.addTracksToCurrentAlbum(paths);
        else
            ctrl.analyzePaths(paths);
    });
}

void TitleBarPanel::openAddFolderPicker()
{
    fileChooser_ = std::make_unique<juce::FileChooser>("Select Entire Album or Tracks Folder");
    fileChooser_->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                              [](const juce::FileChooser& fc)
    {
        const auto f = fc.getResult();
        if (!f.exists())
            return;
        auto& ctrl = AppController::instance();
        if (ctrl.hasOpenAlbum())
            ctrl.addTracksToCurrentAlbum({ f.getFullPathName().toStdString() });
        else
            ctrl.analyzePaths({ f.getFullPathName().toStdString() });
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
