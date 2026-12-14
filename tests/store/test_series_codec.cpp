// Series BLOB codecs: round-trip, determinism, malformed-input rejection,
// and DB persistence through Store::writeSeries/readSeries (ADR-0003 grids).
#include "test_util.h"

#include "mm/store/SeriesCodec.h"

#include <cmath>

using namespace mm::store;

int main()
{
    try {
    // ---- f32 grid round-trip + determinism -------------------------------
    std::vector<float> f = {-45.5f, -18.25f, 0.0f, -0.1f, -90.0f};
    const auto b1 = encodeF32Array(f);
    const auto b2 = encodeF32Array(f);
    tst::check(b1 == b2, "f32 encode is deterministic (byte-identical)");
    tst::check(b1.size() == f.size() * 4, "f32 blob length == 4n");
    const auto fback = decodeF32Array(b1.data(), static_cast<int>(b1.size()));
    tst::check(fback == f, "f32 round-trip exact");

    // empty vector -> empty blob -> empty vector
    const auto e = encodeF32Array({});
    tst::check(e.empty(), "empty f32 -> empty blob");
    tst::check(decodeF32Array(nullptr, 0).empty(), "empty blob -> empty f32");

    // malformed size must throw
    bool threw = false;
    try
    {
        decodeF32Array(b1.data(), static_cast<int>(b1.size()) - 1);
    }
    catch (const SeriesCodecError&)
    {
        threw = true;
    }
    tst::check(threw, "f32 decode rejects partial element");

    // ---- i16 waveform buckets (interleaved min,max pairs) ------------------
    std::vector<std::int16_t> i16 = {-32768, -1200, 0, 2, -1, -3};
    const auto ib = encodeI16Array(i16);
    std::size_t buckets = 0;
    const auto pairs = decodeWavePeakPairs(ib.data(), static_cast<int>(ib.size()), buckets);
    tst::check(buckets == i16.size() / 2, "wave_peak bucket count == pairs");
    tst::check(pairs == i16, "i16 round-trip exact");
    threw = false;
    try
    {
        decodeWavePeakPairs(encodeI16Array({1}).data(), 2, buckets);
    }
    catch (const SeriesCodecError&)
    {
        threw = true;
    }
    tst::check(threw, "wave_peak rejects odd i16 count");

    // ---- 5-band frames (band-major) ----------------------------------------
    std::vector<std::vector<float>> bands = {
        {-60.0f, -59.5f}, {-40.0f, -41.0f}, {-30.0f, -30.5f}, {-20.0f, -21.5f}, {-10.0f, -9.0f}};
    const auto bb = encodeBandFrames5(bands);
    tst::check(bb.size() == 5 * 2 * sizeof(float), "band blob == 5*n*4 bytes");
    const auto bback = decodeBandFrames5(bb.data(), static_cast<int>(bb.size()));
    tst::check(bback == bands, "5-band round-trip preserves band order");
    threw = false;
    try
    {
        encodeBandFrames5({{1.0f}, {2.0f}}); // ragged grids
    }
    catch (const SeriesCodecError&)
    {
        threw = true;
    }
    tst::check(threw, "band encode rejects ragged grids");

    // ---- u16 spectrum frames ------------------------------------------------
    std::vector<std::uint16_t> spec(256 * 3, 0);
    spec[0] = 1;
    spec[255] = 65535;
    spec[512] = 7;
    const auto sb = encodeU16Array(spec);
    std::size_t cols = 0;
    const auto sback = decodeSpectrumFrames(sb.data(), static_cast<int>(sb.size()), cols);
    tst::check(cols == 3, "spectrum cols derived from length (256 bins)");
    tst::check(sback == spec, "spectrum round-trip exact");
    threw = false;
    try
    {
        decodeSpectrumFrames(sb.data(), static_cast<int>(sb.size()) - 2, cols);
    }
    catch (const SeriesCodecError&)
    {
        threw = true;
    }
    tst::check(threw, "spectrum rejects partial 256-bin column");

    // ---- DB persistence round-trip ------------------------------------------
    tst::TempDb tmp("codec");
    auto db = Store::open(tmp.file());
    AlbumRow a;
    a.name = "A";
    a.folderPath = "G:\\a";
    a.addedAtMs = 1;
    const auto albumId = db.insertAlbum(a);
    TrackRow t;
    t.albumId = albumId;
    t.stem = "s";
    t.displayName = "S";
    t.addedAtMs = 1;
    const auto trackId = db.insertTrack(t);
    VariantRow v;
    v.trackId = trackId;
    v.path = "G:\\a\\s.wav";
    v.format = "wav";
    v.codecClass = "lossless";
    v.size = 10;
    v.mtimeNs = 20;
    const auto variantId = db.upsertVariant(v);
    const auto runId = db.startRun(albumId, "initial", 1);
    MeasurementRow m;
    m.trackId = trackId;
    m.variantId = variantId;
    m.runId = runId;
    m.integratedLufs = -11.0;
    m.truePeakDbtp = -1.0;
    m.engineVer = 1;
    const auto measId = db.insertMeasurement(m);

    SeriesRow s;
    s.measurementId = measId;
    s.gridMs = 100;
    s.sampleRate = 44100;
    s.momentaryDb = f;
    s.shortTermDb = {-25.0f, -24.0f};
    s.msLinear = {0.001f, 0.002f};
    s.wavePeak = i16; // 2 buckets of (min,max)
    s.bandFrames = bands;
    s.spectrumFrames = spec;
    // waveRms left empty -> stored NULL
    db.writeSeries(s);

    auto sback2 = db.readSeries(measId);
    tst::check(sback2.has_value(), "series row read back");
    tst::check(sback2->momentaryDb == f && sback2->shortTermDb == s.shortTermDb
                   && sback2->msLinear == s.msLinear,
               "f32 grids survive DB round-trip");
    tst::check(sback2->wavePeak == i16 && sback2->bandFrames == bands
                   && sback2->spectrumFrames == spec,
               "i16/band/spectrum survive DB round-trip");
    tst::check(sback2->waveRms.empty(), "absent nullable blob stays NULL/empty");
    tst::check(sback2->gridMs == 100 && sback2->sampleRate == 44100, "grid meta intact");

    tst::done("store-series-codec");
    }
    catch (const std::exception& e)
    {
        std::printf("FAIL UNCAUGHT: %s\n", e.what());
        ++tst::failures;
    }
    return tst::failures;
}
