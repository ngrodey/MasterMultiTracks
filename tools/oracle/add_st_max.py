"""MM-T06: add golden.st_max_lufs (max of the ffmpeg ebur128 ST series) to every
fixture block in fixtures/expected/golden.json — the oracle-grounded Max S that
AC-AM-017's PSR gate needs (st_anchors sample single time points and do not
bound Max S on non-stationary fixtures; see the AM §1 spec note raised by MM-T06).

Additive-only: every existing key/value is preserved byte-for-byte; exactly one
new line appears per fixture, inside its "golden" object. Audio files are NOT
touched (corpus sha256 integrity unaffected — verify_golden.py check 1 passes).
Measurement truth stays the ffmpeg ebur128 oracle stream with the pinned
toolchain (MM-T03 handoff: ffmpeg 8.0.1-full); self-drift vs stored
integrated/TP within 0.01 is asserted before writing (same band as
verify_golden.py check 3).

Placement is VERIFIED line-oriented rather than trusting json.dumps ordering:
the corpus is machine-generated with sort_keys=True, so inside the "golden"
object the new key sorts directly after "true_peak_dbtp" — which is golden's
last key, so the pre-existing true_peak_dbtp line gains a trailing comma and
the new line closes the block. cross_check blocks (which also end in
true_peak_dbtp) must NOT be touched: brace-depth tracking distinguishes them.

Run:  python tools/oracle/add_st_max.py   (idempotent; re-run is a no-op)
"""
from __future__ import annotations

import json
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import oracle  # noqa: E402

ROOT = Path(__file__).resolve().parents[2]  # repo root (tools/oracle/ -> repo)
GOLDEN = ROOT / "fixtures" / "expected" / "golden.json"


def main() -> int:
    text = GOLDEN.read_text(encoding="utf-8")
    if '"st_max_lufs":' in text:
        print("st_max_lufs already present; no-op")
        return 0
    doc = json.loads(text)

    # 1. Compute st_max from the oracle stream; self-drift check vs stored I/TP.
    updates: dict[str, float] = {}
    for fid, f in doc["fixtures"].items():
        ebr = oracle.ffmpeg_ebur128(ROOT / "fixtures" / f["path"])  # paths are fixtures/-relative (verify_golden.py FIXTURES convention)
        st = ebr["st_values"]
        expected_len = f["expected_st_len_engine"]
        # ffmpeg's printed S stream may lead by priming frames; the engine grid
        # (OQ-27) names windows fully inside the audio. Max over the tail slice
        # of exactly expected_st_len_engine samples.
        assert len(st) >= expected_len, (fid, len(st), expected_len)
        vals = st[-expected_len:]
        updates[fid] = round(max(vals), 3)
        print(f"st_max {fid}: {updates[fid]}")

        g = f["golden"]
        if abs(ebr["integrated_lufs"] - g["integrated_lufs"]) > 0.01:
            print(f"SELF-DRIFT integrated {fid}", file=sys.stderr)
            return 1
        if abs(ebr["true_peak_dbtp"] - g["true_peak_dbtp"]) > 0.01:
            print(f"SELF-DRIFT tp {fid}", file=sys.stderr)
            return 1

    # 2. Line-oriented insertion (preserves every other byte of the corpus).
    #    Depth map: top-level object = 1; `"fixtures": {` opens it to 2; each
    #    fixture block opens at depth 2 and its direct keys sit at depth 3;
    #    keys INSIDE a fixture's "golden" object are at depth 4. cross_check
    #    keys share depth 4 — distinguish by an explicit in-golden flag
    #    opened on `"golden": {` (seen at depth 3) and closed when the golden
    #    block closes (depth back to 3).
    lines = text.splitlines(keepends=True)
    out: list[str] = []
    depth = 0
    fixture_id: str | None = None
    in_golden = False
    inserted: set[str] = set()

    for ln in lines:
        t = ln.strip()

        if depth == 2 and t.endswith(": {") and t.startswith('"'):
            fixture_id = t[1:t.find('":')]
        elif depth == 3 and t == '"golden": {' and fixture_id is not None:
            in_golden = True

        out.append(ln)
        if (in_golden and depth == 4 and t.startswith('"true_peak_dbtp":')
                and fixture_id in updates):
            out[-1] = ln.replace("\n", ",\n") if ln.endswith("\n") else ln + ","
            indent = ln[: len(ln) - len(ln.lstrip())]
            nl = "\r\n" if ln.endswith("\r\n") else "\n"
            out.append(f'{indent}"st_max_lufs": {updates[fixture_id]}{nl}')
            inserted.add(fixture_id)

        for chx in t:
            if chx == "{":
                depth += 1
            elif chx == "}":
                depth -= 1
                if in_golden and depth <= 3:
                    in_golden = False
                if depth <= 2:
                    fixture_id = None

    assert inserted == set(updates), (len(inserted), len(updates))

    GOLDEN.write_text("".join(out), encoding="utf-8", newline="")

    # 3. Re-parse sanity: values intact, st_max present everywhere in golden.
    doc2 = json.loads(GOLDEN.read_text(encoding="utf-8"))
    assert set(doc2["fixtures"]) == set(doc["fixtures"])
    for fid, f in doc2["fixtures"].items():
        orig = doc["fixtures"][fid]
        for k, v in orig.items():
            if k == "golden":
                continue
            assert f[k] == v, (fid, k)
        for k, v in orig["golden"].items():
            assert f["golden"][k] == v, (fid, k)
        assert f["golden"]["st_max_lufs"] == updates[fid], fid
        assert "st_max_lufs" not in f.get("cross_check", {}), fid
    print(f"golden.json updated: st_max_lufs added to {len(doc['fixtures'])} golden blocks")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
