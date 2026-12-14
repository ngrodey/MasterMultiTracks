#!/usr/bin/env python3
"""ctest stage wrapper — runs one CTest label stage (unit|golden|e2e) and keeps
M0 scaffold honest: an EMPTY stage (ctest rc 8, "No tests were found") is green
with a loud banner, because the golden/e2e corpora land in MM-T03/MM-T32. Any
other non-zero ctest result fails the stage.

Usage: ctest_stage.py <label> [--build-dir DIR] [--config Debug]
"""
import argparse
import subprocess
import sys


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("label")
    ap.add_argument("--build-dir", default="build")
    ap.add_argument("--config", default="Debug")
    args = ap.parse_args()

    cmd = ["ctest", "--test-dir", args.build_dir, "-C", args.config,
           "-L", args.label, "--output-on-failure"]
    proc = subprocess.run(cmd, capture_output=True, text=True)
    sys.stdout.write(proc.stdout)
    sys.stderr.write(proc.stderr)

    if proc.returncode == 8 and "No tests were found" in (proc.stdout + proc.stderr):
        print(f"[STAGE {args.label}] EMPTY SUITE — 0 tests, treated green "
              f"(scaffold M0; corpora land MM-T03/MM-T32)")
        return 0
    if proc.returncode != 0:
        print(f"[STAGE {args.label}] FAILED (ctest rc {proc.returncode})", file=sys.stderr)
        return proc.returncode
    print(f"[STAGE {args.label}] green")
    return 0


if __name__ == "__main__":
    sys.exit(main())
