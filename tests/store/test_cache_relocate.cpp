// Incremental-refresh cache probe (ADR-0003: (size, mtime_ns) fast path with
// xxh64 tie-break escalation) and the relocate-root DAO for MM-T18.
#include "test_util.h"

using namespace mm::store;

namespace
{
    std::int64_t seedTrack(Store& db, std::int64_t albumId, const char* stem, const char* path,
                           std::int64_t size, std::int64_t mtimeNs)
    {
        TrackRow t;
        t.albumId = albumId;
        t.stem = stem;
        t.displayName = stem;
        t.addedAtMs = 1;
        const auto trackId = db.insertTrack(t);
        VariantRow v;
        v.trackId = trackId;
        v.path = path;
        v.format = "wav";
        v.codecClass = "lossless";
        v.size = size;
        v.mtimeNs = mtimeNs;
        db.upsertVariant(v);
        return trackId;
    }

    std::int64_t seedOkMeasurement(Store& db, std::int64_t trackId, const char* path,
                                   std::int64_t runId, std::optional<std::int64_t> trimIn = {})
    {
        MeasurementRow m;
        m.trackId = trackId;
        m.variantId = db.variantByPath(path)->id;
        m.runId = runId;
        m.trimInMs = trimIn;
        m.integratedLufs = -10.0;
        m.truePeakDbtp = -1.0;
        m.engineVer = 1;
        return db.insertMeasurement(m);
    }
} // namespace

int main()
{
    try {
    tst::TempDb tmp("cache");
    auto db = Store::open(tmp.file());

    AlbumRow a;
    a.name = "A";
    a.folderPath = "H:\\old";
    a.addedAtMs = 1;
    const auto albumId = db.insertAlbum(a);
    const auto t1 = seedTrack(db, albumId, "song", "H:\\old\\song.wav", 500, 900);
    const auto run1 = db.startRun(albumId, "initial", 10);
    const auto meas = seedOkMeasurement(db, t1, "H:\\old\\song.wav", run1);
    db.finishRun(run1, 20, "done", 1, 0, 0, {{"H:\\old\\song.wav", "measured"}});

    // ---- fast path: (path, size, mtime_ns) equality ------------------------
    auto hit = db.probeCache("H:\\old\\song.wav", 500, 900);
    tst::check(hit.verdict == CacheProbe::Verdict::Hit && hit.measurementId == meas,
               "cache Hit on (size, mtime_ns) equality");

    // ---- size equal, mtime differs -> escalate to content hash --------------
    auto needs = db.probeCache("H:\\old\\song.wav", 500, 999);
    tst::check(needs.verdict == CacheProbe::Verdict::NeedsHash && needs.variantId != 0,
               "equal size / new mtime -> NeedsHash (xxh64 escalation)");
    // size differs -> file changed: plain miss (hash only ties, cannot pair
    // different byte counts)
    tst::check(db.probeCache("H:\\old\\song.wav", 501, 900).verdict == CacheProbe::Verdict::Miss,
               "different size -> Miss");

    // ---- hash tie-break bookkeeping ----------------------------------------
    db.setContentHash(hit.variantId, "ab12cd34ef560011");
    auto byHash = db.probeCacheByHash("ab12cd34ef560011");
    tst::check(byHash.verdict == CacheProbe::Verdict::Hit && byHash.measurementId == meas,
               "content-hash secondary lookup finds reusable measurement");
    tst::check(db.probeCacheByHash("0000000000000000").verdict == CacheProbe::Verdict::Miss,
               "unknown hash -> Miss");

    // ---- copy-in with preserved mtime (same stem, size, mtime) --------------
    const auto t2 = seedTrack(db, albumId, "song copy", "H:\\old\\song copy.wav", 500, 900);
    (void)t2;
    auto amb = db.probeCache("H:\\other\\song.wav", 500, 900); // not yet scanned
    tst::check(amb.verdict == CacheProbe::Verdict::NeedsHash,
               "same-stem equal (size,mtime) copy-in -> NeedsHash");

    // Brand-new unrelated file -> clean Miss.
    tst::check(db.probeCache("H:\\other\\brandnew.wav", 123, 456).verdict == CacheProbe::Verdict::Miss,
               "unrelated new file -> Miss");

    // ---- trimmed measurements are never reused by the fast path -------------
    const auto t3 = seedTrack(db, albumId, "trimmed", "H:\\old\\trimmed.wav", 700, 800);
    const auto run2 = db.startRun(albumId, "trim", 30);
    seedOkMeasurement(db, t3, "H:\\old\\trimmed.wav", run2, std::optional<std::int64_t>(1000));
    tst::check(db.probeCache("H:\\old\\trimmed.wav", 700, 800).verdict == CacheProbe::Verdict::Miss,
               "trimmed-only history is not cacheable (full-file reuse only)");

    // ---- relocate-root DAO (MM-T18 substrate) -------------------------------
    const auto t4 = seedTrack(db, albumId, "bonus", "H:\\old\\bonus.wav", 100, 100);
    (void)t4;
    const auto run3 = db.startRun(albumId, "refresh", 40);
    const auto measBonus = seedOkMeasurement(db, t4, "H:\\old\\bonus.wav", run3);

    auto rel = db.relocateAlbumRoot(albumId, "H:\\old", "H:\\new");
    tst::check(rel.applied && rel.variantsRewritten == 4,
               "relocate rewrites every variant under the old root");
    auto moved = db.album(albumId);
    tst::check(moved->folderPath == "H:\\new", "album root updated");
    tst::check(db.variantByPath("H:\\new\\song.wav").has_value()
                   && !db.variantByPath("H:\\old\\song.wav").has_value(),
               "variant paths follow the new root");
    auto hitAfterMove = db.probeCache("H:\\new\\song.wav", 500, 900);
    tst::check(hitAfterMove.verdict == CacheProbe::Verdict::Hit && hitAfterMove.measurementId == meas,
               "cached measurement survives relocation (no re-analyze)");
    auto bonusAfterMove = db.probeCache("H:\\new\\bonus.wav", 100, 100);
    tst::check(bonusAfterMove.verdict == CacheProbe::Verdict::Hit
                   && bonusAfterMove.measurementId == measBonus,
               "relocated path keeps its Hit");

    // Collision: a foreign variant already owns a target path -> rollback.
    AlbumRow other;
    other.name = "Other";
    other.folderPath = "H:\\taker";
    other.addedAtMs = 1;
    const auto otherAlbum = db.insertAlbum(other);
    seedTrack(db, otherAlbum, "bonus", "H:\\clash\\bonus.wav", 1, 1);
    auto clash = db.relocateAlbumRoot(albumId, "H:\\new", "H:\\clash");
    tst::check(!clash.applied && clash.collisions.size() == 1,
               "colliding relocate reports collision, does not apply");
    tst::check(db.variantByPath("H:\\new\\song.wav").has_value(),
               "collided relocate left DB untouched (rollback)");

    // Wrong old root -> rejected.
    bool threw = false;
    try
    {
        db.relocateAlbumRoot(albumId, "H:\\not-the-root", "H:\\x");
    }
    catch (const StoreError&)
    {
        threw = true;
    }
    tst::check(threw, "relocate requires exact current root");

    tst::done("store-cache-relocate");
    }
    catch (const std::exception& e)
    {
        std::printf("FAIL UNCAUGHT: %s\n", e.what());
        ++tst::failures;
    }
    return tst::failures;
}
