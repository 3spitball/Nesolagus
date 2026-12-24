# Nesolagus

Nesolagus is a small, dependency-free UCI chess engine written in C++17. The
goal is a lightweight, handcrafted engine that plays plausible club-level chess
with human-like move selection, error modeling, and time use (see
[PLAN.md](PLAN.md)).

## Status

- **Phase 0 — Foundations: complete** (CMake, entry point, minimal test runner,
  CI workflow for Linux/Windows, UCI handshake with `uci`/`isready`/`quit`).
- **Phase 1 — Rules and Correctness: complete** (0x88 board, FEN, legal move
  generation, make/unmake, Zobrist hashing, draw rules, perft suite,
  randomized invariant tests, reference legality cross-check).
- **Phase 2 — Search, Evaluation, and Baseline UCI: complete** (iterative
  deepening + PVS, quiescence search, transposition table, move ordering,
  tapered evaluation, time manager, full `go` modes, `stop`/`isready` during
  search, UCI `info` output).
- **Phase 3 — Human Layer v1: complete** (exact root candidate diagnostics,
  perceived scores with style bias and seeded noise, shortlist softmax
  sampling, temptation-based mistake channel, complexity estimation, style
  profiles, 8 level presets, embedded hand-curated opening book, decision
  logging, low-clock time safety).
- **Phase 4 — Calibration and Validation: complete** (cutechess-cli match/
  self-play harness, CC0 held-out human-move benchmark, frozen v1 presets,
  200 ms clock-safety margin, and [`docs/HUMANLIKENESS.md`](docs/HUMANLIKENESS.md)
  with measured strength, style/timing checks, confidence intervals, and
  disclosed weak metrics).
- **Phase 5 — Hardening and Release: complete** (six audit findings fixed;
  1,000-game fixed-limit and 200-game clocked soak with zero anomalies,
  probability issues, or clocked time losses; malformed-input fuzzing; UCI
  edge-case regression coverage; deterministic release packager; public
  GitHub repository `3spitball/Nesolagus` with annotated `v1.0.0` tag and
  published [`v1.0.0` GitHub Release](https://github.com/3spitball/Nesolagus/releases/tag/v1.0.0)).
  GitHub Actions CI passed on Linux GCC, Linux Clang, Windows MSVC, and Linux
  ASan+UBSan; the tag-triggered run built and verified the Linux and Windows
  release archives and checksums now attached to the release. See
  [Recorded CI Verification](#recorded-ci-verification) and
  [Known Limitations](#known-limitations).

## Confirmed Decisions (PLAN.md §11 and v1.0 release)

| Decision | Choice |
| --- | --- |
| Language | C++17, CMake ≥ 3.20, no third-party runtime dependencies |
| Strength range | 8 levels, roughly 800–1900 estimated Elo; default level 6 (~1500–1600) |
| Primary use | Local GUIs and `cutechess-cli` (default `MoveOverhead` 30 ms) |
| License | **MIT** (see [LICENSE](LICENSE); copyright 2026 Nesolagus developers) |
| Frozen v1 presets | Ship the frozen Phase 4 presets unchanged in v1.0; weak/failed metrics stay disclosed in [`docs/HUMANLIKENESS.md`](docs/HUMANLIKENESS.md), with no re-tuning or further human evaluation in Phase 5 |
| Calibration data | Public human-game datasets allowed offline only, license-checked, never committed or shipped |
| Human blind test | Not planned; human-likeness validation will use offline metrics only |

The Elo figures are working targets, not calibrated FIDE ratings. Phase 4
measured relative strength, style, clock behavior, and held-out human-move
metrics with the v1 presets frozen; see
[`docs/HUMANLIKENESS.md`](docs/HUMANLIKENESS.md) for results, confidence
intervals, and weak/unresolved metrics.

## Build

Requirements: CMake ≥ 3.20 and a C++17 compiler (GCC, Clang, or MSVC). Ninja
is optional.

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build
```

With Ninja, add `-G Ninja` to the configure command. On multi-config generators
(Visual Studio), build with `cmake --build build --config Release`.

The opening book (`data/book.txt`) is embedded into the binary at configure
time: CMake generates `${build}/generated/book_data.hpp` and re-runs configure
automatically when the book changes.

Build options:

- `-DNESOLAGUS_BUILD_TESTS=OFF` — skip test targets and the dev-only dump tool.
- `-DNESOLAGUS_SANITIZE=ON` — enable AddressSanitizer + UndefinedBehaviorSanitizer
  (GCC/Clang only).

## Test

```sh
ctest --test-dir build --output-on-failure
```

On multi-config generators add `-C Release`. The suite contains:

| Test | What it covers |
| --- | --- |
| `test_board` | Move/square encoding, FEN parsing/serialization/validation (including duplicate castling letters and castling rights unsupported by king/rook placement), attacks, pins, checks, en passant, castling, promotions, UCI move parsing, threefold/fifty-move/insufficient-material draws, pseudo-legal capture/quiet move modes, randomized make/unmake + hash restoration |
| `perft` | Standard perft suite (startpos depth 5 = 4,865,609; Kiwipete depth 4 = 4,085,603; positions 3–6 at depth 4; plus mirrored position 4 and shallower steps) |
| `test_search` | Evaluation symmetry/breakdown/terms, mate-in-1/2/3, terminal and draw rules inside search, free-piece capture, depth/node limits, `searchmoves`, exact root candidates/iteration history/mate scores, node-limit snapshot, stop handling, `go infinite` dominance over depth/nodes/time, qsearch stalemate exact scoring, TT skip near fifty-move boundary, qsearch repetition draw, hard deadline, TT resize, time-budget allocation and extreme/NaN/inf inputs |
| `test_select` | RNG bounds/determinism, level preset validity and monotonicity, time budget options/pressure, 200 ms safety margin and 230 ms zero-budget floor, low-clock 50% cap and 630/631 ms spendable boundary, pre/post-search complexity, style bias consistency (including shared pre-move evaluation), selection determinism and candidate-only outputs, style bias flow, temptation mistake channel and severity bounds, mate lock, fallback and book single-candidate probability 1.0, real-search integration, decision-log fields |
| `test_book` | Embedded book data validation (56 lines, 8–10 plies, legal unique lines, weights, first-move shares), branch weight accumulation, transpositions, legal leaves/out-of-book, direct stored-entry choice without revalidation, weighted reproducibility and distribution, comment/malformed-text parser behavior |
| `test_uci` | In-process UCI tests: handshake, options validation, `position` (`startpos`/FEN/`moves`), `ucinewgame`, `go` limits/`searchmoves`/mate `info`, `go infinite` + `isready` + `stop`, infinite dominance over co-specified limits, finish-race next-`go` acceptance, pipelined `stop` then new `go`, `quit` during search, forced moves, Hash resize, malformed input, debug decision log/determinism/seed changes, instant weighted book replies, `OwnBook`/out-of-book behavior, book gating on restricted `go`, single-candidate book/fallback probability 1.0, level depth caps, plain-`go` default depth, tiny clocks, `movestogo` with tiny clocks, and node fallback |
| `tool_unit_tests` | Python unit tests for the dev-only tooling: decision parsing/validation, match issue counting, policy-metric tie breaking, PGN move numbering from FEN, paired blunder deltas, shared complexity buckets, clocked self-play flag rejection, match resume metadata/fingerprints, and per-level/Stockfish cache configs |
| `uci_handshake` | Python (stdlib only) subprocess client: handshake, noisy input, `go depth`/forced/mate/`go infinite` + `stop`, `go infinite` + limits waiting for `stop`, rapid consecutive `go depth 1` after `bestmove`, Phase 3 debug/seed determinism, book/book-off/out-of-book, candidate probability checks including book/fallback 1.0, level depth caps and time cap, `quit` exit code, `--version` |
| `differential` | Dev-only comparison against `python-chess` (skipped with exit 77 if not installed): legal move lists and perft counts, run with `--quick` under CTest |

Run the differential check manually (requires `pip install python-chess`; omit
`--quick` for the full run):

```sh
python tools/differential.py build/nesolagus_dump --quick
```

### Packaging

`tools/package_release.py` (dev-only, Python 3.7+ stdlib only) builds a
deterministic release archive from a compiled engine binary plus `LICENSE`,
`README.md`, `docs/DESIGN.md`, and `docs/HUMANLIKENESS.md`, writes a `.sha256`
checksum file beside it, and by default verifies the extracted archive (file
set and docs match the repository; extracted binary answers `--version` and a
minimal `uci`/`isready`/`position startpos`/`go depth 2`/`quit` smoke test):

```sh
python tools/package_release.py --binary build/nesolagus \
  --platform linux-x64 --version 1.0.0 --out-dir dist
python tools/package_release.py --binary build/Release/nesolagus.exe \
  --platform win64 --version 1.0.0 --out-dir dist
```

`linux-x64` produces `nesolagus-v1.0.0-linux-x64.tar.gz` (binary mode 0755,
docs 0644); `win64` produces `nesolagus-v1.0.0-win64.zip`. Entries use fixed
order and timestamps, so repeated runs with identical inputs and docs produce
the same archive hash. `--no-verify` skips extraction/smoke verification. The
CI workflow runs this packager (with default verification) in the Linux GCC
Release and Windows MSVC Release jobs and uploads raw binaries, archives, and
checksum files as workflow artifacts; see
[Recorded CI Verification](#recorded-ci-verification).

### Recorded Local Verification

Release builds used LLVM-MinGW GCC with Ninja on a Windows development machine
(i5-12400F, 6 cores/12 threads, 32 GB RAM; the engine is single-threaded;
Phase 4 calibration matches used 2–4 concurrent games and Phase 5 clocked soak
used 2, under normal desktop background load). MSVC and a Linux build host
were not available locally, so local verification used Windows LLVM-MinGW
GCC; `.github/workflows/ci.yml` was then verified on GitHub Actions for Linux
GCC, Linux Clang, Windows MSVC, and Linux ASan+UBSan (see
[Recorded CI Verification](#recorded-ci-verification)).

- **Release CTest (current sources, temporary build outside the repository):**
  9/9 targets pass in 6.92 s: `test_board` (18 tests), `perft`, `test_search`
  (22), `test_select` (12), `test_book` (4), `test_uci` (21), `uci_handshake`,
  `tool_unit_tests` (10), and `differential`. The differential target ran
  against `python-chess` (Python 3.14 with python-chess 1.11.2 via CMake) and
  matched 798 positions plus 8 perft cases; earlier full
  `tools/differential.py` runs matched 5,589 positions and 14 perft cases. The
  repository's frozen Phase 4 `build/nesolagus.exe` was not rebuilt; its
  earlier 8/8 Release run took 9.7 s with the pre-audit test counts
  (`test_search` 19, `test_uci` 19). Current Debug/ASan verification builds are
  noted below.
- **Perft:** suite passes; Phase 1 deep checks measured startpos depth 6 =
  119,060,324 and Kiwipete depth 5 = 193,690,690 (≈22–25M nps in Release).
- **Search benchmarks** (Release, 16 MB hash, `Seed=12345`, depth 6, median of
  5 fresh-process runs; exact-root open-window scoring):
  - startpos: 430,903 nodes, 168 ms (2.56M nps); selected `g1f3`, search best
    `b1c3` (all candidates cp 10).
  - Italian Game `r1bqk1nr/pppp1ppp/2n5/2b1p3/2B1P3/5N2/PPPP1PPP/RNBQK2R w KQkq - 4 4`:
    3,057,882 nodes, 1,494 ms (2.05M nps); selected `h2h3`, search best `b1c3`.
  - middlegame `r1bq1rk1/pp2pbpp/2n1pn2/2pp4/3P4/2PBPN2/PP1N1PPP/R1BQ1RK1 w - - 0 8`:
    2,493,727 nodes, 1,128 ms (2.21M nps); selected `d1e2`, search best `d4c5`
    (cp 111).
  - Phase 2's PVS-root startpos depth 6 was 69,133 nodes in 26 ms. Exact
    open-window scoring of every root move costs roughly 6× nodes/time at
    startpos depth 6; this is the accepted trade-off for exact candidate
    diagnostics and mate selection. The qsearch stalemate fix moved node
    counts slightly (changed leaf scores) and added roughly 13–14% time versus
    the pre-fix 148/1,317/992 ms; details in `docs/DESIGN.md`.
- **Memory/startup/binary:** default 16 MB hash uses 20.39 MB working set after
  `uci` handshake (16.91 MB private bytes, 20.39 MB peak) and 21.40 MB after a
  depth-6 search (17.13 MB private, 21.48 MB peak); startup + `uci` handshake
  over 12 fresh processes had median 11.0 ms (10.1–16.9 ms); `nesolagus.exe`
  is 243,712 bytes (238.0 KiB).
- **Phase 4 calibration (frozen v1 presets; full tables, CIs, and weak metrics in
  [`docs/HUMANLIKENESS.md`](docs/HUMANLIKENESS.md)):**
  - `1+0` strength ladder: 44 tasks / 688 games (each level 24 vs SF1320, 24 vs
    SF1600, 8 vs SF2000, 12 vs Material, 8 vs Random; plus anchor links), all
    exit 0 with 0 anomalies and 0 probability issues. Vs SF1320: L1/L2 2.1%,
    L3 25.0%, L4 10.4%, L5 20.8%, L6 18.8%, L7 35.4%, L8 47.9%. Every level
    beat Material (12/12) and Random (8/8; L3 drew once, 7.5/8).
  - `1+0` eight-level round-robin: 560 games (20 per pairing), 0 anomalies and
    0 probability issues. Overall scores: L1 15.7%, L2 26.4%, L3 46.4%,
    L4 51.8%, L5 61.4%, L6 65.7%, L7 66.4%, L8 66.1%. Ordering is not
    monotonic (L5 beat L8 13.5–6.5; L3 beat L4 11.5–8.5); fallbacks rose from
    37 (L1) to 1,021 (L8) under the 200 ms clock reserve.
  - `3+2` and `5+3` ladders vs SF1320: 32 games each (4 games/level), 0
    anomalies, 0 probability issues, 0 fallbacks. Scores at `3+2`: L1/L2 0%,
    L3 25.0%, L4 12.5%, L5/L7 62.5%, L6 75.0%, L8 100%; at `5+3`: L1 0%,
    L2 12.5%, L3 62.5%, L4/L6/L8 75.0%, L5 37.5%, L7 100%. Ordering is
    unresolved with 4 games/level, but increment TCs removed the `1+0`
    zero-budget collapse.
  - Styles (`1+0`, Level 6): 60-game round-robin plus 24 games per style vs
    SF1320, 0 anomalies/issues. Vs SF1320: Balanced 18.8%, Solid 35.4%,
    Aggressive 31.2% (CIs overlap widely). A fixed-seed depth-5 probe confirmed
    zero Balanced bias, nonzero Solid/Aggressive biases, and deterministic
    repeats.
  - Clock safety and self-play: 1,376 clean `1+0` games (688 matrix + 560
    round-robin + 60 style round-robin + 48 style strength + 20 L6 self-play)
    had zero time losses, anomalies, or probability issues. Minimum Nesolagus
    own-clock margins were 221 / 212 / 226 / 223 / 224 ms respectively
    (engine-only logs; max response latency 102 ms in the matrix); `3+2` and
    `5+3` minima were 726 / 959 ms. Material and Random never fell below
    677/981 ms; Stockfish's own margin dipped to 51–74 ms in individual
    matches. L6 `1+0` self-play: 2 White wins, 6 Black wins, 12 draws, 14
    openings/16 ECO codes.
  - Held-out human-move benchmark: 400 CC0 Lichess `2014-12` positions, levels
    1–8, `OwnBook=false`, `go movetime 200`, Stockfish 19 depth-10 reference;
    0 anomalies and 0 decision issues. Results, CIs, and weak/failed metrics
    are in `docs/HUMANLIKENESS.md` §8–§9.
- **Phase 3 clocked games (`cutechess-cli` 1.5.1, historical pre-200 ms build,
  `-maxmoves 120`):** these 60 games predate the Phase 4 fixed 200 ms margin
  and zero-budget reply path; scaled `1+0` testing on that build later lost on
  time. No crashes, illegal moves, time losses, or decision-probability issues
  occurred in these 60 games across L2, L4, L6, L8, mixed-level, and low-clock
  matches (7,978 decisions, 598 book replies, 1,126 mistakes, 122 mate locks,
  3 fallbacks). Phase 4 results follow below.
  - L2 self-play, 20 games at 2+0.02: 5 White mates, 11 Black mates, 4 maxmoves
    draws; L2A 14–6; first moves `d4`×9, `e4`×5, `Nf3`×4, `g3`×1, `c4`×1;
    13 openings / 16 ECO codes; 198 book replies, 642 mistakes, 35 mate locks,
    2 fallbacks; worst own-clock margin 1,177 ms.
  - L6 self-play, 10 games at 2+0.05: 7 White mates, 2 Black mates, 1 maxmoves
    draw; L6A 4.5–5.5; worst own-clock margin 40 ms (available 136 ms, latency
    96 ms); 100 book, 102 mistakes, 25 mate locks, 0 fallbacks.
  - L8 self-play, 8 games at 2+0.02: 5 White mates, 1 Black mate, 1
    insufficient-material draw, 1 maxmoves draw; L8A 4–4; worst margin 28 ms
    (available 74 ms, latency 46 ms); 80 book, 24 mistakes, 18 mate locks, 0
    fallbacks.
  - L6 self-play, 8 games at 1+0.02: 3 White mates, 3 Black mates, 1 stalemate
    draw, 1 maxmoves draw; L6C 5–3; worst margin 32 ms (available 70 ms,
    latency 38 ms); 80 book, 78 mistakes, 14 mate locks, 1 fallback.
  - L1 Solid vs L8 Aggressive, 8 games at 1+0.02: L8 won 8–0 (4 White mates,
    4 Black mates); worst margin 49 ms (available 71 ms, latency 22 ms); 80
    book, 78 mistakes, 21 mate locks.
  - L4 self-play, 6 games at 1+0.01: 3 White mates, 1 Black mate, 2 maxmoves
    draws; L4A 3–3; worst margin 25 ms (available 54 ms, latency 29 ms); 60
    book, 202 mistakes, 9 mate locks.
  - Before the low-clock 50% cap, one L6 2+0.05 game was lost on time after
    218 plies; after the cap no time loss occurred in any match (details in
    `docs/DESIGN.md`).
- **Determinism (fixed-mode self-play, current build):** `tools/selfplay.py
  --mode fixed --limit-kind depth --limit 4 --games 2` at L6 Balanced with
  `Seed=12345` was run twice independently: both runs exited 0 with 0
  anomalies/issues and identical 230-ply movetexts in both games (both 0–1;
  movetext SHA-256 `cb79f220...61a4d2d`, 456 decisions with identical
  decision and move lines). A run with `Seed=54321` differed (67 plies, 1–0,
  132 decisions; movetext SHA-256 `8d9033b5...75125a89`). Unit and UCI
  subprocess tests also verify repeated fixed-seed decision logs and changes
  with a different seed.
- **Debug/sanitizer builds (current sources, temporary build directories
  outside the repository):** Debug (assertions on) passes 9/9 CTest in 23.80 s;
  RelWithDebInfo + `-DNESOLAGUS_SANITIZE=ON` (ASan/UBSan) passes 9/9 CTest in
  16.07 s. Both used LLVM-MinGW GCC and include all six audit fixes. The
  repository `build/` Release binary was not rebuilt.
- **Phase 5 audit fixes (presets untouched):**
  1. `handle_go` now joins a stopped-but-active search when `stop` was already
     sent (e.g. pipelined `stop` then `go`), clears the stop flag, and starts
     the new search; an un-stopped second `go` is still ignored, and
     finish-race output ordering is preserved (`test_uci`
     `pipelined_stop_then_go_starts_a_new_search`).
  2. TT root/negamax probing and storing are skipped when `halfmove_clock >= 80`,
     and qsearch returns a repetition draw (0) when `ply > 0`,
     `halfmove_clock >= 4`, and `has_repetition()` is true, so cached scores do
     not leak across fifty-move/repetition boundaries (`test_search`
     `tt_entries_are_skipped_near_fifty_move_limit` and
     `qsearch_recognizes_repetition_draw`).
  3. FEN parsing rejects duplicate castling letters and any castling right
     unsupported by the king/rook home-square placement.
  4. Tooling summaries retain `candidate_count`; style/noise means are weighted
     by candidates and complexity/pressure means by decisions, with a fallback
     to decisions for older cached summaries lacking `candidate_count`.
  5. `human_eval.py` omits `by_complexity` from top-level
     `human_baseline.blunder`; per-level `blunder.engine` and `blunder.human`
     keep their by-complexity buckets.
  6. The dead `_with_complexity` helper and a no-op transcript loop were
     removed.
  Audit regression coverage brings `test_search` to 22 and `test_uci` to 21
  cases; the added `qsearch_stalemate_overrides_stand_pat_cutoff` and
  `movestogo_and_tiny_clocks_still_return_a_legal_move` cases cover the
  qsearch stalemate and `movestogo`/tiny-clock edge cases.
- **Phase 5 malformed-input fuzzing (dev-only harness):** 40 Release processes
  (40,077 injected lines including oversize tokens, malformed FEN/options,
  random legal/illegal moves, and raw byte fragments) and 6 RelWithDebInfo
  ASan+UBSan processes (1,877 lines). Every process stayed responsive to
  `isready` (`readyok`), exited 0, emitted a legal-format final `bestmove` (or
  `0000`), and produced 0 sanitizer findings/failures. Windows CRT text-mode
  stdin treats byte `0x1A` as EOF, so the generator excludes it; `FUZZ OK`.
- **Phase 5 soak (1,200 games, 0 anomalies / 0 decision-probability issues):**
  - Fixed-limit self-play: 1,000 games in four 250-game batches covering all
    eight levels and three styles — L1 Balanced vs L8 Aggressive (`nodes 500`),
    L2 Solid vs L7 Balanced (`depth 2`), L3 Aggressive vs L6 Solid
    (`nodes 700`), L4 Balanced vs L5 Balanced (`nodes 600`). Totals: 98,287
    decisions (0 book because fixed limits bypass book; 5,288 mistakes; 713
    mate locks; 51,994 legal search fallbacks — legal root snapshots, never
    uniform-random-legal). Fixed-limit games have no wall-clock time-loss
    scope. Each batch produced 250 distinct movetexts.
  - Clocked self-play (`cutechess-cli` 1.5.1, `-maxmoves 120`, `Seed=0` varied
    openings, 2 concurrent games): 200 games in five 40-game batches —
    `1+0.02` L1 Balanced vs L8 Aggressive, `2+0.05` L2 Solid vs L7 Balanced,
    `1+0.02` L4 Balanced vs L5 Solid, `2+0.05` L3 Aggressive vs L6 Balanced,
    and `3+0.1` L6 Balanced self-play. Totals: 22,533 decisions (1,992 book,
    2,619 mistakes, 504 mate locks, 15 fallbacks), 0 time losses, worst
    own-clock margin **240 ms** (positive in every game). First moves varied in
    every batch (19–24 opening names / 23–32 ECO codes per batch); the `3+0.1`
    batch had `e4`×16, `c4`×12, `d4`×7, `Nf3`×4, `f4`×1, worst margin 324 ms,
    and 0 fallbacks.
- **Phase 5 local release package (outside the repository):**
  `nesolagus-v1.0.0-win64.zip` was built in a temporary `dist/` directory from
  the post-audit LLVM-MinGW Release binary (244,224 bytes; SHA-256
  `7118C93F648A313C8D43BD1441B7BD4493B4F91D9F2254A22DC4BC8471329F65`)
  with `tools/package_release.py --platform win64 --verify`, and rebuilt with
  the final docs. It contains `nesolagus.exe`, `LICENSE`, `README.md`,
  `docs/DESIGN.md`, and `docs/HUMANLIKENESS.md`; archive size/SHA-256 are
  recorded in the adjacent `.sha256` and `SHA256SUMS.txt` files beside the zip
  outside the repository. CI-built Linux and MSVC packages are separate
  artifacts with their own checksums (see below). Frozen evidence hashes
  remain `build/nesolagus.exe`
  `F108DAF4004A95BAB1A79576C4FC120A0C0BCB2FE0E50650B9F8428CEAFE71CA` and
  `src/presets.hpp`
  `831D944D91A011E9F6D012ED44F281CD5202A80D539C40A70A26A31393A1677E`;
  `src/uci.cpp` changed to `5A28821ED3BCF92C33F374EC3882FD283980595D2C70FFDD98D6BA8B01219C61`
  for the `stop`/`go` fix. The engine `id name`/`--version` string remains
  `Nesolagus 0.1.0` because `src/presets.hpp` is frozen; the package is
  labeled v1.0.0.
- **Release repository and packaging state:** the public GitHub repository
  `3spitball/Nesolagus` (`origin` `https://github.com/3spitball/Nesolagus.git`)
  has branch `main`, annotated tag `v1.0.0`, and a published
  [`v1.0.0` release](https://github.com/3spitball/Nesolagus/releases/tag/v1.0.0)
  whose four assets (Linux/Windows archives and `.sha256` files) come from the
  tag-triggered CI run `51560355898`. Generated `build*/` and `dist/` trees and
  Python caches are gitignored; the frozen Phase 4 `build/nesolagus.exe` and the
  temporary local package directory remain untracked. `tools/package_release.py`
  builds deterministic Windows/Linux archives with `.sha256` checksums and
  verifies the extracted package; repeated local win64 runs produced identical
  hashes and passed extraction verification, and CI verified both platforms.

### Recorded CI Verification

GitHub Actions workflow `CI`
([run `51558757711`](https://github.com/3spitball/Nesolagus/actions/runs/51558757711))
passed on the initial release commit `45946fdccf6d72fcccc5a8b2f04524aa812f9a15`
for all four jobs on 2026-12-24 (runner versions and timing from the job
logs):

| Job | Runner / compiler | CTest | Artifacts |
| --- | --- | --- | --- |
| Linux GCC Release | `ubuntu-26.04`, GCC 15.2.0 | 8/8 in 9.32 s; `differential` passed with `python-chess` | raw binary + `nesolagus-release-linux-x64` (verified on Linux: `--version` `Nesolagus 0.1.0`, smoke `bestmove g2g3`) |
| Linux Clang Release | `ubuntu-26.04`, Clang 21.1.8 | 8/8 in 6.95 s; `differential` skipped (no `python-chess`) | raw binary |
| Windows MSVC Release | `windows-2025-vs2026`, MSVC 19.52.37032.0 | 8/8 in 9.83 s; `differential` skipped | raw binary + `nesolagus-release-win64` (verified: `--version` `Nesolagus 0.1.0`, smoke `bestmove g2g3`) |
| Linux ASan+UBSan | `ubuntu-26.04`, Clang 21.1.8 | 8/8 in 14.53 s; `differential` skipped; leak detection on | none |

Downloaded artifacts were inspected:

- `nesolagus-release-linux-x64`: `nesolagus-v1.0.0-linux-x64.tar.gz`
  (158,693 bytes; SHA-256
  `dae5b1b3c0aca1fcda4fbf20014c0610e96c6ff3ad4b31f6abb23f4fa21b7bb8`,
  matching its `.sha256` file) contains the 215,288-byte Linux GCC binary
  (`06c13cfa42bcf6ff2eced716ce09fb68b34656b243180bf1ffe6b77445e32f97`,
  mode 0755) and the four repository docs (mode 0644, bytes matching the
  commit), with fixed mtime `2026-12-24T00:00:00Z` and uid/gid 0. The Linux
  Clang binary is 190,888 bytes
  (`1c23683866c2a534fb6f8dd9182a14bb4ae0dfce8d3cba07664dcf8d95b45c5a`).
- `nesolagus-release-win64`: `nesolagus-v1.0.0-win64.zip` (140,800 bytes;
  SHA-256 `f8cda190349a0e420955c771f83d548868bd4ee94b02c516503033b2a7b211f3`,
  matching its `.sha256` file) contains the 161,280-byte MSVC binary
  (`5b1166e0220492c21285181fef0666b31cc9e04a3bc5205cba88ef111f2af86c`)
  and the four docs; the binary is identical to the raw
  `nesolagus-windows-msvc-binary` artifact, and running it locally produced
  `Nesolagus 0.1.0`, `uciok`, `readyok`, and `bestmove g2g3`.
- The Windows runner checkout converted the four docs to CRLF, so that run's
  win64 archive docs differ from the LF repository files only by line endings
  (they match after LF normalization). `.gitattributes` now pins text
  checkouts to LF so later Windows jobs package byte-identical docs. Each CI
  run uploads archives with their own `.sha256` files.
- Run `51558757711` is the initial CI verification record. The repository was
  later made public and the `v1.0.0` release was published from tag-triggered
  run `51560355898`; see
  [Published GitHub Release](#published-github-release-v100).

### Published GitHub Release (v1.0.0)

The repository `3spitball/Nesolagus` is public, and the
[`v1.0.0` GitHub Release](https://github.com/3spitball/Nesolagus/releases/tag/v1.0.0)
was published on 2026-12-24 with tag `v1.0.0` at commit
`9294130c2cc514206b78c09615cd95e51aa0337f`. The tag-triggered workflow `CI`
([run `51560355898`](https://github.com/3spitball/Nesolagus/actions/runs/51560355898),
`event=push`, `ref=v1.0.0`) passed all four jobs: Linux GCC Release 8/8 CTest
in 9.33 s (`differential` passed, linux-x64 archive verified on Linux), Linux
Clang Release 8/8 in 8.21 s, Windows MSVC Release 8/8 in 9.75 s (win64 archive
verified on Windows), and Linux ASan+UBSan 8/8 in 15.35 s. The release assets
were downloaded from that tag run and verified:

| Release asset | Bytes | SHA-256 |
| --- | ---: | --- |
| `nesolagus-v1.0.0-linux-x64.tar.gz` | 161,480 | `54ca6bb60416029cbd1680c20d0a027a193d46efb99d0a1635584430800b78c3` |
| `nesolagus-v1.0.0-linux-x64.tar.gz.sha256` | 100 | `cd4a1d1adbe30248802c76a53b537917bb041c43caf94631e28ae7f3b2267ee5` |
| `nesolagus-v1.0.0-win64.zip` | 143,033 | `3239823efc3627868052e138cfa17201894cbf8a0d9fcd6a73f635a86caf9e0a` |
| `nesolagus-v1.0.0-win64.zip.sha256` | 93 | `49e3430c57d1a0b90ed5ce735383257b969a9d3a08fe66155fcf80aafa7e0e9f` |

Both archive hashes match their `.sha256` files. The Linux archive contains
the 215,288-byte Linux GCC binary (SHA-256
`06c13cfa42bcf6ff2eced716ce09fb68b34656b243180bf1ffe6b77445e32f97`, mode
0755, fixed mtime `2026-12-24T00:00:00Z`, uid/gid 0) and the four docs (mode
0644). The Windows archive contains the 161,280-byte MSVC binary (SHA-256
`0e91985fba4204c0452417e4d0009127c3b9131c824737a907e36e398ad5e914`) and
the four docs; extracted `nesolagus.exe` locally produced `Nesolagus 0.1.0`
and passed the UCI smoke test (`uciok`, `readyok`, `bestmove g2g3`). Packaged
docs byte-match the repository files at the tag commit, with no CRLF in the
Windows archive. Each release asset is publicly downloadable without
authentication (HTTP 200).

## Usage

`nesolagus` without arguments starts a UCI session on stdin/stdout. It ignores
unknown commands and never crashes on malformed input.

```text
$ ./nesolagus
uci
id name Nesolagus 0.1.0
id author Nesolagus developers
option name Level type spin default 6 min 1 max 8
option name Style type combo default Balanced var Balanced var Solid var Aggressive
option name Hash type spin default 16 min 4 max 64
option name MoveOverhead type spin default 30 min 0 max 5000
option name OwnBook type check default true
option name Seed type spin default 0 min 0 max 2147483647
uciok
isready
readyok
position startpos
go depth 4
info depth 1 ... pv b1c3
info depth 4 ... pv b1c3 b8c6 g1f3 g8f6
bestmove ...
quit
```

### Levels and style

Levels only change preset parameters; the selection code path is identical.
Higher levels search deeper/longer, shortlist fewer moves, sample at a lower
temperature, add less noise, and blunder less often and less severely.

| Level | Target | Max depth | Time factor | Shortlist margin | Temp (cp) | Noise SD (cp) | Mistake p | Severity (cp) |
| --- | --- | --- | --- | --- | --- | --- | --- | --- |
| 1 | ~800 | 2 | 0.45 | 180 | 140 | 90 | 0.300 | 300 |
| 2 | ~950 | 3 | 0.55 | 155 | 115 | 75 | 0.240 | 260 |
| 3 | ~1100 | 4 | 0.65 | 130 | 95 | 62 | 0.180 | 225 |
| 4 | ~1250 | 5 | 0.75 | 110 | 78 | 50 | 0.135 | 190 |
| 5 | ~1400 | 6 | 0.88 | 90 | 62 | 40 | 0.095 | 155 |
| 6 (default) | ~1550 | 8 | 1.00 | 72 | 48 | 30 | 0.065 | 125 |
| 7 | ~1700 | 10 | 1.12 | 58 | 36 | 22 | 0.040 | 95 |
| 8 | ~1900 | 12 | 1.25 | 45 | 26 | 15 | 0.022 | 70 |

`Max depth` caps searches only when `go` contains a real limit (`depth`,
`nodes`, or a computed time budget); plain `go` keeps the searcher default
depth 6 and `go infinite` is not capped.

`Style` shifts the perceived score (clamped to ±60 cp): `Solid` values
material safety, trades, pawn structure, bishop pair, castling, and king
safety; `Aggressive` values mobility, king safety, pawn advances, checks,
captures, and attacks around the enemy king; `Balanced` adds no bias. Style
weights are unit-tested; Phase 4 style strength, behavioral bias checks, and
their wide confidence intervals are reported in
[`docs/HUMANLIKENESS.md`](docs/HUMANLIKENESS.md).

### Search and UCI behavior

- `go` accepts `depth`, `nodes`, `movetime`, `wtime`, `btime`, `winc`, `binc`,
  `movestogo`, `infinite`, and `searchmoves`. With no limiting token it defaults
  to depth 6; `go infinite` ignores any `depth`/`nodes`/time limits on the same
  line and keeps searching until `stop` (or `quit`).
- Search runs on a worker thread. `isready` is answered immediately even during
  search; `stop` cancels promptly and every `go` still ends with exactly one
  legal `bestmove`. Forced positions answer immediately (except `infinite`,
  which waits for `stop`); checkmate/stalemate answer `bestmove 0000`. The
  worker marks itself inactive before emitting its final decision/`bestmove`,
  and a new `go` joins any still-finishing worker first, so rapid consecutive
  `go` commands after `bestmove` are never dropped or reordered.
- Iterative-deepening `info` lines report `depth`, `seldepth`, `score cp` or
  `score mate N`, `nodes`, `nps`, `time`, and `pv` for each completed iteration.
- **Root candidates:** every legal root move (filtered by `searchmoves`) is
  scored with an open window each iteration, yielding exact deep scores plus
  shallow (depth ≤ 2) scores and per-iteration best scores for the selection
  layer. Alpha-beta/PVS still runs inside each subtree.
- **Quiescence:** non-check qsearch detects stalemate before stand-pat beta
  cutoffs and after searching captures/promotions, returning exact 0 rather
  than a static evaluation.
- **Human move selection:** after search, each candidate gets
  `perceived = deep_score + style_bias + seeded_noise`; the best-perceived
  margin forms a shortlist, and a softmax over perceived scores picks the move.
  With a level/complexity/pressure-dependent probability, the pick switches to
  the temptation pool of non-best moves that were tempting (within the level's
  severity bound; shallow-score bonus when applicable). Forced mates are
  mate-locked to the shortest winning mates with no noise or mistakes.
  Candidate flags in decision logs are `S` (shortlist), `T` (tempting), and
  `C` (chosen).
- **No random-legal fallback:** the only fallback is the searcher's legal root
  move when no iteration completed (e.g. `go nodes 1`), logged with
  `fallback=1` and a single-candidate probability of 1.0. Otherwise the chosen
  move always comes from book, shortlist, or temptation sampling. The single
  legal forced move still answers immediately.
- **Opening book:** `data/book.txt` holds 56 hand-curated weighted lines of
  8–10 plies (332 book positions, 54 lines at 10 plies; play leaves the book
  after at most 5 full moves, i.e. the next move is at latest move 6). Book
  moves are replies only for `OwnBook=true`, a computable time budget, and an
  unrestricted `go` with no `depth`/`nodes`/`searchmoves` and not `infinite`;
  they answer instantly without `info depth` and are reproducible from `Seed`.
  Book lookup runs before pre-search complexity/time-budget work, and stored
  entries are validated at load time so lookup samples directly without
  copying the board or regenerating legal moves.
- **Time use:** clock budgets use the level time factor, a pre-search
  complexity bonus, and reserve `MoveOverhead` plus a fixed 200 ms safety
  margin (`spendable = max(0, remaining - MoveOverhead - 200)`). When
  spendable time is ≤ 400 ms, the single-move cap tightens from 80% to 50% of
  spendable time. When spendable is 0 the engine replies on the main thread
  with a zero budget (stopping after at most 64 nodes) instead of paying
  worker wake-up latency, so low clocks cannot flag on one long iteration,
  pipe jitter, or scheduling delay. `movetime` remains scaled by
  level/complexity up to `movetime - MoveOverhead`. Time arithmetic is
  overflow-safe and bounded by the spendable clock; NaN factor/complexity are
  treated as 0. Low-clock pressure also increases selection noise, temperature,
  and mistake probability.
- **Debug logging:** `debug on` emits one `info string decision ...` line
  before `bestmove` for each book or search decision (including fallback);
  `debug off` suppresses it. Unknown `debug` modes are ignored. Example:
  `info string decision move=g1f3 best=b1c3 level=6 style=Balanced
  complexity=0.412 pressure=0.000 noise_sd=27.4 temp=44.3 mistake_p=0.073
  severity=125 mistake=0 mate_lock=0 fallback=0 book=0 rng=... shortlist=4
  candidates=[move:deep,shallow,style_bias,noise,perceived,probability,flags;...]`.
  `move=` is the sampled/chosen move; `best=` is the search's best root move
  (`candidates[0]`), which can differ. Candidate probabilities sum to 1 over
  the active pool; single-candidate book/fallback logs record probability 1.0.
- **Options snapshot:** each `go` snapshots the current options for its worker
  and decision, so later `setoption` calls cannot race an active search.
  Changing `Hash` stops and joins any active search first. `position` and
  `ucinewgame` also stop/join any active search.
- **Not implemented yet:** null-move pruning, LMR, aspiration windows,
  pondering, multi-threading, tablebases.

### Options

| Option | Range / values | Default | Behavior |
| --- | --- | --- | --- |
| `Level` | 1–8 | 6 | Active: selects depth cap, time factor, shortlist margin, temperature, noise, mistake probability and severity preset |
| `Style` | `Balanced`, `Solid`, `Aggressive` | `Balanced` | Active: style bias in perceived scores |
| `Hash` | 4–64 MB | 16 | Active: transposition table size |
| `MoveOverhead` | 0–5000 ms | 30 | Active: clock reserve |
| `OwnBook` | `true`/`false` | `true` | Active: allow instant opening-book replies |
| `Seed` | 0–2147483647 (0 = varied; nonzero = deterministic with fixed depth/nodes) | 0 | Active: seeds book and selection RNG; deterministic function of `(Seed, position key)` |

CLI flags: `--version`, `--help`.

## Repository Layout

```text
.gitattributes              # LF text checkout normalization
CMakeLists.txt
docs/DESIGN.md              # architecture, Phases 3–5 fixes/verification notes
docs/HUMANLIKENESS.md       # Phase 4 calibration report, CIs, weak metrics, limitations
data/book.txt               # hand-curated weighted opening book (embedded at configure time)
src/
  types.hpp                 # colors, pieces, 0x88 squares, 16-bit Move, MoveList
  presets.hpp               # confirmed constants, UCI option defaults, level presets
  board.hpp / board.cpp     # board, FEN, make/unmake, Zobrist, draw rules
  movegen.hpp / movegen.cpp # legal move generation, UCI moves, perft
  eval.hpp / eval.cpp       # tapered evaluation and printable breakdown
  time.hpp / time.cpp       # soft/hard clock budget, complexity bonus, pressure
  search.hpp / search.cpp   # iterative deepening, exact root candidates, subtree PVS, qsearch, TT
  select.hpp / select.cpp   # RNG, complexity, style bias, shortlist/softmax, mistake channel, decision log
  book.hpp / book.cpp       # opening-book parser/lookup/weighted choice
  book_data.hpp.in          # header template for the embedded book text
  uci.hpp / uci.cpp         # async UCI session, book/debug/level integration, go/info/stop handling
  main.cpp                  # CLI entry point
tests/
  test_framework.hpp        # minimal dependency-free test runner/macros
  test_main.cpp
  test_board.cpp
  perft.cpp / perft_positions.hpp
  test_search.cpp
  test_select.cpp
  test_book.cpp
  test_uci.cpp
  uci_client.py             # scripted end-to-end UCI client
tools/                      # dev-only helpers, not shipped
  dump_moves.cpp            # batch FEN -> legal moves / perft
  differential.py           # python-chess cross-check
  neso_harness.py           # shared UCI/log analysis, CIs, Elo fit, summaries
  match.py                  # cutechess-cli gauntlet/round-robin calibration runner
  selfplay.py               # fixed-limit and clocked self-play runner
  anchor_engine.py          # random and material-only UCI calibration anchors
  human_eval.py             # CC0 human-benchmark extraction and evaluation
  package_release.py        # deterministic release zip/tar.gz packaging + verify
.github/workflows/ci.yml    # build/test matrix, sanitizers, binary/archive upload
```

## Known Limitations

- **Calibration limits (Phase 4):** the v1 presets are frozen. Strength was
  measured against limited-strength Stockfish and dev-only anchors, not
  calibrated FIDE ratings. At `1+0`, level ordering is not fully monotonic
  (e.g. L5 beat L8 in the 560-game round-robin), high levels hit the
  zero-budget fallback path often, and sample sizes are small; `3+2` and `5+3`
  ladders used only 4 games per level. In the held-out 1400–1800 human
  benchmark, move agreement was below the Stockfish reference at every level,
  blunder rate matched the cohort only at L4–L6 overall, and endgame/clock-
  pressure evidence was too small or untested. Human-likeness was measured
  offline only (no blind club-player test, per the Phase 0 decision). Per the
  v1.0 release decision these frozen presets ship unchanged; Phase 5 does not
  re-tune them or run another human evaluation. The full results and caveats
  are in `docs/HUMANLIKENESS.md`.
- **Clock safety trade-off:** clock budgets reserve `MoveOverhead` plus a
  fixed 200 ms margin; at `1+0` this frequently leaves zero spendable time
  and produces shallow zero-budget replies (legal search fallbacks, never
  random-legal moves). This was a deliberate choice after pre-fix `1+0` games
  lost on time; `movetime` searches are not capped by the clock-mode margin.
- **Release verification limits (Phase 5):** local builds and the local
  Windows x64 package used LLVM-MinGW GCC on Windows. MSVC (19.52.37032.0),
  Linux GCC (15.2.0), Linux Clang (21.1.8), and Linux ASan+UBSan builds were
  verified in GitHub Actions on GitHub-hosted `ubuntu-26.04` and
  `windows-2025-vs2026` runners, including Linux-side and MSVC archive
  verification (see [Published GitHub Release](#published-github-release-v100)).
  Because MSVC binaries are not bit-identical across CI runs, the Windows
  archive hash changes per run; the public `v1.0.0` release and its `.sha256`
  files record the tag-triggered run's exact archives. The engine
  `id name`/`--version` still reports `Nesolagus 0.1.0` because
  `src/presets.hpp` is frozen unchanged for evidence; the release archives are
  labeled v1.0.0. Fuzzing excludes byte `0x1A` on Windows text-mode stdin and
  is randomized robustness evidence, not an exhaustive proof. Soak/fuzz
  results are single-machine samples. The blind club-player test remains
  unplanned (Phase 0 decision).
- Exact open-window root scoring is deliberately more expensive than PVS root
  bounds (~6× at startpos depth 6) to keep candidate diagnostics exact.
- `Seed` guarantees deterministic replay only for fixed depth/nodes, not for
  wall-clock games.
- No pondering, multi-threading, tablebases, or learned evaluation.

## License

MIT — see [LICENSE](LICENSE). Copyright (c) 2026 Nesolagus developers.
