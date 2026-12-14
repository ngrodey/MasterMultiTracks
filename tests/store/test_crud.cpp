// CRUD round-trip across every repository group (MM-T08 done-criterion:
// "CRUD round-trip ... tests"). Field fidelity incl. NULL/optional columns.
#include "test_util.h"

#include <algorithm>

using namespace mm::store;

int main()
{
    try {
    tst::TempDb tmp("crud");
    auto db = Store::open(tmp.file());

    // ---- albums --------------------------------------------------------
    AlbumRow a;
    a.name = "Random Access Memories";
    a.folderPath = "E:\\Music\\Daft Punk\\Random Access Memories";
    a.addedAtMs = 1764720000000;
    const auto albumId = db.insertAlbum(a);
    auto got = db.album(albumId);
    tst::check(got.has_value(), "album read back");
    tst::check(got->name == a.name && got->folderPath == a.folderPath
                   && got->addedAtMs == a.addedAtMs,
               "album scalar fidelity");
    tst::check(!got->hasCustomTarget, "custom target NULL by default");
    tst::check(!got->abExcludeOff && got->settingsJson == "{}", "defaults: ab=0, settings='{}'");
    tst::check(db.albumByFolder(a.folderPath).has_value(), "albumByFolder lookup");

    a.id = albumId; // updateAlbum targets by id
    a.hasCustomTarget = true;
    a.customTargetLufs = -14.5;
    a.abExcludeOff = true;
    a.settingsJson = R"({"trimShortcut":true})";
    db.updateAlbum(a);
    got = db.album(albumId);
    tst::check(got->hasCustomTarget && got->customTargetLufs == -14.5, "custom target round-trip");
    tst::check(got->abExcludeOff, "A/B exclusion switch persists (AC-CC exclusion substrate)");
    tst::check(got->settingsJson == R"({"trimShortcut":true})", "per-album settings json");

    // ---- tracks --------------------------------------------------------
    TrackRow t;
    t.albumId = albumId;
    t.stem = "get lucky"; // case-folded pairing key (OQ-03)
    t.displayName = "Get Lucky";
    t.addedAtMs = 1764720000001;
    const auto trackId = db.insertTrack(t);
    auto tg = db.track(trackId);
    tst::check(tg && tg->stem == "get lucky" && !tg->excluded && !tg->trimInMs.has_value(),
               "track defaults (not excluded, untrimmed)");

    t.id = trackId;
    t.excluded = true; // exclusion A/B set (OQ-12)
    t.trimInMs = 1500;
    t.trimOutMs = 12000; // from end (WF trim)
    db.updateTrack(t);
    tg = db.track(trackId);
    tst::check(tg->excluded, "exclusion flag round-trip");
    tst::check(tg->trimInMs == std::optional<std::int64_t>(1500)
                   && tg->trimOutMs == std::optional<std::int64_t>(12000),
               "trim offsets round-trip");

    // ---- variants (WAV+MP3 pair = 2 rows) --------------------------------
    VariantRow v;
    v.trackId = trackId;
    v.path = a.folderPath + "\\get lucky.wav";
    v.format = "wav";
    v.codecClass = "lossless";
    v.size = 41000000;
    v.mtimeNs = 1764700000000000000LL;
    v.durationMs = 372000;
    v.sampleRate = 44100;
    v.channels = 2;
    const auto wavId = db.upsertVariant(v);
    VariantRow m = v;
    m.path = a.folderPath + "\\get lucky.mp3";
    m.format = "mp3";
    m.codecClass = "lossy";
    const auto mp3Id = db.upsertVariant(m);
    tst::check(wavId != mp3Id, "pair stored as two variant rows (OQ-03/OQ-04)");
    auto pair = db.variantsForTrack(trackId);
    tst::check(pair.size() == 2, "variantsForTrack == 2");
    auto byPath = db.variantByPath(m.path);
    tst::check(byPath && byPath->codecClass == "lossy", "variantByPath lookup");

    // Re-scan upsert refreshes stats in place, keeps identity + hash.
    db.setContentHash(wavId, "cafe0000deadbeef");
    v.size = 41000001;
    const auto again = db.upsertVariant(v);
    tst::check(again == wavId, "upsert on UNIQUE(path) reuses row");
    auto vg = db.variant(wavId);
    tst::check(vg->size == 41000001, "upsert refreshed size");
    tst::check(vg->contentHash == std::optional<std::string>("cafe0000deadbeef"),
               "upsert kept existing content_hash");

    // ---- spots -----------------------------------------------------------
    SpotRow sp;
    sp.trackId = trackId;
    sp.tMs = 12345;
    sp.note = "vocal sibilance";
    sp.createdAtMs = 1764720100000;
    const auto spotId = db.insertSpot(sp);
    SpotRow sp2 = sp;
    sp2.tMs = 60000;
    sp2.freqHz = 8500.0; // spectrum spot (OQ-17)
    sp2.colorTag = "amber";
    db.insertSpot(sp2);
    auto spots = db.spotsForTrack(trackId);
    tst::check(spots.size() == 2 && spots[0].tMs == 12345, "spots ordered by time");
    tst::check(spots[1].freqHz == std::optional<double>(8500.0)
                   && spots[1].colorTag == std::optional<std::string>("amber"),
               "freq + color tag round-trip");
    db.deleteSpot(spotId);
    tst::check(db.spotsForTrack(trackId).size() == 1, "deleteSpot");

    // ---- acknowledgements (OQ-11) ----------------------------------------
    db.setAck(trackId, "loud", "gain", 1764720200000);
    db.setAck(trackId, "clip", "gain", 1764720200001);
    tst::check(db.acksForTrack(trackId).size() == 2, "acks set");
    db.setAck(trackId, "loud", "gain", 1764720300000); // upsert, not duplicate
    tst::check(db.acksForTrack(trackId).size() == 2, "ack upsert on UNIQUE triple");
    db.clearAck(trackId, "loud", "gain"); // click again restores flagging
    auto acks = db.acksForTrack(trackId);
    tst::check(acks.size() == 1 && acks[0].alertKind == "clip", "clearAck toggle (OQ-11)");
    tst::check(db.acksAll().size() == 1, "acksAll for alerts panel");

    // ---- suggestions ------------------------------------------------------
    const auto runId = db.startRun(albumId, "initial", 1764720000000);
    SuggestionRow sg;
    sg.trackId = trackId;
    sg.runId = runId;
    sg.kind = "gain";
    sg.body = "+1.5 LU to reach target";
    const auto sgId = db.insertSuggestion(sg);
    tst::check(!db.suggestionsForTrack(trackId)[0].dismissed, "suggestion visible");
    db.setSuggestionDismissed(sgId, true);
    tst::check(db.suggestionsForTrack(trackId)[0].dismissed, "suggestion dismissed");
    db.setSuggestionDismissed(sgId, false); // restorable
    tst::check(!db.suggestionsForTrack(trackId)[0].dismissed, "suggestion restored");

    // ---- settings kv + recent albums (OQ-19) ------------------------------
    db.settingSet("zoom", "110");
    tst::check(db.settingGet("zoom") == std::optional<std::string>("110"), "settings round-trip");
    db.settingSet("zoom", "120"); // overwrite
    tst::check(db.settingGet("zoom") == std::optional<std::string>("120"), "settings upsert");
    tst::check(!db.settingGet("nope").has_value(), "missing setting -> nullopt");
    db.settingErase("zoom");
    tst::check(!db.settingGet("zoom").has_value(), "settingErase");

    AlbumRow b = a;
    b.id = 0;
    b.name = "Discovery";
    b.folderPath = "E:\\Music\\Daft Punk\\Discovery";
    const auto album2 = db.insertAlbum(b);
    for (int i = 1; i <= 12; ++i)
        db.pushRecentAlbum(albumId * 100 + i);
    db.pushRecentAlbum(album2);
    db.pushRecentAlbum(albumId); // re-open: moves to front, no duplicate
    auto recents = db.recentAlbums();
    tst::check(recents.size() == 10, "recent_albums capped at 10 (OQ-19)");
    tst::check(recents[0] == albumId, "most recent first");
    long dupes = 0;
    for (auto id : recents)
        if (id == albumId)
            ++dupes;
    tst::check(dupes == 1, "recent_albums dedupes");

    // ---- delete cascade ----------------------------------------------------
    db.deleteAlbum(albumId);
    tst::check(!db.track(trackId).has_value(), "album delete cascades to tracks");
    tst::check(db.variantsForTrack(trackId).empty(), "cascade reaches variants");

    tst::done("store-crud");
    }
    catch (const std::exception& e)
    {
        std::printf("FAIL UNCAUGHT: %s\n", e.what());
        ++tst::failures;
    }
    return tst::failures;
}
