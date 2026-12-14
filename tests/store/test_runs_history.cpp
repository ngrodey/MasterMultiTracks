// Runs lifecycle, per-run accounting rows (AM §6), append-only measurement
// history and the AC-AM-022 diff substrate: prior-run snapshots are kept and
// per-track deltas between any two runs are queryable. Also ADR-0003 series
// retention pruning.
#include "test_util.h"

#include <sqlite3.h>
#include <stdexcept>

using namespace mm::store;

namespace
{
    std::int64_t addTrackWithVariant(Store& db, std::int64_t albumId, const char* stem,
                                     const char* path)
    {
        TrackRow t;
        t.albumId = albumId;
        t.stem = stem;
        t.displayName = stem;
        t.addedAtMs = 1000;
        const auto trackId = db.insertTrack(t);
        VariantRow v;
        v.trackId = trackId;
        v.path = path;
        v.format = "wav";
        v.codecClass = "lossless";
        v.size = 1000;
        v.mtimeNs = 2000;
        db.upsertVariant(v);
        return trackId;
    }

    std::int64_t addMeasurement(Store& db, std::int64_t trackId, std::int64_t variantId,
                                std::int64_t runId, double integrated, double tp,
                                std::optional<double> lra)
    {
        MeasurementRow m;
        m.trackId = trackId;
        m.variantId = variantId;
        m.runId = runId;
        m.integratedLufs = integrated;
        m.truePeakDbtp = tp;
        m.lraLu = lra;
        m.engineVer = 1;
        return db.insertMeasurement(m);
    }
} // namespace

int main()
{
    try {
    tst::TempDb tmp("runs");
    auto db = Store::open(tmp.file());

    AlbumRow a;
    a.name = "Album";
    a.folderPath = "F:\\al";
    a.addedAtMs = 1;
    const auto albumId = db.insertAlbum(a);
    const auto t1 = addTrackWithVariant(db, albumId, "one", "F:\\al\\one.wav");
    const auto t2 = addTrackWithVariant(db, albumId, "two", "F:\\al\\two.wav");
    const auto v1 = db.variantByPath("F:\\al\\one.wav")->id;
    const auto v2 = db.variantByPath("F:\\al\\two.wav")->id;

    // ---- run 1 (initial) + accounting rows -------------------------------
    const auto run1 = db.startRun(albumId, "initial", 1000);
    const auto m11 = addMeasurement(db, t1, v1, run1, -10.0, -1.0, 8.0);
    const auto m12 = addMeasurement(db, t2, v2, run1, -12.0, -0.5, 6.0);
    tst::check(m12 > 0, "second track measured in run1");
    db.finishRun(run1, 2000, "done", 2, 0, 0,
                 {{"F:\\al\\one.wav", "measured"}, {"F:\\al\\two.wav", "measured"}});
    auto acct1 = db.accountingForRun(run1);
    tst::check(acct1.size() == 2, "one accounting row per track outcome (AM §6)");
    tst::check(acct1[0].albumId == albumId && acct1[0].recordedAtMs == 2000
                   && acct1[0].outcome == "measured",
               "accounting row fields (album, track key, outcome)");
    auto r1 = db.run(run1);
    tst::check(r1->status == "done" && r1->measured == 2 && r1->finishedAtMs == 2000,
               "run closed with counts");

    // ---- run 2 (refresh, re-mastered values) ------------------------------
    const auto run2 = db.startRun(albumId, "refresh", 3000);
    const auto m21 = addMeasurement(db, t1, v1, run2, -9.25, -0.25, 8.5);
    addMeasurement(db, t2, v2, run2, -12.0, -0.5, 6.0); // unchanged
    db.finishRun(run2, 4000, "done", 1, 1, 0,
                 {{"F:\\al\\one.wav", "measured"}, {"F:\\al\\two.wav", "reused"}});

    // AC-AM-022 substrate: the prior run's snapshot still exists...
    auto hist = db.measurementHistory(t1);
    tst::check(hist.size() == 2, "both runs' snapshots kept (append-only history)");
    tst::check(hist[0].id == m11 && hist[1].id == m21, "history ordered by run time");
    // ...and per-track deltas between ANY two runs are queryable.
    auto diff = db.measurementDiff(albumId, run1, run2);
    tst::check(diff.size() == 2, "diff covers every track");
    const auto& d1 = diff[0];
    tst::check(d1.trackId == t1 && d1.before && d1.after, "track one has before/after rows");
    const double dInt = d1.after->integratedLufs - d1.before->integratedLufs;
    const double dTp = d1.after->truePeakDbtp - d1.before->truePeakDbtp;
    const double dLra = *d1.after->lraLu - *d1.before->lraLu;
    tst::check(dInt == 0.75 && dTp == 0.75 && dLra == 0.5,
               "per-track dIntegrated/dTP/dLRA between two runs (AC-AM-022)");
    const auto& d2 = diff[1];
    tst::check(d2.before->integratedLufs == -12.0 && d2.after->integratedLufs == -12.0,
               "unchanged track diffs to zero");
    auto latest = db.latestOkMeasurement(t1);
    tst::check(latest->id == m21, "current view = latest ok (MAX run time)");

    // ---- run 3 aborted with a failed row: history stays readable ----------
    const auto run3 = db.startRun(albumId, "refresh", 5000);
    MeasurementRow bad;
    bad.trackId = t1;
    bad.variantId = v1;
    bad.runId = run3;
    bad.integratedLufs = 0.0;
    bad.truePeakDbtp = 0.0;
    bad.status = "failed";
    bad.failReason = "decode error";
    bad.engineVer = 1;
    db.insertMeasurement(bad);
    db.finishRun(run3, 6000, "aborted", 0, 0, 1, {}); // aborted -> no accounting rows
    tst::check(db.accountingForRun(run3).empty(), "aborted run writes no accounting rows");
    tst::check(db.latestOkMeasurement(t1)->id == m21,
               "failed later run never shadows ok history");
    tst::check(db.measurementHistory(t1).size() == 3, "failed row kept in history (audit)");

    // finishRun twice is rejected.
    bool threw = false;
    try
    {
        db.finishRun(run1, 9999, "done", 0, 0, 0, {});
    }
    catch (const StoreError&)
    {
        threw = true;
    }
    tst::check(threw, "double finishRun rejected");

    // accounting immutability trigger (UPDATE must fail).
    bool acctBlocked = false;
    try
    {
        char* err = nullptr;
        const int rc = sqlite3_exec(db.handle(), "UPDATE accounting_rows SET outcome='measured'",
                                    nullptr, nullptr, &err);
        if (err != nullptr)
            sqlite3_free(err);
        acctBlocked = rc != SQLITE_OK;
    }
    catch (...)
    {
        acctBlocked = true;
    }
    tst::check(acctBlocked, "accounting_rows immutable (UPDATE rejected)");
    tst::check(db.accountingAll().size() == 4, "accountingAll totals for licensing sums");

    // ---- series retention (ADR-0003: BLOBs for last 50 runs) --------------
    for (const auto& mid : {m11, m21})
    {
        SeriesRow s;
        s.measurementId = mid;
        s.gridMs = 100;
        s.sampleRate = 44100;
        s.momentaryDb = {-30.0f, -20.0f};
        s.shortTermDb = {-25.0f, -22.0f};
        s.msLinear = {0.001f, 0.01f};
        db.writeSeries(s);
    }
    const int pruned = db.pruneSeries(albumId, /*keepRuns=*/1); // keep run3 only
    tst::check(pruned == 2, "pruneSeries drops series outside keepRuns");
    tst::check(!db.readSeries(m11).has_value() && !db.readSeries(m21).has_value(),
               "pruned series rows gone");
    tst::check(db.measurement(m11).has_value(), "scalar stats survive series pruning");

    tst::done("store-runs-history");
    }
    catch (const std::exception& e)
    {
        std::printf("FAIL UNCAUGHT: %s\n", e.what());
        ++tst::failures;
    }
    return tst::failures;
}
