// src/scan — pairing rules (spec AM REQ-AM-03; OQ-03 stem grouping, OQ-04
// primary rank, EC-AM-01 duration split, EC-AM-02 multi-member groups,
// EC-AM-03 re-pair entry via pairMembers()). Pure data in / data out.
#include "detail.h"

#include <map>

namespace mm::scan
{
bool ScanTrack::hasLossyMember() const noexcept
{
    if (primary.codecClass == CodecClass::lossy)
        return true;
    for (const auto& m : secondary)
        if (m.codecClass == CodecClass::lossy)
            return true;
    return false;
}

bool ScanTrack::hasLosslessMember() const noexcept
{
    if (primary.codecClass == CodecClass::lossless)
        return true;
    for (const auto& m : secondary)
        if (m.codecClass == CodecClass::lossless)
            return true;
    return false;
}

std::vector<ScanTrack> pairMembers(const std::vector<ScanMember>& membersInOneFolder)
{
    // Group key: case-folded (folder, stem) — OQ-03 "same folder, stem match
    // case-insensitively". Grouping stays correct even if callers hand us a
    // mixed batch (each folder's stems pair independently).
    std::map<std::string, std::vector<const ScanMember*>> groups;
    for (const auto& m : membersInOneFolder)
    {
        const auto [dir, name] = splitPath(m.path);
        const std::string key = foldAscii(dir) + '\x01' + foldAscii(stemOf(name));
        groups[key].push_back(&m);
    }

    std::vector<ScanTrack> tracks;
    for (auto& [key, group] : groups)
    {
        std::sort(group.begin(), group.end(),
                  [](const ScanMember* a, const ScanMember* b) { return memberLess(*a, *b); });

        // EC-AM-01: stem matches but the duration spread exceeds 2 s => the
        // files are NOT a pair; each becomes its own track, each flagged.
        double minDur = group.front()->durationSeconds, maxDur = minDur;
        for (const auto* m : group)
        {
            minDur = std::min(minDur, m->durationSeconds);
            maxDur = std::max(maxDur, m->durationSeconds);
        }
        const bool splitMismatch = group.size() > 1
            && (maxDur - minDur) > kPairMaxDurationDiffSeconds;

        if (splitMismatch)
        {
            for (const auto* m : group)
            {
                ScanTrack t;
                t.stem = stemOf(splitPath(m->path).second);
                t.displayName = t.stem;
                t.primary = *m;
                t.possibleMismatchedPair = true;
                tracks.push_back(std::move(t));
            }
            continue;
        }

        // EC-AM-02: all same-stem files collapse to ONE track (AC-AM-010:
        // never counted twice). Primary = best rank (OQ-04); the group is
        // already rank-sorted, so [0] is primary, the rest secondary.
        ScanTrack t;
        t.stem = stemOf(splitPath(group.front()->path).second);
        t.displayName = t.stem;
        t.primary = *group.front();
        for (std::size_t i = 1; i < group.size(); ++i)
            t.secondary.push_back(*group[i]);
        tracks.push_back(std::move(t));
    }

    // Deterministic output order: case-folded primary path, then exact path.
    std::sort(tracks.begin(), tracks.end(),
              [](const ScanTrack& a, const ScanTrack& b)
              {
                  const std::string fa = foldAscii(a.primary.path), fb = foldAscii(b.primary.path);
                  if (fa != fb)
                      return fa < fb;
                  return a.primary.path < b.primary.path;
              });
    return tracks;
}

MixedFolderPrompt evaluateMixedFolder(const std::vector<ScanTrack>& tracks)
{
    MixedFolderPrompt p;
    bool anyLossless = false;

    for (const auto& t : tracks)
    {
        if (t.hasLosslessMember())
            anyLossless = true;
        else
        {
            // Track without any lossless member: every lossy member of it is
            // an unpaired lossy file (EC-AM-01 splits count here too).
            if (t.primary.codecClass == CodecClass::lossy)
                p.unpairedLossyPaths.push_back(t.primary.path);
            for (const auto& m : t.secondary)
                if (m.codecClass == CodecClass::lossy)
                    p.unpairedLossyPaths.push_back(m.path);
        }
    }

    // Trigger (OQ-05): >= 1 lossy file WITHOUT a lossless pair AND >= 1
    // lossless file. EC-AM-04 (lossy-only folder) and EC-AM-05 (all lossy
    // paired) suppress the prompt.
    p.required = anyLossless && !p.unpairedLossyPaths.empty();
    if (p.required)
    {
        p.optionIds = {kMixedFolderOptionAnalyzeAll, kMixedFolderOptionLosslessOnly,
                       kMixedFolderOptionCancel};
        p.message = kMixedFolderMessage;
    }
    return p;
}

void applyMixedPolicy(ScannedAlbum& album, MixedFolderPolicy policy)
{
    album.policyApplied = policy;

    if (policy == MixedFolderPolicy::losslessOnly)
    {
        // "skip unpaired lossy files, list them under skipped" (REQ-AM-04).
        // Paired lossy members stay inside their track (EC-AM-05 rationale).
        std::vector<ScanTrack> kept;
        for (auto& t : album.tracks)
        {
            if (!t.hasLosslessMember())
            {
                album.skippedUnpairedLossy.push_back(t.primary);
                for (const auto& m : t.secondary)
                    album.skippedUnpairedLossy.push_back(m);
            }
            else
            {
                kept.push_back(std::move(t));
            }
        }
        album.tracks = std::move(kept);
        album.promptDecided = true;
    }
    else if (policy == MixedFolderPolicy::analyzeAll)
    {
        album.promptDecided = true; // unpaired lossy files remain normal tracks
    }
    else // ask
    {
        album.promptDecided = !album.prompt.required; // nothing to ask => decided
    }

    // EC-AM-06: "mixed formats" chip derives from the FINAL track set.
    bool anyLossy = false, anyLossless = false;
    for (const auto& t : album.tracks)
    {
        anyLossy = anyLossy || t.hasLossyMember();
        anyLossless = anyLossless || t.hasLosslessMember();
    }
    album.hasMixedFormats = anyLossy && anyLossless;
}

std::size_t ScannedAlbum::memberFileCount() const noexcept
{
    std::size_t n = 0;
    for (const auto& t : tracks)
        n += 1 + t.secondary.size();
    return n;
}

std::string folderPolicyKey(const std::string& utf8FolderPath)
{
    return foldAscii(utf8FolderPath);
}

} // namespace mm::scan
