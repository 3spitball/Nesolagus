# Changelog

All notable changes to Nesolagus are recorded here. Release versions come from
`src/version.hpp`; historical verification logs and archive hashes are in
[VERIFICATION.md](VERIFICATION.md).

## Unreleased — Phase 2 adaptive time management (after v1.0.1)

Behavioral clock work on `main`; `src/version.hpp` remains `1.0.1` until the
next release. Presets, style profiles, opening book, search/eval, and
selection parameters are unchanged.

### Changed

- Adaptive clock budgets (`src/time.*`): replaced the fixed 200 ms reserve and
  the 400 ms 50%/80% cap cliff with a reserve of
  `clamp(remaining/24, 220, 320)` on top of `MoveOverhead`; spendable time is
  spread over 64 moves in sudden death or 40 moves with increment (or
  `movestogo`), plus 3/4 of the increment. Clock mode scales by a pre-search
  complexity curve (`0.25 + 0.62*c + 2.20 * smoothstep((c - 0.69) / 0.06)`)
  and caps one move smoothly from 50% to 80% of spendable time over
  150–800 ms. Hard time is `min(cap, soft + max(2, soft/4))`. Fixed `movetime`
  keeps its v1 mapping (`factor * (1 + 0.30 * complexity)` of
  `movetime - MoveOverhead`).
- Clock partial depth-1 retention (`src/search.*`, `src/uci.cpp`): when a
  clock-mode hard deadline interrupts depth 1, completed root moves keep their
  real scores and feed selection normally (`keep_partial_first`). Fixed
  `movetime`/depth/nodes/infinite searches, external `stop`, and node limits
  remain all-or-nothing.
- The synchronous zero-budget emergency path is kept only for clocks at or
  below `MoveOverhead` plus the 220 ms reserve floor (or sub-floor `movetime`);
  in clock mode it can retain partial depth-1 candidates too.

### Tests

- Added/updated C++ tests for adaptive allocation, reserve growth/saturation,
  smooth cap ramp, pre-search complexity curve, extreme/NaN/inf inputs, a
  latency/margin reserve sweep, simulated `1+0`/`3+2`/`5+3`/`movestogo` clock
  sequences with injected latency, partial depth-1 retention (clock opt-in,
  opt-out, node-limit exclusion, completed depth-1), and zero-budget UCI
  retention. Suite: 86 C++ unit cases, 13 Python tool unit tests.

### Evidence

- Local `v2g` 560-game `1+0` round-robin (20 games/pairing): 0 time
  losses/anomalies and 0 probability issues; 15/56,977 fallbacks (0.026%; at
  most 6 in any level; L6–L8 none), down from 4,796/63,725 (7.53%) on the
  v1.0.1 baseline; worst own-clock margin 247 ms; max response latency 72 ms;
  latency rose across all five complexity buckets. Local `v2g` `3+2` and `5+3`
  increment round-robins (56 games each): 0 fallbacks, 0 time losses/anomalies,
  0 probability issues, worst own-clock margins 742 ms and 997 ms; latency rose
  across all five buckets at both TCs.
- Post-cleanup Release binary 56-game `1+0` smoke: 0 fallbacks/anomalies,
  worst own-clock margin 282 ms, latency rising across all five buckets. Local
  CTest: Release, Debug, and ASan+UBSan all 9/9.
- Details and protocols are in [VERIFICATION.md](VERIFICATION.md).

## v1.0.1 — 2026-12-24

Correctness, tooling, identity, and documentation patch. No level preset,
selection parameter, opening-book line, or time-management parameter changed.

### Fixed

- FEN parsing now rejects positions where the side not to move is in check
  (`src/board.cpp`).
- Quiescence search lets stalemate override the stand-pat beta cutoff, so a
  stalemated side scores exactly 0 instead of a static-score win/loss
  (`src/search.cpp`).
- `tools/neso_harness.py`: `engine_spec_fingerprint` resolves `dir=`-relative
  engine/argument files and PATH-resolved commands so resume checks cannot
  reuse stale results; `pair_elo` requires both engines to have games.
- `tools/package_release.py` rejects a package label that differs from the
  binary's `--version` or UCI `id name`.
- `tools/human_eval.py` policy-metric tie-breaking uses the actual `deep`
  field; malformed/partial report edge cases no longer drop probability issues.

### Changed

- Single version source: `src/version.hpp` holds the engine name, author, and
  `kEngineVersion` (`1.0.1`). `src/presets.hpp` no longer defines identity;
  its preset table is unchanged and guarded by a test.
- CMake project version, CI workflows, and `tools/package_release.py` read
  `kEngineVersion` from `src/version.hpp`; CI tag builds fail unless the tag is
  `v<version>`. Engine `id name`, `--version`, package label, and tag now
  agree (`Nesolagus 1.0.1`).
- Engine refactors: shared `has_any_legal_move` early-exit probe in movegen;
  shared ASCII helpers in `src/text.hpp`; book/movegen emit through small
  helper paths. Semantics-preserving apart from the fixes above.
- Dev tooling: binary/spec fingerprints in match and human-eval metadata;
  PGN move numbering derived from FEN; paired blunder-delta statistics; shared
  complexity bucketing; Stockfish cache schema bumped to 2 (old caches are
  invalidated); clocked self-play rejects fixed-mode-only flags; decision
  probability issues counted without a 20-sample cap in the total.
- Tests: added `qsearch_stalemate_overrides_stand_pat_cutoff`, early
  legal-move probe checks, frozen v1 preset table guard, version/packager
  checks, and 13 Python tool unit tests (`tool_unit_tests`). Current suite:
  9 CTest targets, 78 C++ unit cases, 13 Python tool unit tests.
- Docs: README reduced to a concise guide; recorded local/CI verification and
  release logs moved to `docs/VERIFICATION.md`; this changelog added;
  `docs/DESIGN.md` keeps architecture/current behavior; `docs/HUMANLIKENESS.md`
  is marked as the frozen v1.0.0 report.

### Evidence note

The frozen v1.0.0 calibration report and its numbers are unchanged. `v1.0.0`
evidence remains authoritative at tag `v1.0.0` (commit `9294130`); `src/presets.hpp`,
`src/uci.cpp`, `src/main.cpp`, and tests changed for identity/refactors as
described above.

## v1.0.0 — 2026-12-24

First public release.

### Added

- Dependency-free C++17 UCI chess engine (single native binary): 0x88 board,
  FEN validation, legal move generation, make/unmake, Zobrist hashing, perft,
  repetition/fifty-move/insufficient-material rules.
- Iterative-deepening PVS search with exact open-window root candidates,
  quiescence search, transposition table, handcrafted tapered evaluation, and
  `go` depth/nodes/movetime/clock/infinite/searchmoves plus `stop`/`isready`.
- Human move-selection layer: 8 frozen level presets, 3 style profiles,
  seeded noise/temperature shortlist softmax, temptation mistake channel, mate
  lock, complexity and clock-pressure scaling, decision log (`debug on`), and
  an embedded 56-line hand-curated opening book (332 positions).
- Clock-safety design with `MoveOverhead`, a 200 ms reserve, low-clock cap,
  and synchronous zero-budget emergency replies (zero time losses in recorded
  testing).
- Offline calibration tooling and frozen report (`docs/HUMANLIKENESS.md`):
  anchor/round-robin matches, clocked self-play/soak, CC0 Lichess held-out
  human-move benchmark, and documented weak/failed metrics. Presets are
  working rating targets and behavioral labels, not calibrated FIDE ratings.
- Deterministic release packager (`tools/package_release.py`) producing
  `nesolagus-v1.0.0-{linux-x64,win64}` archives with `.sha256` checksums and
  extraction/UCI/`--version` verification; four-job GitHub Actions CI
  (Linux GCC/Clang, Windows MSVC, Linux ASan+UBSan).

### Known issue

The v1.0.0 engine reported `Nesolagus 0.1.0` in `id name` and `--version`
while the tag, packages, and docs were labeled v1.0.0. Fixed in v1.0.1.
