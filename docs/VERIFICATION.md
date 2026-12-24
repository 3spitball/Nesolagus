# Nesolagus Verification Record

This file preserves recorded local verification, CI run tables, release
artifact hashes, and historical soak/fuzz logs across Nesolagus releases.
Current architecture and behavior are in [DESIGN.md](DESIGN.md); release notes
are in [CHANGELOG.md](CHANGELOG.md); the frozen v1.0.0 calibration report is
[HUMANLIKENESS.md](HUMANLIKENESS.md).

## v1.0.1 (current)

Patch release: version identity, Phase 0 correctness/tooling fixes, docs, and
CI (code commit `6beaba7`). No level preset, selection, book, or
time-management parameter changed; historical v1.0.0 logs below are preserved
unchanged.

- **Version identity (2026-12-24):** `src/version.hpp` is the single version
  source (`kEngineVersion = "1.0.1"`). CMake, `tools/package_release.py`, CI,
  `tests/test_uci.cpp`, and `tests/uci_client.py` read or verify it. The built
  engine reports `Nesolagus 1.0.1` for both `--version` and UCI `id name`;
  `tools/package_release.py --version 1.0.0` is rejected against the source
  version, and the frozen v1 preset table is guarded by `test_select`.
- **Local CTest (LLVM-MinGW clang++ 23.1.6 + Ninja, temporary build dirs):**
  Release 9/9 in 8.08 s (`differential` passed with Python 3.7.9 /
  python-chess 1.10.0), Debug 9/9, and RelWithDebInfo ASan+UBSan 9/9. Suite:
  78 C++ unit cases (`test_board` 18, `test_search` 22, `test_select` 13,
  `test_book` 4, `test_uci` 21, plus `perft`), 13 Python dev-tool cases
  (`tool_unit_tests`), `uci_handshake`, and `differential`.
- **Local package dry-run (Windows x64):** `nesolagus-v1.0.1-win64.zip`
  153,788 bytes (SHA-256
  `8ef3a4cffec1cbcc1f9b13b14dc6b1f6343c3931413b180800d6c2643eb112ce`),
  packaging the 250,880-byte local Release binary (SHA-256
  `5919e6de8326f0fa6c4bae8d72914036a1166f2acee07b6dca86da4b60d17a7d`).
  Extraction, packaged docs match, `--version` (`Nesolagus 1.0.1`), and UCI
  smoke (`bestmove g2g3`) were verified.
- **CI (2026-12-24):** `main` and annotated tag `v1.0.1` point to
  `cf99d88e8bfc27358b3dfe2cced6e07c16de9646`. The main push run
  [`51671041900`](https://github.com/3spitball/Nesolagus/actions/runs/51671041900)
  and tag-triggered run
  [`51671051754`](https://github.com/3spitball/Nesolagus/actions/runs/51671051754)
  (`event=push`, `ref=v1.0.1`) both passed all four jobs; the tag run's
  "Verify tag matches source version" step confirmed `v1.0.1`.

  | Job (tag run) | Runner / toolchain | CTest | Packaging / artifacts |
  | --- | --- | --- | --- |
  | Linux GCC Release | `ubuntu-26.04`, GCC 15.2.0 | 9/9 in 9.08 s; `differential` passed with `python-chess` | `nesolagus-v1.0.1-linux-x64.tar.gz` (146,672 bytes; SHA-256 `185fe186d871c8d52e2c0225305b0a99b2365e3d66f8fc29e49ba23ff0c22686`) verified on Linux (`--version` `Nesolagus 1.0.1`, smoke `bestmove g2g3`); binary 219,400 bytes, SHA-256 `a3afa0e1eba47b4da49a536ebef5cddf362841d13c06b0afb3b2982cb1917a08`; artifacts `nesolagus-release-linux-x64` and `nesolagus-linux-gcc-binary` |
  | Linux Clang Release | `ubuntu-26.04`, Clang 21.1.8 | 9/9 in 6.65 s; `differential` skipped | binary 195,624 bytes, SHA-256 `1a453fe8a5d7024319a8d072b827b50300008316653307c47330df64d9c22832`; artifact `nesolagus-linux-clang-binary` |
  | Windows MSVC Release | `windows-2025-vs2026`, MSVC 19.52.37032.0 | 9/9 in 9.62 s; `differential` skipped | `nesolagus-v1.0.1-win64.zip` (126,406 bytes; SHA-256 `faa2be151f201b20b896dc261afb2549275bd19306b130b11e382dc56419ce60`) verified on Windows (`--version` `Nesolagus 1.0.1`, smoke `bestmove g2g3`); binary 164,864 bytes, SHA-256 `74370af3b850f094b9fead5cf4d87e1b515ec46712dc9e805cd9336449e99046`; artifacts `nesolagus-release-win64` and `nesolagus-windows-msvc-binary` |
  | Linux ASan+UBSan | `ubuntu-26.04`, Clang 21.1.8, RelWithDebInfo | 9/9 in 17.26 s; `differential` skipped; leak detection on | none |
- **Artifact inspection:** the downloaded tag-run archives contain the
  expected file sets (binary plus `LICENSE`, `README.md`, `docs/DESIGN.md`,
  `docs/HUMANLIKENESS.md`) and each archive SHA-256 matches its `.sha256`
  file. Packaged docs match the repository at `cf99d88` byte-for-byte
  (`README.md` `149c616217c1527223d5c725fb4cc12856e4e6bd002c86c88840a232a6b065d1`,
  `docs/DESIGN.md` `554c118fce24d84031e7eef510bb423605e09bba3af79b76b8484bff0266ed28`,
  `docs/HUMANLIKENESS.md` `66421776d8d1e2ed9ca18f91253ee96dede9dddbc33d9b167f8321b1ecedcfc7`,
  `LICENSE` `c622272b691620096d42b30b66b80b54ed977218364cd99d794da35e9085d75e`).
  The Linux tar.gz has binary mode 0755, docs 0644, uid/gid 0, and fixed
  mtime 2026-12-24T00:00:00Z; the win64 zip entries use fixed date
  2026-12-24 00:00:00 with modes 0755/0644. The zip's `nesolagus.exe` and the
  tar.gz's `nesolagus` match the raw `nesolagus-windows-msvc-binary` and
  `nesolagus-linux-gcc-binary` artifacts; extracted `nesolagus.exe` ran
  locally reporting `Nesolagus 1.0.1` and produced `uciok`, `readyok`, and
  `bestmove g2g3` in the UCI smoke test.
- **Published GitHub Release:**
  [`v1.0.1`](https://github.com/3spitball/Nesolagus/releases/tag/v1.0.1)
  (release ID `496635592`) was published on 2026-12-24T21:39:06Z with four
  assets from the tag run; all four were downloaded publicly and matched the
  hashes below:

  | Asset | Bytes | SHA-256 |
  | --- | ---: | --- |
  | `nesolagus-v1.0.1-linux-x64.tar.gz` | 146,672 | `185fe186d871c8d52e2c0225305b0a99b2365e3d66f8fc29e49ba23ff0c22686` |
  | `nesolagus-v1.0.1-linux-x64.tar.gz.sha256` | 100 | `8d76c555f3dd48018ae99ca47ffbc7f3accbf9c711293265c385f4762a5f209d` |
  | `nesolagus-v1.0.1-win64.zip` | 126,406 | `faa2be151f201b20b896dc261afb2549275bd19306b130b11e382dc56419ce60` |
  | `nesolagus-v1.0.1-win64.zip.sha256` | 93 | `e5efaa095f1392e58134f3c3544b90b93694b5ea9548ce84528dac8391eebe0e` |

  This verification entry is a post-tag docs-only commit; tag `v1.0.1`
  remains at `cf99d88` and release assets are those built by its tag run.

## Phase 2 — adaptive time management (unreleased, after v1.0.1)

Behavioral clock work on `main`; `src/version.hpp` remains `1.0.1` until the
next release. No preset, selection, opening-book, or evaluation parameter
changed. Architecture and formulas are in [DESIGN.md](DESIGN.md).

- **Design (`v2g`):** clock reserve `clamp(remaining/24, 220, 320)` plus
  `MoveOverhead`; spendable time split over a 64-move sudden-death or 40-move
  increment horizon (or `movestogo`) plus 3/4 of the increment; pre-search
  complexity multiplier `0.25 + 0.62*c + 2.20*smoothstep((c - 0.69)/0.06)`;
  smooth 50%→80% cap over 150–800 ms spendable; hard =
  `min(cap, soft + max(2, soft/4))`. Clock-mode depth-1 partial retention
  feeds completed root candidates to selection; fixed
  `movetime`/depth/nodes/`infinite`, external `stop`, and the synchronous
  zero-budget path for clocks inside the reserve floor remain unchanged in
  contract.
- **Baseline (v1.0.1 source, 560-game `1+0` round-robin, 20 games/pairing):**
  0 anomalies/time losses and 0 probability issues, but 4,796/63,725 fallbacks
  (7.53%): L1 58/6,500, L2 139/8,451, L3 401/8,509, L4 511/8,263, L5
  870/8,645, L6 787/8,108, L7 991/7,721, L8 1,039/7,528.
- **Candidate `v2g` (pre-cleanup binary, same 560-game `1+0` protocol):** 0
  anomalies/time losses and 0 probability issues; 15/56,977 fallbacks
  (0.026%): L1 2/5,657, L2 6/6,599, L3 4/7,246, L4 2/7,538, L5 1/7,606, L6–L8
  0/7,941, 0/7,730, 0/6,660. All 15 fallbacks occurred at complexity 0.000 and
  clocks of 416–986 ms (no depth-1 root move completed); none were on the
  zero-budget path. Worst own-clock margin 247 ms (available 251, latency 4);
  move latency median 5 ms, p90 17 ms, max 72 ms (n=57,672 all bestmoves;
  non-book decisions n=51,400, median 6, p90 18, max 72). 32 `tdebug soft=0`
  zero-budget rows, none of which fell back. Latency by complexity bucket
  (non-book decisions, n / mean ms): `[0.0,0.2)` 1,231/3.32, `[0.2,0.4)`
  9,814/3.69, `[0.4,0.6)` 24,607/6.61, `[0.6,0.8)` 15,232/13.67, `[0.8,1.0]`
  516/15.83 — strictly rising with n≥516.
- **Candidate `v2g` 56-game `1+0` smoke (2 games/pairing):** 0
  anomalies/time losses, 0 probability issues, 0/5,760 fallbacks; worst
  own-clock margin 363 ms (available 369, latency 6); move latency median
  5 ms, p90 16 ms, max 53 ms (n=5,838); zero-budget `tdebug` rows 0; latency
  by bucket (non-book decisions): 141/2.30, 1,073/2.84, 2,515/5.91,
  1,411/14.35, 64/15.84 — strictly rising with n≥64.
- **Candidate `v2g` increment ladders (same copied pre-cleanup binary, 56 games
  each, 2 games/pairing, concurrency 2):**
  - `3+2`: 0 anomalies/time losses, 0 probability issues, 0/5,161 fallbacks,
    0 zero-budget `tdebug` rows; worst own-clock margin 742 ms (available
    2,793, latency 2,051). Latency by bucket (non-book decisions, n / mean
    ms): 88/135.59, 610/373.06, 2,120/623.58, 1,624/1,546.60, 159/2,280.74 —
    strictly rising with n≥88.
  - `5+3`: 0 anomalies/time losses, 0 probability issues, 0/4,971 fallbacks,
    0 zero-budget `tdebug` rows; worst own-clock margin 997 ms (available
    4,000, latency 3,003). Latency by bucket: 81/404.33, 568/460.06,
    2,132/1,010.77, 1,496/2,279.30, 135/3,490.88 — strictly rising with n≥81.
- **Post-cleanup verification:** after removing dead first-deadline fields and
  the `tdebug` diagnostic (behavior-neutral), the Release binary was rebuilt
  and a 56-game `1+0` smoke (concurrency 4) gave 0 anomalies/time losses, 0
  probability issues, 0/5,941 fallbacks; worst own-clock margin 282 ms
  (available 285, latency 3); move latency median 5 ms, p90 18 ms, max 54 ms
  (n=6,018); non-book latency n=5,381, median 5, p90 20, max 54; latency by
  bucket: 117/2.41, 1,045/2.91, 2,583/6.02, 1,577/13.94, 59/19.05 — strictly
  rising with n≥59.
- **Local CTest (LLVM-MinGW clang++ 23.1.6 + Ninja, post-cleanup source):**
  Release 9/9 in 5.24 s, Debug 9/9 in 21.45 s, RelWithDebInfo ASan+UBSan 9/9 in
  13.57 s. Suite: 86 C++ unit cases (`test_board` 18, `test_search` 27,
  `test_select` 15, `test_book` 4, `test_uci` 22, plus `perft`), 13 Python
  dev-tool cases (`tool_unit_tests`), `uci_handshake`, and `differential`
  (Python 3.7.9 / python-chess 1.10.0).
- **CI (2026-12-24):** push run
  [`51690005754`](https://github.com/3spitball/Nesolagus/actions/runs/51690005754)
  on code commit `2220665` passed all four jobs (Linux GCC Release, Linux
  Clang Release, Windows MSVC Release, Linux ASan+UBSan).

## v1.0.0 and earlier (historical record)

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

## Design notes: earlier local verification detail (Phases 0-5)

These sections were originally part of `docs/DESIGN.md`; they are retained
here for the historical record.

## Local Verification Results (Phases 0–5)

Environment: Windows development machine (i5-12400F, 6 cores/12 threads,
32 GB RAM), LLVM-MinGW GCC via Ninja/CMake, with normal desktop background
load. The engine itself is single-threaded; Phase 4 matches ran 2–4 concurrent
games and Phase 5 clocked soak ran 2 concurrent games. MSVC, GitHub CI, and a
Linux build host were not available locally; local verification preceded git
initialization, and after a local commit and annotated `v1.0.0` tag the
repository was pushed to GitHub and all four CI jobs passed on hosted runners
(see below). Detailed calibration setup, sample sizes, CIs, and
weak/unresolved metrics are in `docs/HUMANLIKENESS.md`; Phase 5 hardening,
fuzzing, soak, packaging, and release verification follow the Phase 4 summary
below.

### Builds and tests

- **Release CTest (current sources, temporary build directory outside the
  repository):** 9/9 targets pass in 6.92 s: `test_board` (18 tests), `perft`,
  `test_search` (22), `test_select` (12), `test_book` (4), `test_uci` (21),
  `uci_handshake`, `tool_unit_tests` (10), and `differential`. `differential`
  ran against `python-chess` (CMake selected Python 3.14 with python-chess
  1.11.2) and matched 798 legal-move positions and 8 perft cases; earlier full
  `tools/differential.py` runs matched 5,589 positions and 14 perft cases.
  When `python-chess` is unavailable, the test still exits 77 as described
  above. The repository's frozen Phase 4 binary (`build/nesolagus.exe`) was not
  rebuilt; its earlier 8/8 Release CTest took 9.7 s with the pre-audit counts
  (`test_search` 19, `test_uci` 19).
- **Debug build (assertions on):** current sources in a temporary build
  directory outside the repository; 9/9 CTest pass in 23.80 s (perft and
  test_uci dominate).
- **RelWithDebInfo + ASan/UBSan:** current sources in a temporary build
  directory outside the repository (`-DNESOLAGUS_SANITIZE=ON`); 9/9 CTest pass
  in 16.07 s with no sanitizer findings. The repository `build/` Release binary
  was not rebuilt.
- **Perft:** suite passes; Phase 1 deep spot checks: startpos depth 6 =
  119,060,324, Kiwipete depth 5 = 193,690,690 (≈22–25M nps Release).

### Search benchmarks (Release, final build)

Fresh process per position, default 16 MB hash, `Seed=12345`, `OwnBook=false`,
`go depth 6`, 5 runs; medians reported. Exact-root scoring is deterministic for
nodes/selected move when `Seed` is fixed.

| Position (FEN) | Nodes | Median time | Median nps | Search best (cp) | Selected with Seed 12345 |
| --- | --- | --- | --- | --- | --- |
| startpos | 430,903 | 168 ms | 2.56M | `b1c3` (cp 10; PV `b1c3 b8c6 g1f3 g8f6 d2d4 d7d5`) | `g1f3` |
| Italian: `r1bqk1nr/pppp1ppp/2n5/2b1p3/2B1P3/5N2/PPPP1PPP/RNBQK2R w KQkq - 4 4` | 3,057,882 | 1,494 ms | 2.05M | `b1c3` (cp 10; PV `b1c3 g8f6 e1g1 e8g8 d2d3 d7d6`) | `h2h3` |
| Midgame: `r1bq1rk1/pp2pbpp/2n1pn2/2pp4/3P4/2PBPN2/PP1N1PPP/R1BQ1RK1 w - - 0 8` | 2,493,727 | 1,128 ms | 2.21M | `d4c5` (cp 111; PV `d4c5 d8c7 d1a4 e6e5 f1d1 c8g4`) | `d1e2` |

At depth 6, all quiet startpos/Italian candidates share the same shallow
handcrafted score (cp 10), so selection variety is expected; with `Seed=0`
different runs sample different moves (e.g. `g1f3`, `b1c3`, `d4d2` etc. were
observed). Phase 2's PVS-root startpos `go depth 6` was 69,133 nodes in 26 ms
(≈2.6M nps); exact-root scoring is ≈6.2× nodes and ≈6.5× time there, with
≈2.0–2.6M nps still well above the 200k nps target. The qsearch stalemate
fix changed leaf scores slightly (nodes moved about ±1.5%) and added about
13–14% time compared with the pre-fix 148/1,317/992 ms.

**Memory/startup/size:** default 16 MB hash uses 20.39 MB working set after
`uci` handshake (16.91 MB private bytes, 20.39 MB peak); after `go depth 6`
startpos 21.40 MB working set (17.13 MB private, 21.48 MB peak). Startup +
`uci` handshake over 12 fresh processes: min 10.1 ms, median 11.0 ms, max
16.9 ms. `build/nesolagus.exe` = 243,712 bytes (238.0 KiB); the post-audit
current-source Release binary in the temporary build directory is 244,224
bytes (238.5 KiB), SHA-256
`7118C93F648A313C8D43BD1441B7BD4493B4F91D9F2254A22DC4BC8471329F65`.

### Opening book data

- 56 lines, 54 at 10 plies, 1 at 9, 1 at 8 (min 8, max 10); line weights
  3–13, total 400; 332 positions with outgoing moves; 387 edges; 40 branching
  positions, max branching 8; no line is a strict prefix of another; all leaf
  positions out of book.
- First-move weights: `e2e4` 180, `d2d4` 112, `g1f3` 48, `c2c4` 40, `g2g3` 6,
  `b1c3` 5, `b2b3` 5, `f2f4` 4.
- `test_book` validates all of the above plus weight aggregation/transpositions
  and weighted sampling; `test_uci` and `uci_client.py` verify instant book
  replies, seed variety/reproducibility, book gating, and out-of-book search.

### cutechess-cli clocked matches (Phase 3 historical build, pre-200 ms margin)

These Phase 3 / pre-Phase-4-calibration results used the earlier Release build
before the fixed 200 ms safety margin and zero-budget reply path were added.
They are kept as history only. Scaled `1+0` testing on this build later
produced time losses (own-clock margins −52/−1/−2 ms); the post-fix clean
`1+0` calibration matrix and 3+2/5+3 ladder are summarized below and reported
in full, with CIs, in `docs/HUMANLIKENESS.md`.

`cutechess-cli` 1.5.1 was run with the post-audit final `build/nesolagus.exe`
copied to a temp directory, `option.Hash=8`, `-recover`, `-concurrency 1`,
`-maxmoves 120`, and `-debug all` for logs. All moves were legal, no
crashes/stalls occurred, and no game ended in a time loss. Across the 60 games
there were 7,978 decisions, 598 book replies, 1,126 mistakes, 122 mate locks,
3 fallbacks, and no decision-log probability issues.

| Match | Games / TC | Result | Notes |
| --- | --- | --- | --- |
| L2 self-play | 20, `2+0.02` | L2A 14–6 | 5 White mates, 11 Black mates, 4 maxmoves draws; worst own-clock margin 1,177 ms (available 1,225, latency 48); 198 book replies, 642 mistakes, 35 mate locks, 2 fallbacks; median move 7 ms (p90 40, max 114) |
| L6 self-play | 10, `2+0.05` | L6A 4.5–5.5 | 7 White mates, 2 Black mates, 1 maxmoves draw; worst margin 40 ms (available 136, latency 96); 100 book, 102 mistakes, 25 mate locks, 0 fallbacks; median move 52 ms (p90 164, max 261) |
| L8 self-play | 8, `2+0.02` | L8A 4–4 | 5 White mates, 1 Black mate, 1 insufficient-material draw, 1 maxmoves draw; worst margin 28 ms (available 74, latency 46); 80 book, 24 mistakes, 18 mate locks, 0 fallbacks; median move 21 ms (p90 127, max 243) |
| L6 self-play | 8, `1+0.02` | L6C 5–3 | 3 White mates, 3 Black mates, 1 stalemate draw, 1 maxmoves draw; worst margin 32 ms (available 70, latency 38); 80 book, 78 mistakes, 14 mate locks, 1 fallback; median move 22 ms (p90 74, max 119) |
| L1 Solid vs L8 Aggressive | 8, `1+0.02` | L8 8–0 | 4 White mates, 4 Black mates; worst margin 49 ms (available 71, latency 22); 80 book, 78 mistakes, 21 mate locks, 0 fallbacks; median move 6 ms (p90 79, max 144) |
| L4 self-play | 6, `1+0.01` | L4A 3–3 | 3 White mates, 1 Black mate, 2 maxmoves draws; worst margin 25 ms (available 54, latency 29); 60 book, 202 mistakes, 9 mate locks, 0 fallbacks; median move 15 ms (p90 45, max 73) |

- **Opening variety:** Across all 60 games the first moves were `e4`×24,
  `d4`×22, `Nf3`×10, `c4`×3, `g3`×1. L2 self-play (20 games): `d4`×9, `e4`×5,
  `Nf3`×4, `g3`×1, `c4`×1 across 13 distinct opening names/16 ECO codes
  (Benko's Opening, Caro-Kann, English, King's Indian, Nimzo-Indian, Queen's
  Gambit declined, Queen's Indian, Queen's pawn game, Queen's pawn Mason
  variation, Reti, Reti Opening, Two knights defense, Vienna gambit). L6
  `2+0.05` had 8 openings/9 ECO codes, L8 7/8, L6 `1+0.02` 8/8, and L1 Solid
  vs L8 Aggressive 6/8. L4 tiny match: 6 distinct openings in 6 games (French,
  Giuoco Piano, Queen's Gambit declined, Queen's Indian, Reti, Ruy Lopez).
- **Book usage:** Book replies totaled 598 across the 60 games: L2 198, L6
  100, L8 80, L6C 80, L1S 80, L4 60 (some low-weight lines leave book earlier
  than 10 plies). Search fallbacks occurred 3 times (2 in L2, 1 in L6C); all
  were single-candidate decisions with probability 1.0. Decision logs across
  the matrix had no probability-sum or chosen-move inconsistencies.
- **Low-clock time-loss fix:** before the 50% cap, an L6 self-play run at
  `tc=2+0.05` lost game 9 on time after 218 plies (`Termination "time
  forfeit"`); logs showed early moves consuming 0.19–0.25 s from the 2 s clock
  and endgames leaving ~40–45 ms cushion. After the cap, the post-audit 60-game
  matrix had zero time losses; worst margins were 25–49 ms in the
  low-clock/mixed matches and 1,177 ms in the fast L2 `2+0.02` match.
- **Determinism (fixed-mode self-play, current build):** L6 Balanced,
  `tools/selfplay.py --mode fixed --limit-kind depth --limit 4 --games 2` with
  `Seed=12345`, two independent runs: both exited 0 with 0 anomalies/issues and
  identical 230-ply movetexts in both games (both 0–1; movetext SHA-256
  `cb79f22028f93dee36b4f158e0abd3f54eb36cd6814a369e76434c96261a4d2d`, 456
  decisions with identical decision and move lines). With `Seed=54321` the run
  differed (67 plies, 1–0, 132 decisions; movetext SHA-256
  `8d9033b5995fb39492d85d0f2503459c65f8649d1a703228c77ef8b975125a89`).
  The previous Phase 3 clocked L4 `Seed=12345` `tc=inf depth=3` check had
  likewise matched identical SAN move sequences across two runs. Unit and UCI
  subprocess tests also verify identical fixed-seed decision logs and changes
  with a different seed.

### Phase 4 calibration summary (frozen presets)

Full methodology, sample sizes, confidence intervals, and weak/unresolved
metrics are in `docs/HUMANLIKENESS.md`; raw match logs, the held-out position
file, and the CC0 PGN remain outside the repository.

- **Held-out benchmark:** Lichess `2014-12` CC0 PGN, 400 sampled positions
  (200 each in 1400–1600 and 1600–1800 bands), levels 1–8 with
  `OwnBook=false`, `go movetime 200`, `Seed=12345`, `Hash=8`,
  `MoveOverhead=30`, and Stockfish 19 depth 10 (Threads=1, Hash=16) as the
  negative-log-likelihood/blunder reference. Top-1/top-3/chosen agreement,
  NLL/rank distribution, blunder profile by band/phase/complexity, timing by
  complexity, and anomalies are reported there; the benchmark was not used to
  tune any frozen parameter.
- **`1+0` strength:** 688-game anchor matrix and 560-game level round-robin
  had zero time losses, anomalies, or probability issues. Every level beat the
  Material and Random anchors; vs SF1320 the 24-game scores ranged from 2.1%
  (L1/L2) to 47.9% (L8, 11.5/24). Round-robin scores rose from 15.7% (L1) to
  66.1–66.4% (L7/L8), but ordering was not monotonic (L5 beat L8 13.5–6.5,
  L3 beat L4 11.5–8.5) and zero-budget fallbacks were frequent at high levels
  (1,021 of L8's 7,866 decisions).
- **Increment TCs:** `3+2` and `5+3` ladders (4 games/level vs SF1320, 32
  games each) had zero anomalies, probability issues, or fallbacks, with
  Nesolagus own-clock minimum margins 726 ms and 959 ms. Scores were 42.2% and
  54.7% overall; zero-budget fallbacks disappeared, but with 4 games/level the
  ordering among middle/high levels is not resolved.
- **Styles and clock behavior:** 60-game style round-robin plus 48
  style-strength games and 20 L6 clocked self-play games had zero anomalies or
  probability issues; worst Nesolagus own-clock margins 226, 223, and 224 ms.
  Style biases are behaviorally active; style strength ordering is unresolved
  at these sample sizes.

## Phase 5 Hardening and Release (local)

Phase 5 fixed the six post-Phase-4 audit findings, added regression tests
(including one new UCI edge-case test), and ran hardening, fuzzing, soak, and
packaging verification.
The frozen v1.0 presets were not changed; `src/presets.hpp`, `src/time.cpp`,
`src/time.hpp`, and the repository evidence binary `build/nesolagus.exe` keep
their Phase 4 hashes. `src/uci.cpp`, `src/search.cpp`, and `src/board.cpp`
changed for the fixes below; tests and dev tooling also changed.

### Audit fixes

1. **Pipelined `stop` then `go` (`src/uci.cpp`):** if a second `go` arrives
   while a search is active and `stop_` is unset, it is still ignored. If
   `stop_` is already set (e.g. a pipelined `stop` followed by `go`),
   `handle_go` now calls `stop_search_and_wait()`, joins the stopped worker,
   clears `stop_`, and starts the new search. Any joinable finished worker is
   joined first, preserving finish-race output ordering. Covered by `test_uci`
   `pipelined_stop_then_go_starts_a_new_search`.
2. **Fifty-move/repetition TT guards (`src/search.cpp`):** root and negamax TT
   probes/stores are skipped when `halfmove_clock >= 80`, and qsearch returns 0
   for `ply > 0 && halfmove_clock >= 4 && has_repetition()`. This prevents
   cached scores from leaking across the fifty-move/repetition boundary.
   Covered by `test_search` `tt_entries_are_skipped_near_fifty_move_limit` and
   `qsearch_recognizes_repetition_draw`.
3. **FEN castling validation (`src/board.cpp`):** duplicate castling letters
   and claimed castling rights unsupported by the required king/rook home
   squares are rejected, leaving the board unchanged.
4. **Candidate/decision weighting (`tools/neso_harness.py`,
   `tools/match.py`):** harness summaries retain `candidate_count`.
   `_merge_engine_stats` weights style/noise means by candidates and
   complexity/pressure means by decisions, falling back to decisions for older
   cached summaries that lack `candidate_count`.
5. **Human-eval summary shape (`tools/human_eval.py`):** top-level
   `human_baseline.blunder` uses
   `_blunder_profile(..., include_complexity=False)` (keys `by_band`,
   `by_phase`, `overall`), while per-level `blunder.engine` and
   `blunder.human` retain `by_complexity`.
6. **Tooling cleanup:** removed the dead `_with_complexity` helper and the
   no-op transcript loop.
7. **Regression tests:** audit fixes added `test_search` cases
   `tt_entries_are_skipped_near_fifty_move_limit`,
   `qsearch_recognizes_repetition_draw`, and
   `qsearch_stalemate_overrides_stand_pat_cutoff`, and `test_uci` cases
   `pipelined_stop_then_go_starts_a_new_search` and
   `movestogo_and_tiny_clocks_still_return_a_legal_move`. The suite now has 77
   C++ unit tests (`test_board` 18, `test_search` 22, `test_select` 12,
   `test_book` 4, `test_uci` 21) plus 10 Python tool unit tests
   (`tool_unit_tests`), `perft`, `uci_handshake`, and `differential`.

### Hardening verification (local)

- **Builds/tests:** current-source Release CTest 9/9 in 6.92 s, Debug 9/9 in
  23.80 s, and RelWithDebInfo ASan+UBSan 9/9 in 16.07 s, all in temporary build
  directories outside the repository (LLVM-MinGW GCC). The repository
  `build/nesolagus.exe` was not rebuilt.
- **Targeted checks:** a Release external UCI check confirmed pipelined `stop`
  then `go depth 2` produces two `bestmove`s and a depth-2 second search, and a
  near-fifty-move position (`halfmove 98`) reports `score cp 0` instead of a
  stale cached score. Python checks covered `_blunder_profile` shape,
  `_merge_engine_stats` (explicit stats, legacy summaries without
  `candidate_count`, and `aggregate_pairings`), `neso_harness.py` retaining
  `candidate_count`, and an end-to-end synthetic `human_eval.py evaluate
  --no-stockfish --levels 6 --styles Balanced --movetime-ms 50` exercise (0
  anomalies/issues; baseline lacked `by_complexity`, per-level profiles kept
  all five buckets).
- **Malformed-input fuzzing (dev-only harness):** 40 Release processes
  (40,077 injected lines plus raw byte fragments; oversize tokens, malformed
  FEN/options, random legal/illegal moves) and 6 RelWithDebInfo ASan+UBSan
  processes (1,877 lines plus raw fragments). All exited 0, answered `isready`
  with `readyok`, emitted a legal-format final `bestmove` (or `0000`), and
  produced 0 sanitizer errors/failures (`FUZZ OK`). Windows CRT text-mode stdin
  treats byte `0x1A` as EOF, so the generator excludes it;
  `ASAN_OPTIONS=detect_leaks=1` is unsupported by this Windows sanitizer
  runtime, so the ASan fuzz run used `halt_on_error=1` (with UBSan
  `halt_on_error=1`).
- **Fixed-limit soak (1,000 games):** four 250-game batches, all exited 0 with
  **0 anomalies and 0 probability issues**: L1 Balanced vs L8 Aggressive
  (`nodes 500`), L2 Solid vs L7 Balanced (`depth 2`), L3 Aggressive vs L6
  Solid (`nodes 700`), and L4 Balanced vs L5 Balanced (`nodes 600`). Totals:
  98,287 decisions, 0 book (fixed limits bypass book), 5,288 mistakes, 713
  mate locks, 51,994 fallbacks; each batch produced 250 distinct movetexts.
  Results: 287 White wins, 258 Black wins, 455 draws. Fallbacks are legal
  search root moves (single-candidate `fallback=1`, probability 1.0, never
  uniform-random-legal) because shallow node limits often complete no
  iteration. Fixed-limit games have no wall-clock time-loss scope.
- **Clocked soak (200 games, `Seed=0`, varied openings, 2 concurrent
  games, `-maxmoves 120`):** five 40-game batches, all exited 0 with **0
  anomalies, 0 probability issues, and 0 time losses**. Worst own-clock margin
  was positive in every game (minimum 240 ms):

| Clocked batch (40 games) | Decisions (book / mistakes / locks / fallbacks) | Worst own-clock margin | Openings / ECOs | First moves |
| --- | --- | --- | --- | --- |
| `1+0.02` L1 Balanced vs L8 Aggressive | 2,986 (399 / 415 / 105 / 1) | 247 ms | 19 / 23 | `e4`×14, `d4`×9, `Nf3`×8, `c4`×6, `g3`×2, `b3`×1 |
| `2+0.05` L2 Solid vs L7 Balanced | 3,373 (398 / 394 / 113 / 0) | 274 ms | 24 / 32 | `e4`×17, `d4`×15, `Nf3`×5, `Nc3`×1, `b3`×1, `c4`×1 |
| `1+0.02` L4 Balanced vs L5 Solid | 5,676 (400 / 854 / 80 / 11) | 240 ms | 19 / 28 | `e4`×19, `d4`×12, `c4`×6, `Nf3`×2, `f4`×1 |
| `2+0.05` L3 Aggressive vs L6 Balanced | 4,650 (400 / 532 / 105 / 3) | 275 ms | 20 / 28 | `e4`×19, `d4`×13, `Nf3`×4, `c4`×3, `b3`×1 |
| `3+0.1` L6 Balanced self-play | 5,848 (395 / 424 / 101 / 0) | 324 ms | 21 / 24 | `e4`×16, `c4`×12, `d4`×7, `Nf3`×4, `f4`×1 |
| **Total** | **22,533 (1,992 / 2,619 / 504 / 15)** | **240 ms** | — | 99 White wins, 88 Black wins, 13 draws |

  Move latency medians across those five batches were 8 / 40 / 23 / 51 / 101
  ms (p90 71 / 146 / 58 / 136 / 273 ms; max 129 / 274 / 95 / 254 / 448 ms).
  The earlier fixed-`Seed` clocked pilot batches were superseded by these
  varied-opening batches for variety coverage.
- **Local release package:** `nesolagus-v1.0.0-win64.zip` was built in a
  temporary `dist/` directory outside the repository from the post-audit
  LLVM-MinGW Release binary (244,224 bytes; SHA-256
  `7118C93F648A313C8D43BD1441B7BD4493B4F91D9F2254A22DC4BC8471329F65`) and
  rebuilt with `tools/package_release.py --platform win64 --verify` using the
  final docs. It contains `nesolagus.exe`, `LICENSE`, `README.md`,
  `docs/DESIGN.md`, and `docs/HUMANLIKENESS.md`; extraction verification passed
  (`--version` = `Nesolagus 0.1.0`, UCI smoke `bestmove g2g3`) and checksums
  are recorded in the adjacent `.sha256` and `SHA256SUMS.txt` files beside the
  zip outside the repository. CI-built Linux/Windows packages use their own
  compilers and are verified separately below.
- **Frozen evidence:** `build/nesolagus.exe` SHA-256 remains
  `F108DAF4004A95BAB1A79576C4FC120A0C0BCB2FE0E50650B9F8428CEAFE71CA`;
  `src/presets.hpp` remains
  `831D944D91A011E9F6D012ED44F281CD5202A80D539C40A70A26A31393A1677E`;
  `src/time.cpp` and `src/time.hpp` also match their Phase 4 hashes.
  `src/uci.cpp` intentionally changed from the Phase 4 hash
  `A94BF3F02F0C7A6620A6305E897B6B2060FDCE717E90D2DA4DB0ECCAD68C9096`
  to `5A28821ED3BCF92C33F374EC3882FD283980595D2C70FFDD98D6BA8B01219C61`
  for the `stop`/`go` fix. The engine's `id name`/`--version` string remains
  `Nesolagus 0.1.0` because it lives in the frozen `src/presets.hpp`; the
  archive is labeled v1.0.0.

### Release packaging and repository state (post-verification)

- **Packager (`tools/package_release.py`):** dev-only Python 3.7+ stdlib script
  that builds a deterministic archive from a compiled engine binary,
  `LICENSE`, `README.md`, `docs/DESIGN.md`, and `docs/HUMANLIKENESS.md`:
  `nesolagus-v1.0.0-linux-x64.tar.gz` (binary mode 0755, docs 0644) or
  `nesolagus-v1.0.0-win64.zip`. Entries use fixed order and timestamps
  (2026-12-24 00:00 UTC; tar/gzip mtime fixed, uid/gid 0), so identical inputs
  and docs yield identical archive bytes. It writes `<archive>.sha256` and by
  default verifies the extracted archive: exact file set, packaged files match
  the repository, extracted binary `--version` reports a `Nesolagus ...` line
  with exit 0, and a `uci`/`isready`/`position startpos`/`go depth 2`/`quit`
  smoke test yields `uciok`, `readyok`, and a legal-format `bestmove`.
  `--no-verify` skips extraction/verification.
- **Local packager checks:** on Windows, repeated local win64 builds produced
  identical archive SHA-256 values and passed full extraction verification
  (`--version` = `Nesolagus 0.1.0`, smoke `bestmove g2g3`). A `linux-x64`
  tar.gz was also created deterministically on Windows for layout inspection
  before CI; CI then built, extracted, and verified the real Linux archive on
  Linux (below).
- **CI artifacts:** `.github/workflows/ci.yml` uploads raw binaries for Linux
  GCC, Linux Clang, and Windows MSVC; the Linux GCC and Windows MSVC jobs run
  the packager with default verification and upload the release archive +
  checksum.
- **Repository:** public GitHub repository `3spitball/Nesolagus` (`origin`
  `https://github.com/3spitball/Nesolagus.git`), branch `main`, annotated
  `v1.0.0` tag, and a published
  [`v1.0.0` release](https://github.com/3spitball/Nesolagus/releases/tag/v1.0.0).
  The initial push triggered CI run `51558757711`; the tag-triggered run
  `51560355898` passed all four jobs on commit `9294130` and supplied the
  four release assets (below). Generated `build*/` and `dist/` trees are
  gitignored; the frozen Phase 4 `build/nesolagus.exe` and temporary local
  package directory remain outside version control.

### GitHub Actions CI verification

Workflow `CI`, run
[`51558757711`](https://github.com/3spitball/Nesolagus/actions/runs/51558757711),
passed on commit `45946fdccf6d72fcccc5a8b2f04524aa812f9a15` (2026-12-24):

| Job | Runner / toolchain | CTest | Packaging / artifacts |
| --- | --- | --- | --- |
| Linux GCC Release | `ubuntu-26.04`, GCC 15.2.0 | 8/8 in 9.32 s; `differential` passed with `python-chess` | `nesolagus-v1.0.0-linux-x64.tar.gz` (158,693 bytes; SHA-256 `dae5b1b3c0aca1fcda4fbf20014c0610e96c6ff3ad4b31f6abb23f4fa21b7bb8`) verified on Linux (`--version` `Nesolagus 0.1.0`, smoke `bestmove g2g3`); binary 215,288 bytes, SHA-256 `06c13cfa42bcf6ff2eced716ce09fb68b34656b243180bf1ffe6b77445e32f97`; artifacts `nesolagus-release-linux-x64` and `nesolagus-linux-gcc-binary` |
| Linux Clang Release | `ubuntu-26.04`, Clang 21.1.8 | 8/8 in 6.95 s; `differential` skipped (no `python-chess`) | binary 190,888 bytes, SHA-256 `1c23683866c2a534fb6f8dd9182a14bb4ae0dfce8d3cba07664dcf8d95b45c5a`; artifact `nesolagus-linux-clang-binary` |
| Windows MSVC Release | `windows-2025-vs2026`, MSVC 19.52.37032.0 | 8/8 in 9.83 s; `differential` skipped | `nesolagus-v1.0.0-win64.zip` (140,800 bytes; SHA-256 `f8cda190349a0e420955c771f83d548868bd4ee94b02c516503033b2a7b211f3`) verified on Windows (`--version` `Nesolagus 0.1.0`, smoke `bestmove g2g3`); binary 161,280 bytes, SHA-256 `5b1166e0220492c21285181fef0666b31cc9e04a3bc5205cba88ef111f2af86c`; artifacts `nesolagus-release-win64` and `nesolagus-windows-msvc-binary` |
| Linux ASan+UBSan | `ubuntu-26.04`, Clang 21.1.8, RelWithDebInfo | 8/8 in 14.53 s; `differential` skipped; leak detection on | none |

- **Artifact inspection:** the downloaded archives contain the expected file
  sets (binary plus `LICENSE`, `README.md`, `docs/DESIGN.md`,
  `docs/HUMANLIKENESS.md`), and each archive SHA-256 matches its `.sha256`
  file. The Linux tar.gz has binary mode 0755, docs 0644, uid/gid 0, and fixed
  mtime 2026-12-24T00:00:00Z; its docs match the LF repository bytes. The
  win64 zip entries use fixed date 2026-12-24 00:00:00 and modes 0755/0644; its
  binary matches the raw `nesolagus-windows-msvc-binary` artifact, and running
  that downloaded binary locally produced `Nesolagus 0.1.0`, `uciok`,
  `readyok`, and `bestmove g2g3`.
- **CRLF nuance:** GitHub's Windows checkout converted the four docs to CRLF,
  so this run's win64 archive docs differ from the LF repository files only in
  line endings (they match after LF normalization). `.gitattributes` now sets
  `* text=auto eol=lf` so later Windows checkouts package byte-identical docs.
- **Recorded hashes:** archive hashes above belong to run `51558757711`; each
  CI rerun uploads archives with their own `.sha256` files, so hashes for
  later docs-only commits are recorded there.

### Tag-triggered CI and published GitHub Release

After the docs/.gitattributes update, `main` and tag `v1.0.0` point to
`9294130c2cc514206b78c09615cd95e51aa0337f`. The tag-triggered workflow `CI`
([run `51560355898`](https://github.com/3spitball/Nesolagus/actions/runs/51560355898),
`event=push`, `ref=v1.0.0`) passed all four jobs on 2026-12-24:

| Job | CTest | Packaging / artifacts |
| --- | --- | --- |
| Linux GCC Release | 8/8 in 9.33 s; `differential` passed with `python-chess` | `nesolagus-release-linux-x64` built and verified on Linux |
| Linux Clang Release | 8/8 in 8.21 s; `differential` skipped | raw binary artifact |
| Windows MSVC Release | 8/8 in 9.75 s; `differential` skipped | `nesolagus-release-win64` built and verified on Windows |
| Linux ASan+UBSan | 8/8 in 15.35 s; leak detection on | none |

The repository was made public and the
[`v1.0.0` GitHub Release](https://github.com/3spitball/Nesolagus/releases/tag/v1.0.0)
was published on 2026-12-24 with four assets from that run:

| Asset | Bytes | SHA-256 |
| --- | ---: | --- |
| `nesolagus-v1.0.0-linux-x64.tar.gz` | 161,480 | `54ca6bb60416029cbd1680c20d0a027a193d46efb99d0a1635584430800b78c3` |
| `nesolagus-v1.0.0-linux-x64.tar.gz.sha256` | 100 | `cd4a1d1adbe30248802c76a53b537917bb041c43caf94631e28ae7f3b2267ee5` |
| `nesolagus-v1.0.0-win64.zip` | 143,033 | `3239823efc3627868052e138cfa17201894cbf8a0d9fcd6a73f635a86caf9e0a` |
| `nesolagus-v1.0.0-win64.zip.sha256` | 93 | `49e3430c57d1a0b90ed5ce735383257b969a9d3a08fe66155fcf80aafa7e0e9f` |

Both archive hashes match their `.sha256` files. The Linux archive contains
the 215,288-byte Linux GCC binary (SHA-256
`06c13cfa42bcf6ff2eced716ce09fb68b34656b243180bf1ffe6b77445e32f97`, mode
0755, docs 0644, fixed mtime 2026-12-24T00:00:00Z, uid/gid 0); the Windows
archive contains the 161,280-byte MSVC binary (SHA-256
`0e91985fba4204c0452417e4d0009127c3b9131c824737a907e36e398ad5e914`) and the
four docs. Packaged docs byte-match the repository files at tag commit
`9294130` with no CRLF in the Windows zip. Extracted Windows `nesolagus.exe`
ran locally with `--version` output `Nesolagus 0.1.0` and UCI smoke
`uciok`/`readyok`/`bestmove g2g3`. All four assets were confirmed publicly
downloadable (HTTP 200) from the release.

### Remaining unverified items (Phase 5)

- **Environment limits:** MSVC and Linux builds were verified only on
  GitHub-hosted CI runners (`windows-2025-vs2026`, `ubuntu-26.04`) because this
  local machine has no MSVC toolset and no Linux toolchain/WSL distro. Local
  builds and the local Windows package remain LLVM-MinGW Windows x64 artifacts.
  The public repository and `v1.0.0` release are verified; CI artifacts remain
  subject to GitHub's retention policy.
- **Fuzzing scope:** randomized robustness evidence only, not exhaustive; the
  Windows text-mode `0x1A` byte and leak detection are excluded as noted above.
- **No retuning or new human evaluation:** frozen v1.0 presets ship unchanged;
  all Phase 4 calibration results, CIs, weak metrics, and the unrun blind
  club-player test remain as documented in `docs/HUMANLIKENESS.md`.
