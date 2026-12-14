#!/usr/bin/env python3
"""commitlint — area-prefix enforcement (WORKER-DIRECTIVES "Commit conventions",
card MM-T01: "commitlint area prefixes").

Format: <type>(<area>): <imperative summary>
  types: feat fix docs test chore perf refactor build ci style revert
  areas: analysis compare viz workflow app specs infra
  summary <= 72 chars

Usage:
  commitlint.py --messages-file FILE   validate one message per line
  commitlint.py --last N               validate the last N commits (HEAD)
  commitlint.py --range A..B           validate a commit range
"""
import argparse
import re
import subprocess
import sys

TYPES = r"feat|fix|docs|test|chore|perf|refactor|build|ci|style|revert"
AREAS = r"analysis|compare|viz|workflow|app|specs|infra"
SUBJECT_RE = re.compile(rf"^({TYPES})\(({AREAS})\): \S.*$")

SKIP_PREFIXES = ("Merge ", "Revert \"", "fixup!", "squash!")


def validate(message: str) -> str | None:
    subject = message.strip().splitlines()[0] if message.strip() else ""
    if not subject:
        return "empty commit message"
    if subject.startswith(SKIP_PREFIXES):
        return None
    if not SUBJECT_RE.match(subject):
        return (f"subject does not match '<type>({AREAS.replace(chr(124), '/')}): summary': "
                f"{subject!r}")
    if len(subject) > 72:
        return f"subject {len(subject)} chars > 72: {subject!r}"
    return None


def main() -> int:
    ap = argparse.ArgumentParser()
    g = ap.add_mutually_exclusive_group(required=True)
    g.add_argument("--messages-file")
    g.add_argument("--last", type=int)
    g.add_argument("--range")
    args = ap.parse_args()

    messages = []
    if args.messages_file:
        with open(args.messages_file, encoding="utf-8") as f:
            raw = f.read()
        sep = "\x00" if "\x00" in raw else "\n"
        messages = [m for m in raw.split(sep) if m.strip()]
    else:
        spec = (f"HEAD~{args.last}..HEAD" if args.last else args.range)
        out = subprocess.run(
            ["git", "log", "--format=%B%x00", spec],
            capture_output=True, text=True, encoding="utf-8", check=True).stdout
        messages = [m for m in out.split("\x00") if m.strip()]

    bad = 0
    for msg in messages:
        err = validate(msg)
        if err:
            bad += 1
            print(f"COMMITLINT FAIL: {err}", file=sys.stderr)
    if bad:
        print(f"commitlint: {bad}/{len(messages)} message(s) rejected", file=sys.stderr)
        return 1
    print(f"commitlint: {len(messages)} message(s) OK")
    return 0


if __name__ == "__main__":
    sys.exit(main())
