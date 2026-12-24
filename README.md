# Nesolagus

Nesolagus is a small, dependency-free UCI chess engine written in C++17. It
aims to be a lightweight, handcrafted engine that plays plausible club-level
chess with human-like move selection, error modeling, and time use (see
[PLAN.md](PLAN.md)).

**Current version:** Nesolagus 1.0.1 (released). The engine `id name`,
`--version`, package labels, and release tags all derive from one source,
[`src/version.hpp`](src/version.hpp). `main` also contains unreleased Phase 2
adaptive time-management changes; the version stays 1.0.1 until the next
behavior release.

## Status

- **v1.0.0** shipped the complete v1 engine: 0x88 rules and legal move
  generation, iterative-deepening PVS search with an exact-candidate human
  layer, handcrafted tapered evaluation, 8 level presets, 3 style profiles, an
  embedded opening book, and offline calibration evidence. Presets are frozen.
- **v1.0.1** is a correctness, tooling, identity, and documentation patch; it
  changes no preset, selection, book, or time-management parameter.
- **Phase 2 (unreleased on `main`):** adaptive clock budgets replace the fixed
  200 ms reserve and 400 ms cap cliff; a clock-mode depth-1 cutoff keeps
  completed root candidates for selection; fixed limits (`movetime`, depth,
  nodes, `infinite`) are unchanged. Presets remain frozen.
- **Roadmap:** [PLAN.md](PLAN.md) covers the post-v1.0.0 work: measurement
  hardening, behavioral calibration, and v2.0.0.

v1.0.0 strength, style, clock, and held-out human-move results (including
weak/failed metrics) are in [docs/HUMANLIKENESS.md](docs/HUMANLIKENESS.md).
They are working rating targets and behavioral labels, not calibrated FIDE
ratings. Local/CI verification history is in
[docs/VERIFICATION.md](docs/VERIFICATION.md).

### Confirmed decisions

| Decision | Choice |
| --- | --- |
| Language / build | C++17, CMake ≥ 3.20, zero runtime dependencies, single native binary |
| Strength range | 8 levels, roughly 800–1900 estimated Elo; default level 6 (~1500–1600) |
| Primary use | Local GUIs and `cutechess-cli` (default `MoveOverhead` 30 ms) |
| License | MIT (see [LICENSE](LICENSE); copyright 2026 Nesolagus developers) |
| Calibration data | Public human-game datasets offline only, license-checked, never committed or shipped |
| Human validation | Offline metrics only; no blind club-player test planned |
| v1 presets | Frozen; weak/failed metrics stay disclosed in `docs/HUMANLIKENESS.md` |

## Build

Requirements: CMake ≥ 3.20 and a C++17 compiler (GCC, Clang, or MSVC). Ninja
is optional.

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build
```

With Ninja, add `-G Ninja`. On multi-config generators (Visual Studio), build
with `cmake --build build --config Release`. The opening book (`data/book.txt`)
is embedded at configure time: CMake generates `${build}/generated/book_data.hpp`
and re-runs configure automatically when the book changes.

Build options:

- `-DNESOLAGUS_BUILD_TESTS=OFF` — skip test targets and the dev-only dump tool.
- `-DNESOLAGUS_SANITIZE=ON` — enable AddressSanitizer + UndefinedBehaviorSanitizer
  (GCC/Clang only).

## Usage

`nesolagus` without arguments starts a UCI session on stdin/stdout. It ignores
unknown commands and never crashes on malformed input.

```text
$ ./nesolagus
uci
id name Nesolagus 1.0.1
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
captures, and attacks around the enemy king; `Balanced` adds no bias.

### Search and UCI behavior

- `go` accepts `depth`, `nodes`, `movetime`, `wtime`, `btime`, `winc`, `binc`,
  `movestogo`, `infinite`, and `searchmoves`. With no limiting token it defaults
  to depth 6; `go infinite` ignores co-specified limits and searches until
  `stop` (or `quit`).
- Search runs on a worker thread. `isready` answers immediately even during
  search; `stop` cancels promptly and every `go` emits exactly one legal
  `bestmove`. Forced positions answer immediately (except `infinite`);
  checkmate/stalemate answer `bestmove 0000`. A new `go` joins any
  still-finishing worker first, so rapid consecutive `go` commands are never
  dropped or reordered.
- Iterative-deepening `info` lines report `depth`, `seldepth`, `score cp` or
  `score mate N`, `nodes`, `nps`, `time`, and `pv` per completed iteration.
- **Root candidates:** every legal root move (filtered by `searchmoves`) is
  scored with an open window each iteration for exact deep/shallow diagnostics;
  alpha-beta/PVS still runs inside each subtree.
- **Human move selection:** after search, each candidate gets
  `perceived = deep_score + style_bias + seeded_noise`; the best-perceived
  margin forms a shortlist, and a softmax over perceived scores picks the move.
  With a level/complexity/pressure-dependent probability the pick switches to
  the temptation pool of non-best moves inside the severity bound. Forced mates
  are mate-locked to the shortest winning mates with no noise or mistakes.
  There is no uniform random-legal fallback: when no iteration completes, the
  searcher's legal root move is used and logged as `fallback=1`.
- **Opening book:** `data/book.txt` holds 56 hand-curated weighted lines of
  8–10 plies (332 positions); replies are instant, weighted, seeded, and only
  used for `OwnBook=true` with a computable time budget and unrestricted `go`.
- **Time use:** clock budgets leave an adaptive reserve (220 ms floor growing
  as `remaining/24` up to 320 ms, on top of `MoveOverhead`), spread the
  remaining spendable time over a 64-move sudden-death or 40-move
  increment/`movestogo` horizon, scale by the level time factor and a
  pre-search complexity curve, and cap a move smoothly from 50% to 80% of
  spendable time. A clock-mode depth-1 search cut off by the hard deadline
  keeps its completed root candidates for selection; the synchronous
  zero-budget emergency reply is reserved for genuinely impossible clocks.
  `movetime` keeps its fixed mapping
  (`factor * (1 + 0.30 * complexity)` of `movetime - MoveOverhead`).
- **Debug logging:** `debug on` emits one `info string decision ...` line before
  `bestmove` for each book or search decision; `debug off` suppresses it.
- **Not implemented:** null-move pruning, LMR, aspiration windows, pondering,
  multi-threading, tablebases, learned evaluation.

### Options

| Option | Range / values | Default | Behavior |
| --- | --- | --- | --- |
| `Level` | 1–8 | 6 | Active: depth cap, time factor, shortlist margin, temperature, noise, mistake probability and severity |
| `Style` | `Balanced`, `Solid`, `Aggressive` | `Balanced` | Active: style bias in perceived scores |
| `Hash` | 4–64 MB | 16 | Active: transposition table size |
| `MoveOverhead` | 0–5000 ms | 30 | Active: clock reserve |
| `OwnBook` | `true`/`false` | `true` | Active: allow instant opening-book replies |
| `Seed` | 0–2147483647 (0 = varied; nonzero = deterministic with fixed depth/nodes) | 0 | Active: seeds book/selection RNG as `(Seed, position key)` |

CLI flags: `--version`, `--help`.

## Tests

```sh
ctest --test-dir build --output-on-failure
```

On multi-config generators add `-C Release`. CTest builds 9 targets: 86 C++
unit cases (`test_board` 18, `test_search` 27, `test_select` 15, `test_book` 4,
`test_uci` 22, plus `perft`) and Python targets `uci_handshake` (stdlib
subprocess client), `tool_unit_tests` (13 dev-tool unit tests), and
`differential` (skipped with exit 77 when `python-chess` is absent). See
[docs/DESIGN.md](docs/DESIGN.md#testing-strategy) for per-target coverage.

Run the differential check manually (requires `pip install python-chess`; omit
`--quick` for the full run):

```sh
python tools/differential.py build/nesolagus_dump --quick
```

## Packaging

`tools/package_release.py` (dev-only, Python 3.7+ stdlib only) builds a
deterministic archive from a compiled binary plus `LICENSE`, `README.md`,
`docs/DESIGN.md`, and `docs/HUMANLIKENESS.md`, writes a `.sha256` file, and
verifies the extracted archive and smoke-tests the binary. The release version
is read from `src/version.hpp`; the packaged binary's `--version` and UCI
`id name` must match it.

```sh
python tools/package_release.py --binary build/nesolagus --platform linux-x64 --out-dir dist
python tools/package_release.py --binary build/Release/nesolagus.exe --platform win64 --out-dir dist
```

`linux-x64` produces `nesolagus-v<version>-linux-x64.tar.gz`; `win64` produces
`nesolagus-v<version>-win64.zip`. Repeated runs with identical inputs and docs
produce the same archive hash; `--no-verify` skips extraction/smoke checks.

## Known Limitations

- **Calibration (v1.0.0 evidence):** strength was measured against
  limited-strength Stockfish and dev-only anchors, not calibrated FIDE ratings.
  At `1+0`, level ordering was not fully monotonic and high levels hit the
  zero-budget fallback path often; sample sizes were small. Held-out human-move
  agreement was below the Stockfish reference at every level, blunder rate
  matched the cohort only at L4–L6 overall, and endgame/clock-pressure evidence
  was small or untested. Full results and caveats:
  [docs/HUMANLIKENESS.md](docs/HUMANLIKENESS.md).
- **Clock evidence (Phase 2):** the adaptive allocator's local 560-game `1+0`
  round-robin had 0 time losses/anomalies, 15/56,977 fallbacks (0.026%, at most
  6 in a level), worst own-clock margin 247 ms, and rising latency across
  complexity buckets; local `3+2`/`5+3` increment ladders also ran clean (see
  [docs/VERIFICATION.md](docs/VERIFICATION.md)). These are single-machine
  results, and strength/human-likeness have not been re-measured since v1.0.0.
- **Root scoring cost:** exact open-window root scoring costs ~6× the nodes/time
  of PVS root bounds at startpos depth 6, deliberately, to keep candidate
  diagnostics exact.
- **Determinism scope:** `Seed` gives deterministic replay for fixed
  depth/nodes, not wall-clock games.
- **Robustness evidence:** fuzz/soak results are single-machine samples and not
  a proof of exhaustive robustness.

## Documentation and License

- [docs/DESIGN.md](docs/DESIGN.md) — architecture, rules, search/eval, selection, time, UCI, tests
- [docs/HUMANLIKENESS.md](docs/HUMANLIKENESS.md) — frozen v1.0.0 calibration report
- [docs/VERIFICATION.md](docs/VERIFICATION.md) — recorded local/CI verification and release artifacts
- [docs/CHANGELOG.md](docs/CHANGELOG.md) — release notes
- [PLAN.md](PLAN.md) — post-v1.0.0 improvement plan

MIT — see [LICENSE](LICENSE). Copyright (c) 2026 Nesolagus developers.
