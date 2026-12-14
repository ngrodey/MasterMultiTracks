# MasterMultitracks — Owner Feature List (verbatim, 2026-11-27)

Product intent: a similar product to Hot Spotter (https://hotspotter.studio) — a desktop
loudness/tone analysis app for albums and discographies. This file is the OWNER-SOURCE
requirements document; cards reference it, do not retype it into card bodies.

## Analysis & measurement
- Batch-scans an entire album folder or discography in seconds — drag-and-drop, or Analyze Folder/Files buttons
- Formats: WAV, AIFF, FLAC, MP3; auto-detects WAV+MP3 pairs of the same song and shows them as one track; prompts you when a folder mixes lossy/lossless (since MP3s can meter louder)
- EBU R 128 / integrated LUFS industry-standard engine, 100% offline on your machine
- Per track: integrated LUFS, true peak (dBTP), loudness range (LRA), short-term loudness over time, dynamics (PSR), and 5-band tonal balance (sub, bass, low-mid, high-mid, high)
- Per album: mean loudness, loudness spread, and full change history between analysis runs
- Incremental "Refresh Analysis" — only re-measures files that changed; stays smooth with hundreds of tracks

## Comparison & context
- Everything measured against the album's own average (not a dogmatic −14 LUFS target)
- Reference tracks: load one song or a whole reference album; compare loudness, dynamics, bass levels, and a visual EQ spectrum against it; toggle references on/off and choose Spectrum vs. Loudness vs. both
- Custom LUFS target: click the album average and type your own number
- Tracks that drift loud/quiet get flagged with alert chips — Loud, Quiet, Clip — clickable to filter, and acknowledgeable (click a colored Gain/Bass/Sub value to stop it being flagged when the difference is intentional)
- Exclude tracks from the album average, with an A/B switch to flip exclusion off

## Visualization
- Loudness-tinted "DJ-style" waveforms: blue = quiet, green = on average, amber = running hot
- Sortable tracklist of tinted waveforms + Track Details view with stats and suggestions
- Visual EQ spectrum view, always on, with per-track vs. album-band comparison
- Seven palettes (Thermal, Fire, Ice, Royal, Mono, Slate, Color-blind) in dark or light; a custom palette on the Unlimited tier
- Customizable Views — pick which stats show in the tracklist and details panes
- App-wide zoom (Cmd+/Cmd-/Cmd0) that persists

## Workflow
- Trim feature: drag handles to exclude long intros/outros from readings instantly — no re-export/re-analyze loop; keyboard shortcuts to trim across an album, and A/B trimmed vs. full versions
- Spot Markers: press S while playing to mark a timestamp, hover the spectrum + S to mark a frequency, or right-click to place; drop notes on spots
- Integrated audio player for listen-back and sequencing decisions
- Spot Report export: interactive HTML-style report, or copy-paste into notes/chat; includes alert counts, filterable by alerts/notes
- Mix Suggestions per track (dismissable, restorable); Recent Albums list (last 10)
- Add Tracks to an open analysis — grow a comparison across folders
- Full history: watch levels change across re-masters; reports/history stay readable even after free tracks run out

## Reference product facts (Hot Spotter, for parity awareness)
- Native desktop app; fully offline analysis; online only for updates/license/usage reports
- macOS 13+ (Apple Silicon + Intel) and Windows 10/11 x64
- Free tier 20 tracks per computer; 20-track packs $5; Unlimited $19 (2 computers, custom colors); no subscription
- Free-track counting rules: file name inside album folder counted once; WAV+MP3 pair counts once; references and failed runs never count; reports/history stay readable after free tracks run out
- Built by a DJ/producer (Chris / DJ Cutman); marketing angle: consistency across an album improves streaming performance, algorithms punish skip-worthy inconsistency

## Owner platform assumption (to be confirmed)
Primary target: Windows 10/11 x64 (owner's machine). macOS support is Hot Spotter parity, treat as later milestone unless owner says otherwise.
