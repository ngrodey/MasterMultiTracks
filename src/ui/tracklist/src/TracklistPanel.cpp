// src/ui/tracklist — TracklistPanel implementation + mainCenter slot registration.
#include "mm/ui/tracklist/TracklistPanel.h"

#include "mm/app/PanelSlot.h"
#include "mm/app/RegisterFeature.h"
#include "mm/ui/palette/Palette.h"
#include "mm/ui/palette/StudioLookAndFeel.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace mm::ui::tracklist
{
namespace
{
juce::String fmt1(double v)
{
    if (!std::isfinite(v) || v <= -199.0) return "--";
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%.1f", v);
    return buf;
}

juce::String fmtSigned1(double v)
{
    if (!std::isfinite(v) || v <= -199.0) return "--";
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%+.1f", v);
    return buf;
}
} // namespace

TracklistPanel::TracklistPanel()
{
    setComponentID("ui-tracklist-panel");

    // Mixed-folder prompt banner
    mixedPromptBox_.setComponentID("am-mixed-prompt");
    mixedPromptLabel_.setComponentID("am-mixed-prompt-text");
    mixedPromptLabel_.setText(scan::kMixedFolderMessage, juce::dontSendNotification);
    mixedPromptLabel_.setJustificationType(juce::Justification::centredLeft);
    mixedPromptBox_.addAndMakeVisible(mixedPromptLabel_);

    btnMixedAll_.setComponentID("am-mixed-analyze-all");
    btnMixedAll_.onClick = [] { shell::AppController::instance().resolveMixedFolderPrompt(scan::MixedFolderPolicy::analyzeAll); };
    mixedPromptBox_.addAndMakeVisible(btnMixedAll_);

    btnMixedLossless_.setComponentID("am-mixed-lossless-only");
    btnMixedLossless_.onClick = [] { shell::AppController::instance().resolveMixedFolderPrompt(scan::MixedFolderPolicy::losslessOnly); };
    mixedPromptBox_.addAndMakeVisible(btnMixedLossless_);

    btnMixedCancel_.setComponentID("am-mixed-cancel");
    btnMixedCancel_.onClick = [] { shell::AppController::instance().cancelMixedFolderPrompt(); };
    mixedPromptBox_.addAndMakeVisible(btnMixedCancel_);
    addChildComponent(mixedPromptBox_);

    // Sortable header bar
    headerBar_.setComponentID("vz-sort-header");
    auto wireSort = [this](juce::TextButton& b, const char* cid, albummodel::SortColumn col)
    {
        b.setComponentID(cid);
        b.getProperties().set("mmShape", "flat");
        b.onClick = [col]
        {
            auto& ctrl = shell::AppController::instance();
            const bool asc = (ctrl.sortColumn() == col) ? !ctrl.sortAscending() : true;
            ctrl.setSort(col, asc);
        };
        headerBar_.addAndMakeVisible(b);
    };
    wireSort(hdrName_,       "vz-sort-name",        albummodel::SortColumn::name);
    wireSort(hdrGenre_,      "vz-sort-genre",       albummodel::SortColumn::genre);
    wireSort(hdrLufs_,       "vz-sort-lufs",        albummodel::SortColumn::integrated);
    wireSort(hdrGain_,       "vz-sort-gain",        albummodel::SortColumn::gainOffset);
    wireSort(hdrGenreDelta_, "vz-sort-genre-delta", albummodel::SortColumn::genreDelta);
    wireSort(hdrTp_,         "vz-sort-tp",          albummodel::SortColumn::truePeak);
    wireSort(hdrLra_,     "vz-sort-lra",     albummodel::SortColumn::lra);
    wireSort(hdrPsr_,     "vz-sort-psr",     albummodel::SortColumn::psr);
    wireSort(hdrSub_,     "vz-sort-sub",     albummodel::SortColumn::bandSub);
    wireSort(hdrBass_,    "vz-sort-bass",    albummodel::SortColumn::bandBass);
    wireSort(hdrLowMid_,  "vz-sort-lowmid",  albummodel::SortColumn::bandLowMid);
    wireSort(hdrHighMid_, "vz-sort-highmid", albummodel::SortColumn::bandHighMid);
    wireSort(hdrHigh_,    "vz-sort-high",    albummodel::SortColumn::bandHigh);
    addAndMakeVisible(headerBar_);

    listBox_.setComponentID("vz-tracklist-rows");
    listBox_.setRowHeight(66);
    listBox_.setOpaque(false);
    addAndMakeVisible(listBox_);

    footerLabel_.setComponentID("am-failed-section");
    footerLabel_.setFont(palette::studioFont(11.5f, false));
    footerLabel_.setJustificationType(juce::Justification::centredLeft);
    addAndMakeVisible(footerLabel_);

    shell::AppController::instance().addListener(this);
    onAppStateChanged();
    startTimerHz(30); // smooth playhead refresh while playing
}

TracklistPanel::~TracklistPanel()
{
    stopTimer();
    shell::AppController::instance().removeListener(this);
}

void TracklistPanel::timerCallback()
{
    auto& ctrl = shell::AppController::instance();
    if (ctrl.player().isPlaying())
    {
        ctrl.player().tickHeadless(1.0 / 30.0);
        listBox_.repaint();
    }
}

void TracklistPanel::onAppStateChanged()
{
    const auto& ctrl = shell::AppController::instance();
    const auto& pal = ctrl.paletteTokens();

    visibleIndices_ = ctrl.visibleTrackIndices();
    listBox_.setColour(juce::ListBox::backgroundColourId, juce::Colours::transparentBlack);

    mixedPromptBox_.setVisible(ctrl.hasPendingMixedPrompt());
    mixedPromptLabel_.setColour(juce::Label::textColourId, pal.textPrimary);

    for (auto* b : { &hdrName_, &hdrGenre_, &hdrLufs_, &hdrGain_, &hdrGenreDelta_, &hdrTp_, &hdrLra_, &hdrPsr_,
                     &hdrSub_, &hdrBass_, &hdrLowMid_, &hdrHighMid_, &hdrHigh_ })
    {
        b->setColour(juce::TextButton::buttonColourId, pal.bgPanel);
        b->setColour(juce::TextButton::textColourOffId, pal.textMuted);
    }

    // Footer status + failed/skipped/missing summary
    juce::String foot = ctrl.statusMessage();
    if (!ctrl.lastFailedFiles().empty())
        foot += "  |  Failed: " + juce::String(static_cast<int>(ctrl.lastFailedFiles().size()));
    if (!ctrl.lastSkippedLossy().empty())
        foot += "  |  Skipped lossy: " + juce::String(static_cast<int>(ctrl.lastSkippedLossy().size()));
    if (ctrl.snapshot().stats.missingTracks > 0)
        foot += "  |  Missing: " + juce::String(ctrl.snapshot().stats.missingTracks);
    footerLabel_.setText(foot, juce::dontSendNotification);
    footerLabel_.setColour(juce::Label::textColourId, pal.textMuted);

    listBox_.updateContent();

    // Keep ListBox selection synced with AppController::selectedTrackId()
    for (int r = 0; r < static_cast<int>(visibleIndices_.size()); ++r)
    {
        if (ctrl.snapshot().tracks[visibleIndices_[static_cast<std::size_t>(r)]].trackId == ctrl.selectedTrackId())
        {
            listBox_.selectRow(r, false, true);
            break;
        }
    }

    resized();
    repaint();
}

TracklistPanel::ColumnLayout TracklistPanel::computeColumns(int width, int height) const
{
    const auto& vc = shell::AppController::instance().visibleColumns();
    ColumnLayout c;
    juce::Rectangle<int> row(0, 0, width, height);

    const int nameW = std::clamp(width / 6, 108, 176);
    c.name = row.removeFromLeft(nameW);

    const int chipsW = 108;
    c.chips = row.removeFromRight(chipsW);

    auto takeCol = [&](bool visible, int w) -> juce::Rectangle<int>
    {
        return visible ? row.removeFromRight(w) : juce::Rectangle<int>{};
    };

    c.high       = takeCol(vc.high,       42);
    c.highMid    = takeCol(vc.highMid,    42);
    c.lowMid     = takeCol(vc.lowMid,     42);
    c.bass       = takeCol(vc.bass,       44);
    c.sub        = takeCol(vc.sub,        44);
    c.psr        = takeCol(vc.psr,        42);
    c.lra        = takeCol(vc.lra,        42);
    c.tp         = takeCol(vc.truePeak,   46);
    c.genreDelta = takeCol(vc.genreDelta, 50);
    c.gain       = takeCol(vc.gain,       48);
    c.lufs       = takeCol(vc.lufs,       48);
    c.genre      = takeCol(vc.genre,      74);

    c.wave = row.reduced(4, 3);
    return c;
}

void TracklistPanel::paint(juce::Graphics& g)
{
    const auto& ctrl = shell::AppController::instance();
    const auto& pal = ctrl.paletteTokens();
    palette::paintStudioBackdrop(g, *this, pal, 0.0f);

    // Subtle header bar surface
    g.setColour(pal.bgSurface.withAlpha(0.88f));
    g.fillRect(headerBar_.getBounds());
    g.setColour(pal.border);
    g.drawLine(0.0f, static_cast<float>(headerBar_.getBottom() - 1),
               static_cast<float>(getWidth()), static_cast<float>(headerBar_.getBottom() - 1), 1.0f);

    if (mixedPromptBox_.isVisible())
    {
        const auto mb = mixedPromptBox_.getBounds().toFloat().reduced(6.0f, 3.0f);
        g.setColour(pal.waveHot.withAlpha(0.14f));
        g.fillRoundedRectangle(mb, 7.0f);
        g.setColour(pal.waveHot.withAlpha(0.75f));
        g.drawRoundedRectangle(mb, 7.0f, 1.0f);
    }

    // Subtle footer shelf
    auto footR = footerLabel_.getBounds().expanded(6, 0);
    g.setColour(pal.bgPanel.withAlpha(0.82f));
    g.fillRect(footR);
    g.setColour(pal.borderSubtle);
    g.drawLine(0.0f, static_cast<float>(footR.getY()),
               static_cast<float>(getWidth()), static_cast<float>(footR.getY()), 1.0f);
}

void TracklistPanel::resized()
{
    auto r = getLocalBounds();
    if (mixedPromptBox_.isVisible())
    {
        auto mb = r.removeFromTop(58);
        mixedPromptBox_.setBounds(mb);
        auto inner = mb.withZeroOrigin().reduced(8, 4);
        auto btns = inner.removeFromRight(290);
        mixedPromptLabel_.setBounds(inner);
        btnMixedAll_.setBounds(btns.removeFromLeft(94).reduced(2, 10));
        btnMixedLossless_.setBounds(btns.removeFromLeft(104).reduced(2, 10));
        btnMixedCancel_.setBounds(btns.reduced(2, 10));
    }

    auto hb = r.removeFromTop(24);
    headerBar_.setBounds(hb);
    const auto cols = computeColumns(hb.getWidth(), hb.getHeight());
    hdrName_.setBounds(cols.name);
    auto placeHdr = [](juce::TextButton& b, juce::Rectangle<int> rect)
    {
        b.setVisible(!rect.isEmpty());
        b.setBounds(rect);
    };
    placeHdr(hdrGenre_,      cols.genre);
    placeHdr(hdrLufs_,       cols.lufs);
    placeHdr(hdrGain_,       cols.gain);
    placeHdr(hdrGenreDelta_, cols.genreDelta);
    placeHdr(hdrTp_,         cols.tp);
    placeHdr(hdrLra_,     cols.lra);
    placeHdr(hdrPsr_,     cols.psr);
    placeHdr(hdrSub_,     cols.sub);
    placeHdr(hdrBass_,    cols.bass);
    placeHdr(hdrLowMid_,  cols.lowMid);
    placeHdr(hdrHighMid_, cols.highMid);
    placeHdr(hdrHigh_,    cols.high);

    footerLabel_.setBounds(r.removeFromBottom(22).reduced(6, 0));
    listBox_.setBounds(r);
}

int TracklistPanel::getNumRows()
{
    return static_cast<int>(visibleIndices_.size());
}

void TracklistPanel::paintListBoxItem(int rowNumber, juce::Graphics& g,
                                      int width, int height, bool rowIsSelected)
{
    if (rowNumber < 0 || rowNumber >= static_cast<int>(visibleIndices_.size()))
        return;

    const auto& ctrl = shell::AppController::instance();
    const auto& pal = ctrl.paletteTokens();
    const auto& snap = ctrl.snapshot();
    const std::size_t idx = visibleIndices_[static_cast<std::size_t>(rowNumber)];
    const auto& tv = snap.tracks[idx];
    const auto* alerts = ctrl.alertsForTrack(tv.trackId);

    // M3 Tonal Row Surface (rounded 10dp opaque container pill over seamless gradient backdrop)
    const bool isPlayingRow = ctrl.player().isLoaded() && ctrl.player().currentTrackId() == tv.trackId;

    const auto rowCard = juce::Rectangle<float>(6.0f, 3.0f, static_cast<float>(width) - 12.0f, static_cast<float>(height) - 6.0f);
    const juce::Colour bg = rowIsSelected ? pal.bgRowSelected
                                          : ((rowNumber % 2 == 0) ? pal.bgRow : pal.bgRowAlt);
    g.setColour(bg);
    g.fillRoundedRectangle(rowCard, 11.0f);

    g.setColour(rowIsSelected ? pal.accent.withAlpha(0.65f) : pal.borderSubtle.withAlpha(0.65f));
    g.drawRoundedRectangle(rowCard, 11.0f, rowIsSelected ? 1.25f : 1.0f);

    if (rowIsSelected || isPlayingRow)
    {
        g.setColour(pal.accent);
        g.fillRoundedRectangle(rowCard.getX() + 1.5f, rowCard.getY() + 9.0f, 3.0f, rowCard.getHeight() - 18.0f, 1.5f);
    }

    const auto cols = computeColumns(width, height);
    const float alpha = (tv.excluded || tv.missing) ? 0.48f : 1.0f;

    // 1. Concept B v2 Circular Play/Index Badge + Track Title & Metadata
    {
        auto nr = cols.name.reduced(10, 6);

        // 30x30 circular play / track-number badge
        auto circleBox = nr.removeFromLeft(30).withSizeKeepingCentre(30, 30).toFloat();
        nr.removeFromLeft(10);
        const bool activePlay = isPlayingRow && ctrl.player().isPlaying();
        g.setColour(activePlay ? pal.accent : pal.bgElevated);
        g.fillEllipse(circleBox);
        if (!activePlay)
        {
            g.setColour(pal.border);
            g.drawEllipse(circleBox, 1.0f);
        }

        if (activePlay)
        {
            g.setColour(pal.onAccent);
            const float cx = circleBox.getCentreX();
            const float cy = circleBox.getCentreY();
            g.fillRoundedRectangle(cx - 4.0f, cy - 5.0f, 2.8f, 10.0f, 1.0f);
            g.fillRoundedRectangle(cx + 1.2f, cy - 5.0f, 2.8f, 10.0f, 1.0f);
        }
        else
        {
            char orderBuf[12];
            std::snprintf(orderBuf, sizeof(orderBuf), "%02d", rowNumber + 1);
            g.setColour(rowIsSelected ? pal.accentHover : pal.textMuted.withMultipliedAlpha(alpha));
            g.setFont(palette::studioMonoFont(10.5f, true));
            g.drawText(orderBuf, circleBox.toNearestInt(), juce::Justification::centred);
        }

        auto titleRow = nr.removeFromTop(22);
        g.setColour(pal.textPrimary.withMultipliedAlpha(alpha));
        g.setFont(palette::studioFont(13.5f, true));
        g.drawFittedText(tv.displayName, titleRow, juce::Justification::centredLeft, 1);

        nr.removeFromTop(2);
        int bx = nr.getX();
        const int by = nr.getY();
        const int bh = 16;
        auto drawPill = [&](const juce::String& label, juce::Colour pillBg, juce::Colour pillFg)
        {
            const int pw = std::min(78, 12 + static_cast<int>(label.length()) * 6);
            if (bx + pw > nr.getRight()) return;
            juce::Rectangle<float> pr(static_cast<float>(bx), static_cast<float>(by),
                                      static_cast<float>(pw), static_cast<float>(bh));
            g.setColour(pillBg);
            g.fillRoundedRectangle(pr, 8.0f);
            g.setColour(pillFg);
            g.setFont(palette::studioFont(9.5f, true));
            g.drawText(label, pr.toNearestInt(), juce::Justification::centred);
            bx += pw + 4;
        };

        if (tv.hasPair && tv.hasLossyMember && tv.hasLosslessMember)
            drawPill("WAV+MP3", pal.primaryContainer, pal.onPrimaryContainer);
        else if (!tv.primaryFormat.empty())
            drawPill(juce::String(tv.primaryFormat).toUpperCase(), pal.bgElevated, pal.textMuted);

        if (tv.isTrimActive())
            drawPill("TRIM", pal.primaryContainer, pal.onPrimaryContainer);
        if (!ctrl.trackTags(tv.trackId).artworkPath.empty())
            drawPill("ART", pal.secondaryContainer, pal.onSecondaryContainer);
        if (tv.excluded)
            drawPill("EXCL", pal.waveHot.withAlpha(0.20f), pal.waveHot);
        if (tv.missing)
            drawPill("MISSING", pal.waveClip.withAlpha(0.22f), pal.waveClip);
        if (tv.possibleMismatchedPair)
            drawPill("MISMATCH", pal.waveHot.withAlpha(0.25f), pal.waveHot);
    }

    // 2. Dual-layer Loudness-tinted Studio Waveform (M3 10dp tonal well)
    if (cols.wave.getWidth() > 16)
    {
        const auto wr = cols.wave.reduced(0, 3);
        const auto wrF = wr.toFloat();
        g.setColour(pal.bgWindow.withAlpha(0.92f));
        g.fillRoundedRectangle(wrF, 10.0f);

        if (tv.series.has_value() && !tv.series->wavePeak.empty())
        {
            juce::Graphics::ScopedSaveState clipWave(g);
            juce::Path clipP;
            clipP.addRoundedRectangle(wrF.reduced(0.5f), 9.5f);
            g.reduceClipRegion(clipP);

            const int pxW = wr.getWidth();
            const float midY = static_cast<float>(wr.getCentreY());

            // Subtle zero-crossing axis
            g.setColour(pal.borderSubtle.withAlpha(0.65f));
            g.drawHorizontalLine(static_cast<int>(midY), wrF.getX(), wrF.getRight());

            const bool hasPlayhead = isPlayingRow && ctrl.player().durationSeconds() > 0.0;
            const double pfrac = hasPlayhead ? std::clamp(ctrl.player().positionSeconds() / ctrl.player().durationSeconds(), 0.0, 1.0) : -1.0;
            const int playPx = hasPlayhead ? (wr.getX() + static_cast<int>(pfrac * pxW)) : -1;

            if (hasPlayhead && pfrac > 0.0)
            {
                g.setColour(pal.primaryContainer.withAlpha(0.28f));
                g.fillRect(wr.getX(), wr.getY(), playPx - wr.getX(), wr.getHeight());
            }

            // True 3-Band DJ Deck Waveform (Low / Mid / High, synced to active theme!)
            palette::ThreeBandWaveformInput wfIn;
            wfIn.wavePeak = &tv.series->wavePeak;
            wfIn.waveRms = &tv.series->waveRms;
            wfIn.bandFrames = &tv.series->bandFrames;
            wfIn.tpTiles = &tv.series->msLinear;
            wfIn.clipThresholdDbtp = ctrl.thresholds().clipDbtp;
            wfIn.alpha = alpha;
            wfIn.splitAtPlayhead = hasPlayhead;
            wfIn.playheadX = static_cast<float>(playPx);
            palette::drawThreeBandDjWaveform(g, wrF.reduced(2.0f, 1.0f), wfIn, pal);

            // Shade trimmed-out intro/outro regions
            if (tv.isTrimActive() && tv.full.durationSeconds > 0.0)
            {
                const double inFrac = (static_cast<double>(tv.trimInMs.value_or(0)) / 1000.0) / tv.full.durationSeconds;
                const double outFrac = (static_cast<double>(tv.trimOutMs.value_or(0)) / 1000.0) / tv.full.durationSeconds;
                g.setColour(pal.trimShade);
                if (inFrac > 0.0)
                    g.fillRect(wr.getX(), wr.getY(), static_cast<int>(inFrac * pxW), wr.getHeight());
                if (outFrac > 0.0)
                {
                    const int ow = static_cast<int>(outFrac * pxW);
                    g.fillRect(wr.getRight() - ow, wr.getY(), ow, wr.getHeight());
                }
            }

            // Glowing playhead cursor if playing this track
            if (hasPlayhead)
            {
                g.setColour(pal.accent.withAlpha(0.35f));
                g.fillRect(playPx - 2, wr.getY(), 5, wr.getHeight());
                g.setColour(pal.textPrimary);
                g.fillRect(playPx, wr.getY(), 2, wr.getHeight());
            }
        }

        g.setColour(rowIsSelected ? pal.accent.withAlpha(0.45f) : pal.borderSubtle);
        g.drawRoundedRectangle(wrF, 10.0f, 1.0f);
    }

    // 2.5 Genre Assignment Pill Column
    if (!cols.genre.isEmpty())
    {
        const auto gr = cols.genre.reduced(3, 15).toFloat();
        const bool hasGenre = !tv.genre.empty();
        g.setColour(hasGenre ? pal.secondaryContainer.withMultipliedAlpha(alpha) : pal.bgElevated.withAlpha(0.55f));
        g.fillRoundedRectangle(gr, 8.0f);
        g.setColour(hasGenre ? pal.borderSubtle : pal.borderSubtle.withAlpha(0.6f));
        g.drawRoundedRectangle(gr, 8.0f, 1.0f);
        g.setColour((hasGenre ? pal.onSecondaryContainer : pal.textMuted).withMultipliedAlpha(alpha));
        g.setFont(palette::studioFont(10.5f, hasGenre));
        g.drawFittedText(hasGenre ? juce::String::fromUTF8(tv.genre.c_str()) : "Set genre",
                         gr.reduced(4.0f, 0.0f).toNearestInt(), juce::Justification::centred, 1);
    }

    // 3. Stat columns (strong Cascadia Mono tabular alignment; clickable Gain/Bass/Sub)
    auto drawStat = [&](juce::Rectangle<int> r, const juce::String& text, juce::Colour col, bool bold = false)
    {
        if (r.isEmpty()) return;
        g.setColour(col.withMultipliedAlpha(alpha));
        g.setFont(palette::studioMonoFont(12.2f, bold));
        g.drawFittedText(text, r.reduced(3, 0), juce::Justification::centredRight, 1);
    };

    const bool gainCol = alerts != nullptr && alerts->gainColored;
    const bool bassCol = alerts != nullptr && alerts->bassColored;
    const bool subCol  = alerts != nullptr && alerts->subColored;

    drawStat(cols.lufs, tv.active.integratedLufs <= -99.0 ? "sil" : fmt1(tv.active.integratedLufs), pal.textPrimary, true);
    drawStat(cols.gain, fmtSigned1(tv.gainOffsetLu),
             gainCol ? (tv.gainOffsetLu > 0 ? pal.chipLoud : pal.chipQuiet) : pal.textMuted, gainCol);
    if (!cols.genreDelta.isEmpty())
    {
        if (tv.hasGenreComparison)
        {
            const juce::Colour gCol = (tv.genreDeltaLu > 1.5) ? pal.chipLoud
                                    : (tv.genreDeltaLu < -1.5) ? pal.chipQuiet
                                                               : pal.accent;
            drawStat(cols.genreDelta, fmtSigned1(tv.genreDeltaLu), gCol, true);
        }
        else
        {
            drawStat(cols.genreDelta, "--", pal.textMuted, false);
        }
    }
    drawStat(cols.tp, fmt1(tv.active.truePeakDbtp),
             (alerts != nullptr && alerts->clipChip) ? pal.chipClip : pal.textMuted,
             alerts != nullptr && alerts->clipChip);
    drawStat(cols.lra, fmt1(tv.active.lraLu), pal.textMuted);
    drawStat(cols.psr, fmt1(tv.active.psrDb), pal.textMuted);
    drawStat(cols.sub, fmtSigned1(tv.bandDeltasDb[0]), subCol ? pal.waveHot : pal.textMuted, subCol);
    drawStat(cols.bass, fmtSigned1(tv.bandDeltasDb[1]), bassCol ? pal.waveHot : pal.textMuted, bassCol);
    drawStat(cols.lowMid, fmtSigned1(tv.bandDeltasDb[2]), pal.textMuted);
    drawStat(cols.highMid, fmtSigned1(tv.bandDeltasDb[3]), pal.textMuted);
    drawStat(cols.high, fmtSigned1(tv.bandDeltasDb[4]), pal.textMuted);

    // 4. M3 8dp Tonal Alert Chips (Loud / Quiet / Clip)
    if (alerts != nullptr && !alerts->suppressedByExclusion)
    {
        auto cr = cols.chips.reduced(4, 17);
        auto drawChip = [&](const char* label, juce::Colour accentCol)
        {
            auto pill = cr.removeFromLeft(34).toFloat();
            cr.removeFromLeft(3);
            g.setColour(accentCol.withAlpha(0.18f));
            g.fillRoundedRectangle(pill, 8.0f);
            g.setColour(accentCol.withAlpha(0.75f));
            g.drawRoundedRectangle(pill, 8.0f, 1.0f);
            g.setColour(accentCol);
            g.setFont(palette::studioFont(9.5f, true));
            g.drawFittedText(label, pill.toNearestInt(), juce::Justification::centred, 1);
        };
        if (alerts->loudChip)  drawChip("LOUD",  pal.chipLoud);
        if (alerts->quietChip) drawChip("QUIET", pal.chipQuiet);
        if (alerts->clipChip)  drawChip("CLIP",  pal.chipClip);
    }
}

void TracklistPanel::listBoxItemClicked(int row, const juce::MouseEvent& e)
{
    if (row < 0 || row >= static_cast<int>(visibleIndices_.size()))
        return;
    auto& ctrl = shell::AppController::instance();
    const auto& tv = ctrl.snapshot().tracks[visibleIndices_[static_cast<std::size_t>(row)]];
    ctrl.selectTrack(tv.trackId);

    if (e.mods.isPopupMenu())
    {
        showRowContextMenu(tv);
        return;
    }

    const auto cols = computeColumns(listBox_.getWidth(), listBox_.getRowHeight());
    const auto pt = e.getPosition();
    const auto* alerts = ctrl.alertsForTrack(tv.trackId);

    if (!cols.genre.isEmpty() && cols.genre.contains(pt))
    {
        showGenrePickerMenu(tv.trackId);
        return;
    }

    // Clicking colored Gain / Bass / Sub / TP values acknowledges or un-acknowledges (AC-CC-012)
    if (alerts != nullptr)
    {
        if (!cols.gain.isEmpty() && cols.gain.contains(pt) && (alerts->rawLoud || alerts->rawQuiet))
        {
            ctrl.toggleAcknowledge(tv.trackId, alerts->rawLoud ? "loud" : "quiet", "gain");
            return;
        }
        if (!cols.tp.isEmpty() && cols.tp.contains(pt) && alerts->rawClip)
        {
            ctrl.toggleAcknowledge(tv.trackId, "clip", "gain");
            return;
        }
        if (!cols.bass.isEmpty() && cols.bass.contains(pt) && alerts->rawBass)
        {
            ctrl.toggleAcknowledge(tv.trackId, tv.bandDeltasDb[1] >= 0.0 ? "loud" : "quiet", "bass");
            return;
        }
        if (!cols.sub.isEmpty() && cols.sub.contains(pt) && alerts->rawSub)
        {
            ctrl.toggleAcknowledge(tv.trackId, tv.bandDeltasDb[0] >= 0.0 ? "loud" : "quiet", "sub");
            return;
        }
    }

    // Click inside waveform seeks if already loaded
    if (cols.wave.contains(pt) && tv.full.durationSeconds > 0.0
        && ctrl.player().currentTrackId() == tv.trackId)
    {
        const double frac = static_cast<double>(pt.x - cols.wave.getX())
                            / static_cast<double>(std::max(1, cols.wave.getWidth()));
        ctrl.seekPlayback(std::clamp(frac, 0.0, 1.0) * tv.full.durationSeconds);
    }
}

void TracklistPanel::listBoxItemDoubleClicked(int row, const juce::MouseEvent&)
{
    if (row < 0 || row >= static_cast<int>(visibleIndices_.size()))
        return;
    auto& ctrl = shell::AppController::instance();
    const auto& tv = ctrl.snapshot().tracks[visibleIndices_[static_cast<std::size_t>(row)]];
    ctrl.playTrack(tv.trackId);
}

void TracklistPanel::selectedRowsChanged(int lastRowSelected)
{
    if (lastRowSelected < 0 || lastRowSelected >= static_cast<int>(visibleIndices_.size()))
        return;
    auto& ctrl = shell::AppController::instance();
    ctrl.selectTrack(ctrl.snapshot().tracks[visibleIndices_[static_cast<std::size_t>(lastRowSelected)]].trackId);
}

void TracklistPanel::showRowContextMenu(const albummodel::TrackView& tv)
{
    juce::PopupMenu m;
    m.addItem(1, "Play Track");
    m.addItem(2, tv.excluded ? "Include in Album Average" : "Exclude from Album Average");
    m.addSeparator();
    m.addItem(3, tv.trimAbShowingFull ? "Trim A/B: Show Trimmed" : "Trim A/B: Show Full", tv.hasTrim());
    m.addItem(4, "Apply This Track's Trim Across Album", tv.hasTrim());
    m.addItem(5, "Clear All Album Trims");
    m.addSeparator();
    m.addItem(6, "Add Spot Marker at Playhead");
    m.addSeparator();
    m.addItem(7, "Move Track Up in Album");
    m.addItem(8, "Move Track Down in Album");
    m.addItem(9, "Remove Track from Album");
    m.addSeparator();

    juce::PopupMenu gm;
    const auto& stockG = albummodel::stockGenreBenchmarks();
    const std::string curKey = albummodel::normalizeGenreKey(tv.genre);
    for (std::size_t i = 0; i < stockG.size(); ++i)
    {
        char gbuf[64];
        std::snprintf(gbuf, sizeof(gbuf), "%s (%.1f LUFS)", stockG[i].name, stockG[i].referenceLufs);
        gm.addItem(100 + static_cast<int>(i), gbuf, true,
                   albummodel::normalizeGenreKey(stockG[i].name) == curKey);
    }
    gm.addSeparator();
    gm.addItem(198, "Apply Track's Genre to All Tracks", !tv.genre.empty());
    gm.addItem(199, "Clear Genre");
    m.addSubMenu("Assign Genre", gm);

    const std::int64_t tid = tv.trackId;
    const std::string curGenre = tv.genre;
    m.showMenuAsync(juce::PopupMenu::Options(), [tid, curGenre](int r)
    {
        auto& ctrl = shell::AppController::instance();
        switch (r)
        {
            case 1: ctrl.playTrack(tid); break;
            case 2: ctrl.toggleTrackExcluded(tid); break;
            case 3: ctrl.toggleTrackTrimAb(tid); break;
            case 4: ctrl.applyTrackTrimAcrossAlbum(tid); break;
            case 5: ctrl.clearAllAlbumTrims(); break;
            case 6: ctrl.handlePressSKey(); break;
            case 7: ctrl.moveTrackOrder(tid, -1); break;
            case 8: ctrl.moveTrackOrder(tid, +1); break;
            case 9: ctrl.removeTrackFromAlbum(tid); break;
            case 198: ctrl.setAlbumTracksGenre(curGenre, false); break;
            case 199: ctrl.setTrackGenre(tid, {}); break;
            default:
            {
                const auto& sg = albummodel::stockGenreBenchmarks();
                if (r >= 100 && r < 100 + static_cast<int>(sg.size()))
                    ctrl.setTrackGenre(tid, sg[static_cast<std::size_t>(r - 100)].name);
                break;
            }
        }
    });
}

void TracklistPanel::showGenrePickerMenu(std::int64_t trackId)
{
    const auto& ctrl = shell::AppController::instance();
    std::string curGenre;
    for (const auto& t : ctrl.snapshot().tracks)
    {
        if (t.trackId == trackId)
        {
            curGenre = t.genre;
            break;
        }
    }
    const std::string curKey = albummodel::normalizeGenreKey(curGenre);

    juce::PopupMenu m;
    const auto& stockG = albummodel::stockGenreBenchmarks();
    std::vector<std::string> items;
    for (std::size_t i = 0; i < stockG.size(); ++i)
    {
        char buf[64];
        std::snprintf(buf, sizeof(buf), "%s (%.1f LUFS)", stockG[i].name, stockG[i].referenceLufs);
        items.emplace_back(stockG[i].name);
        m.addItem(static_cast<int>(items.size()), buf, true,
                  albummodel::normalizeGenreKey(stockG[i].name) == curKey);
    }

    // Also surface any custom genres already used in this album
    bool addedAlbumHdr = false;
    for (const auto& gs : ctrl.snapshot().genreSummaries)
    {
        const std::string gKey = albummodel::normalizeGenreKey(gs.genre);
        const bool inStock = std::any_of(stockG.begin(), stockG.end(), [&](const auto& b)
        {
            return albummodel::normalizeGenreKey(b.name) == gKey;
        });
        if (!inStock)
        {
            if (!addedAlbumHdr)
            {
                m.addSeparator();
                m.addSectionHeader("Album Custom Genres");
                addedAlbumHdr = true;
            }
            items.push_back(gs.genre);
            m.addItem(static_cast<int>(items.size()), gs.genre, true, gKey == curKey);
        }
    }

    m.addSeparator();
    m.addItem(900, "Custom Genre...");
    m.addItem(901, "Apply This Genre to All Tracks", !curGenre.empty());
    m.addItem(902, "Clear Genre");

    m.showMenuAsync(juce::PopupMenu::Options(), [trackId, curGenre, items](int r)
    {
        auto& c = shell::AppController::instance();
        if (r >= 1 && r <= static_cast<int>(items.size()))
        {
            c.setTrackGenre(trackId, items[static_cast<std::size_t>(r - 1)]);
        }
        else if (r == 900)
        {
            auto* aw = new juce::AlertWindow("Assign Custom Genre", "Enter a genre name for this track:",
                                             juce::MessageBoxIconType::NoIcon);
            aw->addTextEditor("genre", juce::String::fromUTF8(curGenre.c_str()), "Genre:");
            aw->addButton("Assign", 1, juce::KeyPress(juce::KeyPress::returnKey));
            aw->addButton("Cancel", 0, juce::KeyPress(juce::KeyPress::escapeKey));
            aw->enterModalState(true, juce::ModalCallbackFunction::create([trackId, aw](int res)
            {
                if (res == 1)
                    shell::AppController::instance().setTrackGenre(
                        trackId, aw->getTextEditorContents("genre").trim().toStdString());
            }), true);
        }
        else if (r == 901)
        {
            c.setAlbumTracksGenre(curGenre, false);
        }
        else if (r == 902)
        {
            c.setTrackGenre(trackId, {});
        }
    });
}

namespace
{
void registerTracklistPanel()
{
    app::PanelSlotRegistry::instance().registerPanel({
        "ui-tracklist-panel",
        app::PanelSlot::mainCenter,
        "Tracklist & Tinted Waveforms",
        [] { return std::make_unique<TracklistPanel>(); },
    });
}
MM_REGISTER_FEATURE(registerTracklistPanel)
} // namespace

} // namespace mm::ui::tracklist
