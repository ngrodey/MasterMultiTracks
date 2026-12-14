// src/scan — MM-T09 folder scanner (PLAN §5 card MM-T09; spec AM REQ-AM-01
// scan entry points, REQ-AM-03 WAV+MP3 pairing (OQ-03/OQ-04, EC-AM-01..04),
// REQ-AM-04 mixed lossy/lossless prompt payload (OQ-05, EC-AM-05/06),
// AC-AM-003 recursive discography, AC-AM-006 ignore/failed reports,
// AC-AM-008 pairing outcome, AC-AM-010 pairs never double-count).
//
// Pure library boundary (WORKER-DIRECTIVES "Engine purity"): inputs = folder
// path + params, outputs = plain data structs. No UI, no DB, no network, no
// wall-clock reads (file mtimes are input data, not clock reads). The store
// service (MM-T10+) persists these structs; this lane never touches SQLite.
//
// Lane note (PLAN §5 card): pairing lives HERE per the lane map; the arch
// container placement (album-model row in system-architecture.md) is the
// logic view — behavior follows the AM spec verbatim.
#pragma once

#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <vector>

#include "mm/decoder/AudioFile.h" // DecodeErrorCode for the failed-files report

namespace mm::scan
{
//==============================================================================
// Format classification (spec AM §1: lossless = WAV/AIFF/FLAC, lossy = MP3).
enum class CodecClass
{
    lossless,
    lossy,
};

// Mixed-folder prompt decision (OQ-05 / REQ-AM-04). "Cancel" is not a scan
// outcome — the caller discards the album when the user cancels.
enum class MixedFolderPolicy
{
    ask,          // produce the prompt payload; tracks stay candidate-complete
    analyzeAll,   // unpaired lossy files become normal tracks (EC-AM-06)
    losslessOnly, // unpaired lossy files move to skippedUnpairedLossy
};

// EC-AM-01 threshold: same stem, duration difference strictly greater than
// this (seconds) => NOT a pair; every member becomes its own flagged track.
inline constexpr double kPairMaxDurationDiffSeconds = 2.0;

// Canonical prompt copy (AC-AM-012 requires the message to state that MP3s
// can meter louder than lossless; the UI lane renders this payload verbatim).
inline constexpr const char* kMixedFolderMessage =
    "This folder mixes lossless files with MP3 files that have no lossless "
    "pair. MP3s can meter louder than lossless, so compare with care. "
    "Choose: Analyze all, Lossless only, or Cancel.";

// Canonical option ids for the prompt payload (UI renders labels; tests and
// settings persist these stable ids).
inline constexpr const char* kMixedFolderOptionAnalyzeAll = "analyze_all";
inline constexpr const char* kMixedFolderOptionLosslessOnly = "lossless_only";
inline constexpr const char* kMixedFolderOptionCancel = "cancel";

//==============================================================================
// One physical audio file that passed the extension gate and the decode
// metadata probe (AC-AM-006: unsupported extensions never get here).
// Field names mirror the store VariantRow so persistence is a straight copy
// (sizeBytes/mtimeNs are the AM §1 "file change signature" for MM-T10).
struct ScanMember
{
    std::string path; // UTF-8 absolute path
    std::string format;    // canonical: "wav" | "aiff" | "flac" | "mp3" (.aif -> aiff)
    CodecClass codecClass = CodecClass::lossless;
    std::int64_t sizeBytes = 0;
    std::int64_t mtimeNs = 0;
    std::int64_t sampleRate = 0;
    std::int64_t numSamples = 0; // per-channel frames, facade-reported
    double durationSeconds = 0.0;
    int channels = 0;
    bool sampleRateOutsideMvp = false; // REQ-AM-02 informational flag
};

// AC-AM-006: supported-extension files that fail to decode (corrupt, >2ch,
// unreadable) are listed per album in a "failed files" report.
struct ScanFailure
{
    std::string path;
    decoder::DecodeErrorCode code = decoder::DecodeErrorCode::ok;
    std::string message; // one-line, from the facade's structured error
};

// One logical track (AM §1: a WAV+MP3 pair of the same song is ONE track).
struct ScanTrack
{
    std::string stem;        // original-cased stem; the PAIRING key is its
                             // case-fold (OQ-03) — persist the fold, see store
                             // TrackRow.stem
    std::string displayName; // original-cased stem of the primary member
    ScanMember primary;      // OQ-04: lossless wins; wav > flac > aiff > mp3
    std::vector<ScanMember> secondary; // remaining pair members (rank order)

    // EC-AM-01: set on every track that came out of a > 2 s duration-split,
    // surfaced as the "possible mismatched pair" informational flag.
    bool possibleMismatchedPair = false;

    bool hasPair() const noexcept { return !secondary.empty(); }

    // "WAV+MP3" pair badge source (AC-AM-008): track carries both classes.
    bool hasLossyMember() const noexcept;
    bool hasLosslessMember() const noexcept;
};

// OQ-05 payload. required == true when the album folder contains >= 1 lossy
// file without a lossless pair AND >= 1 lossless file (EC-AM-04/05 suppress).
struct MixedFolderPrompt
{
    bool required = false;
    std::vector<std::string> unpairedLossyPaths;
    std::vector<std::string> optionIds; // {analyze_all, lossless_only, cancel}
    std::string message;                // canonical kMixedFolderMessage
};

// One album = one folder containing >= 1 supported audio file (AC-AM-003).
struct ScannedAlbum
{
    std::string folderPath; // UTF-8 absolute
    std::string albumName;  // folder leaf name (AC-AM-002 naming rule input)

    std::vector<ScanTrack> tracks; // policy-filtered; pairs count ONCE (AC-AM-010)

    // "Lossless only" outcome: the skipped unpaired lossy files, listed.
    std::vector<ScanMember> skippedUnpairedLossy;

    std::vector<ScanFailure> failedFiles; // AC-AM-006 failed report
    // Ignore report: files present but not audio (unsupported extension).
    // These are NEVER listed as tracks and NEVER counted (AC-AM-006); this
    // list exists solely for the card's "ignore/failed report" diagnostic.
    std::vector<std::string> ignoredFiles;

    MixedFolderPrompt prompt;
    MixedFolderPolicy policyApplied = MixedFolderPolicy::ask;
    // false => ask-pending: the UI must present `prompt` and call
    // applyMixedPolicy() before any measurement run (AC-AM-011 ordering).
    bool promptDecided = true;

    // EC-AM-06: album header "mixed formats" info chip source — true when
    // the final track set contains both lossy and lossless members.
    bool hasMixedFormats = false;

    // Distinct physical files that became track members (tracks() is the
    // count for UI/stats; pairs never double-count — AC-AM-010).
    std::size_t memberFileCount() const noexcept;
};

//==============================================================================
struct ScanOptions
{
    // AC-AM-003: default true — every sub-folder with >= 1 supported audio
    // file becomes its own album (spec-literal, including nested albums).
    bool recursive = true;

    // Policy applied to every album found (per-folder persisted choices from
    // the store arrive via policyByFolder; OQ-05 "choice persists per album").
    MixedFolderPolicy policy = MixedFolderPolicy::ask;

    // Key: case-folded absolute folder path (UTF-8). Overrides `policy`.
    std::map<std::string, MixedFolderPolicy> policyByFolder;

    // Streaming hook (AC-AM-001 "scan progress UI even if measurement
    // continues"): invoked per album in output order as enumeration finishes.
    std::function<void(const ScannedAlbum&)> onAlbum;
};

struct ScanResult
{
    std::string rootPath;
    std::vector<ScannedAlbum> albums; // sorted by folder path (case-folded)
    int ignoredFileCount = 0;         // sum across albums (diagnostic total)
    std::vector<std::string> unreadableFolders; // probe/permission errors
};

//==============================================================================
// Entry points ------------------------------------------------------------

// Enumerate + filter + probe + pair + policy-apply a folder (or discography
// root, recursively). Never throws: unreadable locations are reported, files
// that fail the metadata probe land in the per-album failed report.
ScanResult scanFolder(const std::string& utf8Root, const ScanOptions& options = {});

// Pairing as a standalone pure function (EC-AM-03: "Add Tracks" re-runs
// pairing for the affected stems only — feed it the existing members of the
// affected stems plus the new probes). Members must come from ONE folder.
// Implements OQ-03 stem grouping, OQ-04 primary rank, EC-AM-01 duration
// split, EC-AM-02 multi-member groups. Output is deterministic.
std::vector<ScanTrack> pairMembers(const std::vector<ScanMember>& membersInOneFolder);

// Probe one file through the decoder facade (extension gate + metadata +
// change signature). Shared with the refresh/add-tracks paths (MM-T10).
// Returns true and fills `out` on success; false and fills `failure`
// (when given) with the structured error otherwise.
bool probeFile(decoder::AudioFormatManager& mgr, const std::string& utf8Path,
               ScanMember& out, ScanFailure* failure = nullptr);

// OQ-05 evaluation over candidate tracks (REQ-AM-04 trigger, EC-AM-04/05).
MixedFolderPrompt evaluateMixedFolder(const std::vector<ScanTrack>& tracks);

// Apply a policy decision to an already-scanned album without re-decoding
// (AC-AM-011 "each option produces its stated outcome"). ask keeps the
// candidate set and marks the prompt undecided; analyzeAll / losslessOnly
// resolve it. Recomputes hasMixedFormats.
void applyMixedPolicy(ScannedAlbum& album, MixedFolderPolicy policy);

// Case-folded absolute folder path -> ScanOptions::policyByFolder key.
std::string folderPolicyKey(const std::string& utf8FolderPath);

} // namespace mm::scan
