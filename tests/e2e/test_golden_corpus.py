"""Golden corpus self-consistency gate (MM-T03).

Thin wrapper around tools/oracle/verify_golden — fixture integrity (sha256,
container metadata, decoded length), oracle self-drift, pyloudnorm/scipy
cross-checks, ST anchors, band recompute, album/pairing structure, physics
invariants, and bit-exact regeneration from the catalog seeds. This is the
pytest entry point for running the golden-corpus harness in CI.

Engine golden ACs must assert measured values against
fixtures/expected/golden.json within fixtures/expected/tolerances.json —
never against re-derived expectations from the implementation itself
(WORKER-DIRECTIVES.md golden discipline).
"""
import json
import pathlib
import sys

ROOT = pathlib.Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools" / "oracle"))

import verify_golden  # noqa: E402


def _run_core(rep: verify_golden.Reporter) -> None:
    doc = json.loads(verify_golden.GOLDEN.read_text(encoding="utf-8"))
    tol = json.loads(
        (verify_golden.FIXTURES / "expected" / "tolerances.json")
        .read_text(encoding="utf-8"))
    for fid, f in sorted(doc["fixtures"].items()):
        verify_golden.verify_fixture(rep, fid, f, tol)
    verify_golden.verify_album(rep, doc)
    verify_golden.verify_pairing(rep, doc)
    verify_golden.verify_invariants(rep, doc)


def test_golden_corpus_self_consistent():
    rep = verify_golden.Reporter()
    _run_core(rep)
    assert not rep.failures, "\n".join(
        f"{s} {c}: {d}" for s, c, _, d in rep.failures)


def test_golden_corpus_reproducible():
    # Byte-identical regeneration from catalog + seeds (re-runs the full
    # generator — slower; CI keeps it, local runs may deselect).
    rep = verify_golden.Reporter()
    verify_golden.regen_check(rep)
    assert not rep.failures, "\n".join(
        f"{s} {c}: {d}" for s, c, _, d in rep.failures)
