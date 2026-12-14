# WORKER-DIRECTIVES — Directives for implementation workers on MasterMultitracks

(To be placed at repo root as `AGENTS.md` / `CLAUDE.md` once the owner approves that write —
root agent-instruction files require explicit human approval; see kanban handoff for task
t_58ae556f. Until then, workers load this file directly.)

Read `docs/specs/00-index.md` first. The specs under `docs/specs/` are the **authority for
behavior**; `docs/OWNER-FEATURE-LIST.md` is the source of intent — link to it, never retype it
into code comments, card bodies, or PRs.

## Phase discipline (SDD)

1. A change that alters behavior must update the relevant spec **in the same branch** (spec
   commit before implementation commits). Cite the AC ids you satisfy in the commit body.
2. An AC marked `golden` must not be closed by a unit test against your own implementation —
   it must assert against the reference values in the fixture suite (`MM-T03` harness).
3. If implementation reveals a spec gap, update the spec (and the OQ table in the index if it's
   an open question) rather than silently choosing behavior. Genuine owner decisions: mark
   `OPEN QUESTION` and proceed on the recommended default — never stall the branch on them.
4. DEFERRED items (free tier, packs, licensing, custom palette tier — OQ-22) get architecture
   reservations only. Do not build gating UI.

## Engine purity — hard rules (CI-enforced)

The measurement engine is a pure library boundary:

- **Offline:** no HTTP/socket/DNS calls anywhere in the analysis path. Allowed network module:
  the app updater only (and future license module, deferred). CI job runs the full analyze
  flow with network disabled (AC-AM-026).
- **Deterministic:** same input bytes + same params → bit-identical outputs, across runs and
  machines. No wall-clock, no RNG, no ambient-config reads inside the engine; time is applied
  by the caller (runs/snapshots).
- **No side channels:** engine takes file paths + params, returns plain data structs. No UI
  imports, no DB imports, no filesystem writes. The store/service layer sits outside.
- **Import-graph guards** (fail the build): engine → {UI, DB, network}; history/report modules
  → licensing/quota (AC-WF-014 — history and reports stay readable regardless of any future
  quota; this is a product invariant, not a nice-to-have).
- **Metric changes require golden tests** against ffmpeg `ebur128`/pyloudnorm reference values
  within spec tolerances (±0.1 LU integrated/ST, ±0.5 LU LRA, ±0.1 dBTP). Never widen a
  tolerance to make a test pass — fix the engine or update the spec with an explicit decision.

## UI testability

- Every interactive element gets a stable JUCE `ComponentID` (`setComponentID` — the native form
  of the testid convention; pattern: `<area>-<component>-<element>`, e.g. `cc-chip-clip`,
  `wf-trim-in-handle`). e2e tests select on componentID only — never on styling or text that
  palettes/i18n can change.
- All color/spacing/typography comes from palette/design tokens; tests may assert token values
  (e.g., the color-blind contrast test AC-VZ-009) but never hard-coded hex in components.
- Component tests for every AC marked `component`; e2e for every `e2e` AC on the **componentID
  harness** — an in-process JUCE `UnitTest` harness that drives the command registry and queries
  components by `ComponentID` (native app, no webview: Playwright is superseded — PLAN §1 R-2;
  harness bootstrap ships in MM-T01, suite in MM-T32; Windows CI runner); the
  restart-persistence matrix (acks, exclusions, target, trims, zoom, palettes) runs in CI.
- Waveforms/spectrum render only from stored analysis artifacts — the UI process never decodes
  audio and never re-measures.

## Commit conventions

`<type>(<area>): <imperative summary>` — areas: `analysis`, `compare`, `viz`, `workflow`, `app`,
`specs`, `infra`. Examples:

- `feat(analysis): BS.1770-4 integrated loudness with gating` — body cites `AC-AM-013`
- `fix(viz): re-tint tiles on exclusion A/B flip` — body cites `AC-VZ-002`, `AC-CC-015`
- `docs(specs): answer OQ-07 PSR definition`

Enforced by commitlint (MM-T01). Spec-file changes always precede implementation commits on the
same branch. Summary ≤ 72 chars; cite AC/EC/OQ ids in the body.

## Platform & tiering notes

- Windows 10/11 x64 is the MVP target (OQ-25); keep platform-specific code behind one facade.
- Keyboard: Ctrl-based bindings at MVP; Cmd variants are macOS milestone work, keep them in the
  same keymap table.
- Per-run accounting rows are written unconditionally (AM §6) — future licensing reads them.

## Definition of done (per card)

Every cited AC green in CI · no new CI-guard violations · spec updated if behavior was
clarified · no DEFERRED functionality introduced · PR description lists AC ids and their test
files.
