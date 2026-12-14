#!/usr/bin/env python3
"""Engine import-graph purity guard — AC-AM-027 (ci-check) + WORKER-DIRECTIVES
"Engine purity — hard rules". Fails the build (exit 1) when:

  1. engine modules (src/decoder, src/engine/**) import UI, DB, or network:
     - JUCE GUI/network modules (juce_gui_*, juce_network), juce::URL/HTTP/Socket
     - SQLite headers, sqlite3_* calls
     - cross-container includes into mm/app, mm/store, mm/scan, mm/ui, mm/player
     - raw network APIs (wininet/winhttp/winsock/ws2_32/getaddrinfo/curl/socket())
  2. report/history modules (src/report, and src/store history rows are exempt
     — they own the data) reference licensing/quota identifiers (AC-WF-014).

Comment/line-comment content is stripped before matching so documentation of
the rules never trips the guard.

Usage: purity_guard.py [REPO_ROOT]
"""
import re
import sys
from pathlib import Path

ENGINE_DIRS = ["src/decoder", "src/engine"]
REPORT_DIRS = ["src/report", "src/albummodel", "src/alertengine"]  # history/report lane (CTX)

# (regex, human rule) — matched against comment-stripped source
ENGINE_FORBIDDEN = [
    (re.compile(r'#\s*include\s*[<"]juce_gui_'), "engine must not import JUCE GUI (no UI)"),
    (re.compile(r'#\s*include\s*[<"]juce_network'), "engine must not import juce_network"),
    (re.compile(r'juce::(URL|HTTPS?|Socket|GQT?)\b'), "engine must not use juce URL/HTTP/Socket"),
    (re.compile(r'#\s*include\s*[<"]sqlite3'), "engine must not import SQLite (DB is outside)"),
    (re.compile(r'\bsqlite3_[a-z_]+\s*\('), "engine must not call SQLite APIs"),
    (re.compile(r'#\s*include\s*[<"](mm/(app|store|scan|ui|player)/|juce_audio_devices)'),
     "engine must not include app/store/scan/ui/player headers"),
    (re.compile(r'\b(wininet|winhttp|winsock2?|ws2tcpip|windows_[iI]net)\b', re.IGNORECASE),
     "engine must not reference Windows network APIs"),
    (re.compile(r'#\s*include\s*[<"]curl/'), "engine must not import libcurl"),
    (re.compile(r'\b(getaddrinfo|WSAStartup|closesocket|connect|sendto|inet_pton)\s*\('),
     "engine must not call raw socket APIs"),
]

REPORT_FORBIDDEN = [
    (re.compile(r'\b(quota\w*|licens\w*|entitlement\w*)\b', re.IGNORECASE),
     "report/history modules must not reference licensing/quota (AC-WF-014)"),
]

LINE_COMMENT = re.compile(r'//[^\n]*')
BLOCK_COMMENT = re.compile(r'/\*.*?\*/', re.DOTALL)


def strip_comments(text: str) -> str:
    text = BLOCK_COMMENT.sub(lambda m: "\n" * m.group(0).count("\n"), text)
    return LINE_COMMENT.sub("", text)


def scan(root: Path, dirs, rules):
    violations = []
    for d in dirs:
        base = root / d
        if not base.is_dir():
            continue
        for path in sorted(base.rglob("*")):
            if path.suffix.lower() not in (".c", ".cc", ".cpp", ".h", ".hpp", ".inl"):
                continue
            body = strip_comments(path.read_text(encoding="utf-8", errors="replace"))
            for lineno, line in enumerate(body.splitlines(), 1):
                for rx, rule in rules:
                    if rx.search(line):
                        violations.append((path.relative_to(root), lineno, rule, line.strip()))
    return violations


def main() -> int:
    root = Path(sys.argv[1] if len(sys.argv) > 1 else Path.cwd()).resolve()
    bad = 0
    for kind, dirs, rules in (("engine", ENGINE_DIRS, ENGINE_FORBIDDEN),
                              ("report/history", REPORT_DIRS, REPORT_FORBIDDEN)):
        for path, lineno, rule, line in scan(root, dirs, rules):
            bad += 1
            print(f"PURITY VIOLATION [{kind}] {path}:{lineno}: {rule}\n    {line}")
    if bad:
        print(f"purity guard: {bad} violation(s) — build fails (AC-AM-027 / AC-WF-014)",
              file=sys.stderr)
        return 1
    print("purity guard: engine and report/history import graphs clean")
    return 0


if __name__ == "__main__":
    sys.exit(main())
