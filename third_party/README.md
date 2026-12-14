# third_party — vendored dependencies (STO lane)

Zero-copyleft policy per ADR-0001 consequences: libebur128 (MIT), SQLite (public domain).
JUCE 9.0.4 is NOT vendored — it is pulled by FetchContent from the pinned tag in the root
CMakeLists.txt (equinox-dpeq pattern).

| Library | Version | Source | License |
|---|---|---|---|
| libebur128 | v1.2.6 | https://github.com/jiixyj/libebur128/archive/refs/tags/v1.2.6.zip | MIT (`libebur128/COPYING`) |
| SQLite | 3.54.1 amalgamation | https://sqlite.org/2026/sqlite-amalgamation-3540100.zip | Public domain |

Vendored file checksums (sha256), recorded at vendor time 2026-12-03:

```
c2fc562f1088cacab4d21250b6e04996ef36c7694ea901e08cc4d64eb542b78d  libebur128/ebur128/ebur128.c
a988fa03828bcdd6258e6c52300d709a58727272a9ce6cd3fbf351f090517111  libebur128/ebur128/ebur128.h
0c657666d819f261cc4007526ad57e1669de9949df7a8ea847aa284a2bf0ee52  sqlite3/sqlite3.c
d6c84557261893439b341d2e6c35187ae3ea24fbfd843ad94616f72d89242b8c  sqlite3/sqlite3.h
```

Update procedure: re-download from the source URL, re-verify the checksum changed as
expected, keep the `CMakeLists.txt` shims (we do not use upstream build systems).
