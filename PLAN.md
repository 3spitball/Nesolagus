# Nesolagus — Post-v1.0.0 Improvement Plan

> **Status:** draft for planning. This supersedes the original v1 plan, which is
> preserved in git history (tag `v1.0.0`, commit `9294130`). This document is a
> roadmap; it does not itself change engine behavior.
>
> **Progress (2026-12-24):** Phases 0–1 shipped as `v1.0.1`. Phase 2
> (adaptive time management) is implemented on `main` and locally verified
> (unreleased; evidence in `docs/VERIFICATION.md`). Phases 3–5 remain.

## 1. Purpose and Constraints

Nesolagus v1.0.0 is released: the original plan's Phases 0–5 are complete, the
v1 presets are frozen, and `docs/HUMANLIKENESS.md` documents measured strength,
style, clock behavior, and held-out human-move results — including the metrics
that missed their targets. This plan starts from that evidence, not from a
clean slate.

The goal is a more trustworthy engine and project, not more features:

1. Land the in-flight correctness/tooling work and make versioning, docs, and
   releases honest.
2. Fix the `1+0` clock-budget collapse without giving up the zero-time-loss
   guarantee.
3. Upgrade the measurement gaps, then improve the two weak behavioral areas:
   strength ordering across levels and human-move distribution/blunder matching.
4. Harden protocol testing, CI, and reproducibility so every claim can be
   re-checked.

### 1.1 Invariants (must keep)

- C++17, CMake ≥ 3.20, MIT license, zero runtime dependencies, single native
  binary.
- Size/memory/speed budgets: binary ≤ 2 MB stripped, typical RSS ≤ 32 MB at the
  default 16 MB hash, ≥ 200k nps on the reference desktop, startup < 50 ms.
- Single-threaded engine. UCI commands and option names/ranges remain
  compatible (additive options only if truly needed).
- Exactly one legal `bestmove` per `go`; never crash on malformed input; never
  lose on time.
- Deterministic replay for fixed depth/nodes with a fixed seed (wall-clock
  games excepted).
- Human behavior stays mechanism-driven: no uniform-random-legal fallback (the
  only fallback is a legal root move from search); mistakes come from the
  temptation/selection model; search and evaluation stay handcrafted and
  explainable.
- Human datasets: CC0/license-checked, offline only, never committed or
  shipped; raw outputs stay outside the repository.

### 1.2 Non-goals (unchanged from v1)

No NNUE or learned evaluation, no tablebases, no pondering, no multi-threading,
no Chess960, no GUI/online bot/cloud, no external runtime data, no additional
style profiles for now, no PTN/web/WASM scope, and no chasing top-engine Elo.
Level and style outputs are working rating targets and behavioral labels, not
calibrated FIDE ratings.

---

## 2. Baseline Snapshot: What v1.0.0 Actually Demonstrates

### 2.1 Strengths to preserve

- **Correctness and legality:** perft suite passes (including startpos depth 6 =
  119,060,324 and Kiwipete depth 5 = 193,690,690 in deep checks);
  differential comparison with `python-chess` matched 798 positions + 8 perft
  cases in quick CTest and 5,589 positions + 14 perft cases in full runs;
  randomized make/unmake + hash invariants pass.
- **Robustness:** 46 malformed-input fuzz processes (40 Release, 6 ASan+UBSan)
  with 0 sanitizer findings; 1,000 fixed-limit self-play games with 0
  anomalies/probability issues; 1,376 clean `1+0` games plus 64 increment games
  and 200 clocked soak games with 0 time losses; minimum own-clock margins
  212 ms at `1+0`, 726 ms at `3+2`, 959 ms at `5+3`, 240 ms in the soak.
- **Footprint and speed:** local release binary 243,712 bytes (CI binaries
  161–215 KB); ~20.4 MB working set after handshake, ~21.4 MB after a depth-6
  search; startup + UCI handshake median 11 ms; search benchmarks 2.05–2.56M
  nps; perft 22–25M nps.
- **Working behavioral mechanisms:** style bias is active (Balanced zero; Solid
  mean |bias| 2.38 cp; Aggressive 6.43 cp; deterministic probe confirmed);
  book replies are instant/weighted (56 lines, 332 positions); opening variety
  is real (34 opening names / 56 ECO codes across the 560-game round-robin;
  first moves `e4` 238, `d4` 155, `Nf3` 77, `c4` 61).
- **Release engineering:** deterministic packaging with `.sha256` checks,
  four-job CI matrix (Linux GCC, Linux Clang, Windows MSVC, Linux ASan+UBSan),
  public repo, annotated tag, published v1.0.0 release with verified archives.

### 2.2 Weaknesses and evidence gaps

Status terms follow `docs/HUMANLIKENESS.md`: PASS / WEAK / FAIL / UNVERIFIED.

| Area | Baseline evidence (Phase 4–5, frozen v1 presets) | Status |
| --- | --- | --- |
| Strength ordering | Not monotonic at any time control. `1+0` matrix vs SF1320: L3 25.0% > L4 10.4%; L6 18.8% below L5 20.8% and L3. `1+0` 560-game round-robin: L3 beat L4 11.5–8.5; **L5 beat L8 13.5–6.5**; L7/L8 tied 10–10 (66.4% vs 66.1%); MLE hit its iteration cap. `3+2`/`5+3` ladders (4 games/level) also non-monotonic: L4 < L3 at `3+2`; L5 below L3/L4/L6/L7/L8 at `5+3`. Robustly only: L1/L2 weakest, L6–L8 stronger than L1/L2. | **FAIL** |
| `1+0` clock budget | The fixed 200 ms safety margin plus `MoveOverhead` eliminates time losses but drains high levels to zero spendable time: zero-budget fallbacks rise from 37 (L1) to 1,021 (L8); 4,857 / 64,551 decisions (7.5%) overall, 0.6% at L1 → ~13.0% at L8. `3+2`/`5+3` had 0 fallbacks. | **WEAK** |
| Human move agreement | Held-out 400 CC0 Lichess positions (1400–1800) × 8 levels, `OwnBook=false`, `go movetime 200`, SF19 depth-10 reference: top-1 14.8–28.2% vs reference 35.8%; positive-only top-3 25.8–47.0% (full-list top-3 inflated 6–8 pp by zero-probability slots); exact chosen match 14.2–27.8%; L2 chosen 14.2% is below L1 16.8%. | **FAIL** |
| Decision-distribution calibration | Human move has probability 0 in 38.0–50.2% of level-positions (1,448 / 3,200 = 45.25%); floor NLL 4.340 (L1) → 4.430 (L2 dip) → 3.360 (L8); finite NLL 2.220 → 1.190; mean rank 9.94 → 5.89 (median 7.0 → 3.0); 70–139 / 400 human moves rank 11th or lower. | **WEAK** |
| Blunder profile | Against the 1400–1800 cohort (13.2% human blunder rate): overall match only at L4 14.2% (+1.0 pp), L5 12.8% (−0.5 pp), L6 11.8% (−1.5 pp). L1–L3 over-blunder +17.0/+12.0/+8.0 pp; L7–L8 under-blunder −4.5/−8.0 pp. Opening blunder rate at L4–L6 is 14.1–16.3% vs human 7.6%. | **PARTIAL** |
| Benchmark coverage | Endgame n=6 (0/6 blunders for all); complexity extremes n=1–7 per level; clock-pressure blunder response untested (fixed `movetime`); only 1400–1600 and 1600–1800 bands sampled while levels target ~800–1900. | **GAP** |
| Fixed-movetime saturation | `go movetime 200` (`MoveOverhead=30`) pins L5–L8 at ~170 ms, mean depth 4.0–4.2 and 148k–179k nodes; cannot separate high-level search. Latency-by-complexity is flat at L5–L8 under this protocol although it rises across buckets at `3+2`/`5+3` and at L1–L4. | **GAP** |
| Style strength | 24 games/style vs SF1320: Balanced 18.8%, Aggressive 31.2%, Solid 35.4%; 60-game style RR; all 95% CIs overlap widely (±142–176 Elo). Aggressive logged 133 fallbacks vs Balanced 125 vs Solid 58 (not tuned). Bias mechanism itself is verified. | **UNRESOLVED** |
| Selection support | Positive probability exists only for the shortlist/temptation pool; the softmax is over a restricted support; noise/temperature/mistake values are preset constants, not fitted to human rank data. | **WEAK** |
| Search, eval, book | Exact open-window root scoring costs ~6× nodes/time of PVS root at startpos depth 6 (430,903 nodes / 168 ms vs 69,133 / 26 ms). Null-move/LMR/aspiration are not implemented (deliberate); book is 56 lines / 332 positions; endgame eval is not stressed by benchmark data. | **TRADE-OFF** |
| Tooling/reproducibility | Harness and metrics exist, but the hardening changes are uncommitted; MLE does not converge; the 200 ms protocol saturates; no committed regression for malformed-input fuzzing; differential can be skipped when `python-chess` is absent. | **GAP** |
| Version/docs/release hygiene | Engine `id name` and `--version` report `Nesolagus 0.1.0` (`src/presets.hpp` frozen) while tag/package/README say v1.0.0; CI hardcodes `--version 1.0.0`; packager does not check the engine version equals the package version; README is 644 lines of mixed guide + history; Phase 4 report records 8/8 tests while the current tree has 9 targets. | **GAP** |

### 2.3 Uncommitted work in progress (must land first)

Branch `main` is at `976760e` with 18 modified files and two untracked files
(`src/text.hpp`, `tests/test_tools.py`). The diff contains:

- **Engine correctness/refactor:** FEN parsing now rejects positions where the
  side not to move is in check (`board.cpp`); shared early-exit
  `has_any_legal_move` in movegen replaces the duplicate `Searcher` helper;
  qsearch stalemate overrides the stand-pat cutoff
  (`qsearch_stalemate_overrides_stand_pat_cutoff`); movegen emitter refactor;
  shared ASCII text helpers in `src/text.hpp` used by UCI, book, and search.
- **Tooling/tests:** binary/spec fingerprints in match and human-eval metadata;
  per-binary resume checks; PGN move numbering derived from FEN; paired
  blunder-delta statistics; shared complexity bucketing; Stockfish cache schema
  2; clocked self-play flag rejection; probability-issue counting; 10 new
  Python unit tests (`tool_unit_tests`) registered in CMake; docs partially
  updated (README now says 9/9 tests, search 22, etc.).
- **Local verification on the working tree:** built in a temporary directory
  outside the repo with LLVM-MinGW `clang++` 23.1.6 + Ninja; CTest 9/9 passed
  in 7.35 s (`test_board`, `perft`, `test_search`, `test_select`, `test_book`,
  `test_uci`, `uci_handshake`, `tool_unit_tests`, `differential` with Python
  3.7.9 / `python-chess` 1.10.0), 0 failures. No preset, selection, or
  time-management parameter changed.

### 2.4 Test inventory (after Phase 0)

- CTest targets (9): `test_board` (18 cases), `perft`, `test_search` (22),
  `test_select` (12), `test_book` (4), `test_uci` (21), `uci_handshake`
  (Python stdlib subprocess client), `tool_unit_tests` (10 Python cases),
  `differential` (`python-chess`; exit 77 skip when unavailable).
- 77 C++ unit cases + 10 Python tool cases; CI runs the same suite on four
  jobs (Linux GCC/Clang Release, Windows MSVC Release, Linux ASan+UBSan).
  (Phase 2 later raised the C++ suite to 86 cases; see
  [docs/VERIFICATION.md](docs/VERIFICATION.md).)

---

## 3. Versioning, Freezing, and Evidence Rules

### 3.1 Single version source and release scheme

- **One version source of truth.** Move `kEngineVersion` out of
  `src/presets.hpp` into `src/version.hpp` or a CMake-generated header. UCI
  `id name`, `--version`, package labels, CI workflow, and tests must all
  derive from or verify that one value. The preset table itself must not
  change in the process (guard it with a test).
- **Patch release (proposed `v1.0.1`, after Phases 0–1):** correctness,
  robustness, docs, tooling, and identity fixes only. No preset, selection,
  book, or time-budget tuning. Behavior-changing correctness fixes are listed
  explicitly in the changelog.
- **Behavior release (proposed `v2.0.0`, after Phases 2–5):** time management,
  selection, presets, book, eval/search changes, and a new calibration report.
  UCI options and commands remain compatible; the major label signals a new
  behavioral generation and new frozen evidence.
- **Freeze hashes are release-scoped.** The Phase 4 hashes prove what produced
  the v1.0.0 measurements; they are preserved at tag `v1.0.0`. Later edits
  (such as moving the version constant) are allowed but must be noted in the
  changelog, and the old report's numbers are never rewritten.
- **Release manifest per release:** git commit, binary SHA-256, hashes of
  preset/selection/time/book/eval sources, calibration report edition, and the
  exact configs/seeds/commands used for each headline result.

### 3.2 Dev vs held-out protocol

- Tuning happens only on a **dev split** (new extractions and the legacy
  benchmark once explicitly reassigned). A **held-out split** is opened only
  after the candidate engine, presets, and gate thresholds are frozen.
- The held-out run happens once per release candidate. All metrics are
  reported, including misses, negative results, and CIs; no tuning after
  seeing held-out data.
- If a held-out gate fails, either ship with honest disclosure and defer the
  gate, or fix and validate on a **new** held-out split — the old held-out
  split then becomes dev data and this is recorded.
- Pre-register gates and sample sizes before opening the held-out split.
  Keep the same status vocabulary (PASS / WEAK / FAIL / UNVERIFIED).

---

## 4. Goals and Proposed v2 Gates

These are proposed gates; Phase 3 finalizes and commits them before any Phase 4
tuning. A gate passes only with the stated protocol, CIs, and zero
anomalies/probability issues.

| Area | v1.0.0 baseline | Proposed v2 gate |
| --- | --- | --- |
| Level ordering (`1+0`) | Non-monotonic; only L1/L2 weakest and L6–L8 > L1/L2 robust. | Full 8-level round-robin with ≥ 80 games/pairing (≥ 2,240 games): converged MLE, strictly increasing point ratings, and every adjacent pair's higher level scores ≥ 50%; 0 anomalies/time losses. Increment ladders (≥ 16 games/level at `3+2` and `5+3`) agree in direction; report CIs. |
| Anchor calibration | SF `UCI_Elo` anchors poorly spaced (SF1320−SF1600 ≈ −417 Elo; SF1600−SF2000 ≈ −255 Elo at these samples). | Anchors span the 800–2000 working range with measured spacing; level Elo vs anchors reported with CIs; L6 default stays a ~1500–1600 working target (not FIDE Elo). |
| `1+0` time management | 0 time losses, but zero-budget fallbacks 0.6%→13.0% by level (7.5% overall); fixed 200 ms margin. | 0 time losses/anomalies in ≥ 1,000 clocked games; minimum own-clock margin ≥ 100 ms; zero-budget fallbacks ≤ 2% of decisions at every level at `1+0`; 0 fallbacks in increment ladders. |
| Timing by complexity | Rises across buckets at `3+2`/`5+3` and L1–L4; flat/saturated at L5–L8 under fixed 200 ms; top bucket under-sampled. | Mean latency rises across complexity buckets (n ≥ 20 per reported bucket) at `1+0` and increment TCs; benchmark protocols no longer infer high-level depth from the saturated 200 ms run. |
| Move agreement | Top-1 14.8–28.2% (ref 35.8%); positive top-3 25.8–47.0%; chosen 14.2–27.8%; L2 < L1 on chosen. | Top-1, positive-only top-3, and chosen match strictly increase with level on held-out; L8 top-1 ≥ 32% (legacy 1400–1800 subset; reference 35.8%) and positive top-3 ≥ 50%; fix the L2 dip. |
| Decision distribution | Zero-prob human move 38.0–50.2% (1,448/3,200); floor NLL 4.34–4.43; rank 11+ 70–139/400. | Zero-probability human move ≤ 15% at every level (L8 ≤ 10% stretch); floor NLL strictly decreases L1→L8 (L8 ≤ 3.10); finite NLL decreases; rank 11+ ≤ 50/400 at L8; report full rank distribution. |
| Blunder profile | Matches cohort only at L4–L6; L1–L3 +8…+17 pp; L7–L8 −4.5/−8.0 pp; opening mismatch at L4–L6; endgame n=6. | Against the band-matched human cohort: paired delta point estimate within ±3 pp for every level (and the legacy L4–L6 subset); paired 95% CIs reported; complexity buckets show increasing blunder rate for L1–L6 without inversions. Every reported phase/bucket cell has n ≥ 20 or is merged/suppressed. |
| Benchmark coverage & pressure | Endgame n=6; extreme buckets n=1–7; clock-pressure blunder response untested. | ≥ 100 endgame positions per split; every reported complexity bucket n ≥ 20; clock-pressure subset exists (from PGN clock data and/or constrained clock) and engine blunder rate there is ≥ 2 pp higher than relaxed subset (95% CI > 0). |
| Style | 18.8%/31.2%/35.4% vs SF1320 with overlapping CIs; Aggressive fallback count high. | Style signatures (aggression/solidity metrics) differ across styles with CIs excluding 0 over ≥ 60 games/style; style-vs-style Elo point spread ≤ 100 Elo (CIs reported); Aggressive fallback rate comparable to Balanced after the time redesign. |
| Search / eval / book | Exact root ~6× PVS-root nodes/time; handcrafted eval; book 56 lines/332 positions. | Exact root candidate diagnostics preserved; either ≥ 25% node/time reduction on documented search benchmarks or keep the 6× cost with rationale; book 80–120 validated lines / ≥ 500 positions; variety maintained (≥ 30 openings, no first move > 50% in the main RR). |
| Tests & CI | 9 CTest targets (77 C++ + 10 Python cases); fuzz ad hoc. | All targets plus new allocator/eval/book/metric tests green in Release, Debug, ASan+UBSan locally and all four CI jobs; committed deterministic malformed-input fuzz smoke target in CTest + large fuzz run with 0 findings; version/packaging consistency test. |
| Docs & identity | Engine reports 0.1.0 vs release v1.0.0; README 644 lines; CI hardcodes version. | One version definition; `--version` == `id name` == package label == tag; README ≤ 250 lines; historical logs in `docs/VERIFICATION.md`; versioned current calibration report; DESIGN reflects current behavior. |
| Footprint budgets | 161–244 KB binaries; 20–21 MB RSS; ~2.0–2.6M nps; 11 ms startup. | Preserve: binary ≤ 2 MB, RSS ≤ 32 MB at default hash, ≥ 200k nps, startup < 50 ms, no runtime dependencies. |

---

## 5. Phases

Effort assumes one developer with match runs in the background. Total is
roughly **5–8 focused weeks**: `1+0` matches are cheap (560 games ≈ 4 minutes in
Phase 4), while increment-TC calibration is the main compute cost (hours).

### Phase 0 — Land the in-flight work (≈ 0.5–1 day)

**Objective:** get the tree back to a reviewed, committed, CI-green baseline.

- Review the 18 modified + 2 new files; confirm the only behavior corrections
  are the FEN "side not to move in check" rejection and qsearch stalemate
  handling, with the rest semantics-preserving refactors/tooling fixes.
- Run Release, Debug, and ASan+UBSan CTest including `python-chess`
  differential; push and confirm all four CI jobs.
- Commit in coherent slices (engine correctness + tests; tooling + tests;
  docs), without mixing any tuning.
- Reconcile docs with the WIP: 9 CTest targets, 77 C++ + 10 Python cases, while
  leaving every Phase 4 measurement unchanged.

**Exit:** clean working tree; 9/9 pass on Release, Debug, ASan+UBSan and all
CI jobs; README/DESIGN/HUMANLIKENESS agree on test counts and WIP outcomes; no
preset, selection, or time-budget parameter changed.

### Phase 1 — Version identity, docs, CI, and patch release `v1.0.1` (≈ 1–2 days)

**Objective:** make versioning and documentation honest before any behavioral
work.

- **Version:** extract the version constant into a single source (new
  `src/version.hpp` or CMake-generated header); update UCI/main; add a test
  asserting the version source matches `--version` and `id name`; guard the
  unchanged preset table in `test_select`.
- **Packaging/CI:** `tools/package_release.py` verifies the binary reports the
  same version as `--version`; CI reads the version source instead of the
  hardcoded `1.0.0`; a tag-triggered run asserts `vX.Y.Z` matches the tag.
- **Docs split:** README becomes a concise guide (purpose, build, usage,
  options/levels, tests, limitations, license, links) targeting ≤ 250 lines.
  Move "Recorded Local Verification", CI run tables, artifact hashes, and
  historical soak logs to `docs/VERIFICATION.md`; add `docs/CHANGELOG.md`
  (backfill v1.0.0, then v1.0.1). Keep `docs/DESIGN.md` architecture/current
  behavior; replace historical phase logs with a link to `VERIFICATION.md`.
  Mark `docs/HUMANLIKENESS.md` as the v1.0.0 report.
- **Release:** cut the recommended patch release `v1.0.1` so the public
  artifact stops reporting `0.1.0`; verify archives and release notes.

**Exit:** one version definition; dry-run package reports `Nesolagus 1.0.1` and
`nesolagus-v1.0.1-...` archives; README ≤ 250 lines with history preserved in
`VERIFICATION.md`; no hardcoded version outside the single source; tests and CI
green.

### Phase 2 — Time-management redesign (≈ 3–5 days) — implemented (unreleased)

**Objective:** keep the zero-time-loss guarantee without the `1+0` zero-budget
collapse.

The v1 allocator subtracts a flat 200 ms safety margin on top of
`MoveOverhead`, caps a move at 80% of spendable time (50% when spendable ≤
400 ms), and answers synchronously with a zero-node-budget search when nothing
is spendable. That is safe but cliff-edged: high levels reach zero spendable
time and fall back to trivial replies (0.6%→13.0% by level at `1+0`), which
likely drives the observed level-ordering problems.

- **Replace the flat reserve with an adaptive budget** in `src/time.cpp`:
  reserve derived from remaining time, increment, `movestogo`, `MoveOverhead`,
  and an empirically justified worst-case response latency; smooth the
  80%/50% threshold; keep a small absolute floor so tiny clocks stay safe.
- **Keep the emergency path** (synchronous zero-budget reply and hard stop)
  only for genuinely impossible clocks, not as the routine high-level path;
  consider a safe minimal emergency budget if testing shows it preserves
  safety.
- **Keep fixed-limit behavior untouched.** Update `src/time.hpp`,
  `src/uci.cpp`, `docs/DESIGN.md` formulas, and the pressure mapping if it
  changes.
- **Tests:** extend `test_select`/`test_time` coverage with simulated clock
  sequences (`1+0`, `3+2`, `5+3`, `movestogo` 1..N, tiny/negative/oversized
  values, NaN/inf, injected response latency) asserting budgets never exceed
  the spendable reserve and that fallback is not hit in ordinary sequences.

**Exit (measured on current tooling):** fallback rate ≤ 2% of decisions at
every level in a `1+0` round-robin; 0 time losses/anomalies in a clocked
matrix (≥ 400 games at `1+0` now, ≥ 1,000 including increment TCs in Phase 5);
minimum own-clock margin ≥ 100 ms; latency-by-complexity rises across buckets
with n ≥ 20; all unit tests pass. This is a behavior change; strength and
human-likeness are re-measured in Phases 4–5.

**Local outcome (2026-12-24):** the exit gates passed on local `v2g` evidence:
0 time losses/anomalies across 560 `1+0` games and two 56-game increment
ladders (`3+2`, `5+3`); 0 fallbacks in the increment ladders; 15/56,977
(0.026%, worst level 0.091%) fallbacks at `1+0` versus the 7.53% baseline;
minimum own-clock margins 247 ms (`1+0`), 742 ms (`3+2`), 997 ms (`5+3`);
mean latency rising across all five complexity buckets with n ≥ 59 per bucket;
86 C++ + 13 Python cases passing. Details are in
[docs/VERIFICATION.md](docs/VERIFICATION.md). Strength/human-likeness remain
deferred to Phases 4–5.

### Phase 3 — Measurement infrastructure and protocol hardening (≈ 2–4 days)

**Objective:** build the trustworthy ruler before tuning anything.

- **Human benchmark expansion:** extract dev and held-out sets from separate
  CC0 Lichess months (source SHA-256, commands, seeds recorded; data stays
  outside the repo). Cover rating bands ~800–1000, 1000–1200, 1200–1400,
  1400–1600, 1600–1800, 1800–2000 with ≥ 200 positions/band in holdout
  (≥ 150/band dev), oversampling endgames to ≥ 100 per split and recording
  clock data from PGN `%clk` where present for a pressure subset. Keep the
  original 400 positions as a locked legacy comparability subset. Pre-register
  the level-to-band mapping (e.g., L1/L2 → 800–1000, L3 → 1000–1200,
  L4 → 1200–1400, L5/L6 → 1400–1600, L7 → 1600–1800, L8 → 1800–2000, adjusted
  after v2 presets are chosen).
- **Metrics and protocols:** per-band human/SF reference (top-1, blunder rate,
  mean loss), positive-only top-3 as primary, zero-probability rate, floor and
  finite NLL, rank distribution, paired blunder deltas, phase/complexity with
  minimum cell size, clock-pressure comparison. Run the legacy `movetime 200`
  protocol for continuity plus a longer `movetime` (500–1000 ms) and/or a
  level-cap fixed-depth protocol to separate L5–L8.
- **Strength methodology:** make the round-robin MLE converge (proper
  optimizer/iterations; report convergence, standard errors, log-likelihood);
  add anchors across the working range and measure anchor spacing; scale the
  `1+0` round-robin to ≥ 80 games/pairing and define increment-TC ladders
  (≥ 16 games/level at `3+2` and `5+3`).
- **Protocol hardening:** commit a deterministic seeded malformed-input
  fuzzer (stdlib Python) with a quick CTest smoke target and a larger ASan run;
  add regressions for CRLF input, oversized tokens/lines, malformed
  `position`/`setoption`/`go`, and stop/quit edge cases (keep byte `0x1A` out
  of Windows CRT text-mode stdin).
- **CI:** keep CI fast (no `cutechess` in CI); add the version-consistency
  check and fuzz smoke target; keep package verification in the tag workflow.

**Exit:** dev/holdout data extracted and fingerprinted outside the repo with
provenance recorded; tools and new metric code pass unit tests; MLE converges
on a smoke round-robin; the per-band/pressure benchmark reports end-to-end;
fuzz smoke is part of CTest; gates in Section 4 are finalized and committed
(`docs/CALIBRATION_PLAN.md`) with the holdout sealed.

### Phase 4 — Behavioral improvement on the dev split (≈ 8–12 days)

**Objective:** meet the dev-split versions of the Section 4 gates without
touching the holdout.

1. **Selection support and calibration** (`src/select.*`, `presets.hpp`):
   - Broaden positive-probability support beyond the shortlist/temptation pool
     to a calibrated candidate set (level-dependent score/rank window and/or
     small rank-based tail prior) so plausible human moves are not zeroed.
     Still no uniform-random-legal fallback; forced moves, mate locks, and book
     behavior stay as-is.
   - Re-fit temperature, noise, shortlist margin, mistake probability and
     severity per level against the dev human data (top-k, rank distribution,
     NLL, zero-probability rate) while checking strength; fix the L2 dip.
   - Consider rank-based noise or Gumbel/RNG alternatives that keep one shared
     code path; levels differ only by preset parameters.
2. **Blunder model and phases:** tune the mistake channel per matched band;
   add phase- or complexity-dependent scaling only where dev data supports it
   (e.g., the L4–L6 opening mismatch); verify the complexity trend and the
   clock-pressure response.
3. **Style:** define aggression/solidity signature metrics; retune bias
   magnitudes only if the style Elo spread or fallback asymmetry exceeds the
   gate; re-run the fixed-seed mechanism probe.
4. **Eval, search, book:**
   - Eval: add/fix only measured, explainable terms (e.g., endgame king/passed
     pawns, pawn structure or king safety) with unit tests and breakdown
     coverage.
   - Search: reduce node cost without losing exact root candidate diagnostics
     (move ordering, TT/qsearch efficiency, incremental eval); evaluate
     null-move/LMR/aspiration only if needed for strength/time and explicitly
     check they do not break the human-likeness profile; keeping them off is a
     valid outcome.
   - Book: expand `data/book.txt` to 80–120 hand-curated weighted lines (≥ 500
     positions) covering common club systems; validate legality, weights,
     transpositions, and first-move balance.
5. **Discipline:** every candidate build runs unit/CTest, dev human metrics,
   and a quick strength check; record changes in a tuning log. Tuning on dev
   data only.

**Exit:** dev-split targets from Section 4 met (or a documented near-miss
accepted before freeze); tests green; book size/variety met; no held-out data
inspected.

### Phase 5 — Freeze, held-out validation, soak, release `v2.0.0` (≈ 3–5 days + run time)

**Objective:** validate the frozen candidate on unseen data and ship with
honest evidence.

- **Freeze:** stop tuning. Record a manifest: commit, binary SHA-256, source
  hashes (presets, select, search, time, book, eval), gate definitions, seeds,
  protocols.
- **Held-out validation:** full strength round-robin at `1+0` (≥ 80
  games/pairing, ≥ 2,240 games; roughly 15–20 min at v1 throughput) plus
  `3+2`/`5+3` ladders (≥ 16 games/level each); human evaluation on the
  held-out split across all bands and protocols; clocked soak ≥ 1,000 games
  across levels/styles/TCs and fixed-limit soak ≥ 500 games; large fuzz run;
  Release/Debug/ASan+UBSan CTest; CI all four jobs; footprint/speed benchmarks.
- **Evaluate:** apply pre-registered gates; write the v2 report with every
  result including FAIL/WEAK/UNVERIFIED and CIs. Preserve the v1.0.0 report
  (archive as `docs/reports/HUMANLIKENESS-v1.0.0.md` or equivalent) and make
  `docs/HUMANLIKENESS.md` the current report; update `DESIGN.md`,
  `VERIFICATION.md`, `CHANGELOG.md`, README, and package doc lists.
- **Failure rule:** do not tune on held-out results. Either ship with the miss
  disclosed and deferred, or return to Phase 4 and validate on a fresh holdout
  (documenting the old one as dev).
- **Release:** bump to `2.0.0`, package/verify, push tag, confirm tag-triggered
  CI artifacts, publish GitHub release notes with honest limitations.

**Exit:** held-out scorecard complete; definition of done met or explicitly
waived; release archives match their checksums and report `Nesolagus 2.0.0`.

---

## 6. Execution Order, Effort, and Compute

| Phase | Effort | Depends on | Main artifact |
| --- | --- | --- | --- |
| 0 — Land in-flight work | 0.5–1 day | — | Clean committed tree, 9/9 tests, green CI |
| 1 — Version/docs/CI + `v1.0.1` | 1–2 days | Phase 0 | Single version source, slim README, `VERIFICATION.md`, patch release |
| 2 — Time-management redesign | 3–5 days | Phase 0 | Adaptive reserve, tests, low-fallback clocked matrix |
| 3 — Measurement + protocol hardening | 2–4 days | Phase 0 (Phase 1 for CI) | Dev/holdout data, converged MLE, fuzz target, pre-registered gates |
| 4 — Behavioral work on dev split | 8–12 days | Phases 2–3 | Recalibrated selection/blunder/style, expanded book, dev metrics |
| 5 — Freeze, holdout, soak, `v2.0.0` | 3–5 days + runs | Phase 4 | Frozen manifest, v2 report, verified release |

Total: roughly **5–8 focused weeks** for one developer, with calibration
matches and human evaluations running in the background. `1+0` round-robins
are cheap (560 games ≈ 4 min in Phase 4; a 2,240-game RR ≈ 15–20 min);
increment-TC ladders are the expensive part (the 32-game `3+2` ladder took
about 24 minutes) and should stay small and pre-registered. Human evaluation
at 400 positions × 8 levels took ~6.5 minutes at `movetime 200`; an expanded
holdout will take tens of minutes per protocol.

**If time is limited:** the recommended minimum slice is Phase 0 → Phase 1 →
Phase 2, shipped as `v1.0.1` plus the clock redesign, then reassess before
committing to the calibration-heavy Phases 3–5. Phases 0–1 alone remove the
in-flight risk and the version/docs inconsistencies cheaply.

---

## 7. Risks and Mitigations

| Risk | Mitigation |
| --- | --- |
| Loosening the 200 ms reserve reintroduces time losses | Latency-injection unit tests, hard reserve floor, simulated tiny-clock sequences, clocked matrices at `1+0`/`3+2`/`5+3`, and the synchronous emergency path kept as a last resort. Any regression blocks the gate. |
| Tuning for human agreement weakens strength or breaks ordering | Gate both axes together; keep Level (strength) and Style (preferences) separate; run a quick strength check for every tuning candidate before freezing. |
| Overfitting or leaking held-out data | Dev/holdout separation by month/split; holdout opened once after freeze; all pre-registered gates committed in advance; report misses. |
| Benchmark saturation hides high-level differences | Multiple protocols (legacy 200 ms, longer movetime, fixed-depth level caps, clocked play); never infer L5–L8 search depth from the 200 ms run alone. |
| Human-likeness model becomes ad hoc noise | Keep support widening and noise/mistake changes inside the scored candidate model (no uniform random moves); log and test every parameter; preserve explainability. |
| Eval/search changes make high levels tactically superhuman | No tablebases/NNUE; cap presets; validate blunder profile at every level; treat null-move/LMR/aspiration as opt-in with evidence, not defaults. |
| Small samples and wide CIs misread as findings | Pre-register sample sizes; report CIs and raw pair scores; use converged MLE plus standard errors; require 95% CIs for style/ordering claims. |
| Calibration runs consume too much wall time | Keep `1+0` RRs as the statistical workhorse (fast); restrict increment ladders to pre-registered sizes; cache SF reference evaluations (schema 2) and reuse resumable outputs. |
| Version/freeze evidence gets confusing | Release-scoped freeze manifests; historical reports and `v1.0.0` tag stay authoritative for v1 evidence; changelog notes any edit to frozen files. |
| Scope creep or dependency growth | Explicit non-goals; stdlib-only dev tooling; no runtime dependencies; each phase has measurable exit criteria. |
| Windows/Linux differences and local toolchain gaps | CI matrix (Linux GCC/Clang, Windows MSVC, ASan+UBSan), commit fuzz smoke, deterministic archives; keep cross-platform tests in CTest. |
| Data licensing or accidental shipping | Only CC0/license-checked sources; record SHA-256/provenance in the report; keep raw games, positions, caches, and results outside the repository. |

---

## 8. Open Decisions (Recommended Defaults)

1. **Release shape:** recommend `v1.0.1` after Phases 0–1 (hardening, version
   identity, docs; no behavior tuning), then `v2.0.0` after Phases 2–5. If
   preferred, everything can ship as a single release, but the version/docs
   mismatch should still be fixed early.
2. **Human benchmark expansion:** recommend extracting additional CC0 Lichess
   months for 800–2000 bands and clock-pressure positions (multi-GB downloads
   kept outside the repo). If not acceptable, keep the legacy 400 positions
   and restrict gates to the 1400–1800 cohort, marking low/high-level matching
   as UNVERIFIED.
3. **Compute budget:** recommend accepting the ≥ 80 games/pairing `1+0`
   round-robin (≥ 2,240 games) and the increment ladders; if budget is tight,
   reduce increment ladders before reducing `1+0` statistical power.
4. **Blind human test:** recommend keeping it out of scope (offline metrics
   only, per the v1 decision); any informal club-player check would be
   directional evidence only and must not drive tuning.
5. **Time-safety vs `1+0` strength:** recommend treating zero time losses as
   non-negotiable and choosing the reserve floor from measured worst-case
   latency, accepting whatever `1+0` strength follows, then recovering strength
   through better time distribution and selection calibration.
6. **Version bump naming:** if the Phase 2–5 scope is trimmed enough that the
   preset/behavior change is small, `v1.1.0` is acceptable; default remains
   `v2.0.0` because presets, time behavior, selection, and the evidence report
   all change together.

---

## 9. Definition of Done for `v2.0.0`

- In-flight WIP reviewed, committed, and covered by tests; `v1.0.1` shipped
  with a single version source and trimmed docs.
- Time management passes the clock gates: 0 time losses/anomalies in ≥ 1,000
  clocked games, minimum margin ≥ 100 ms, fallback rate ≤ 2% per level at
  `1+0`, 0 fallbacks in increment ladders.
- Strength ordering passes on the held-out protocol: converged MLE with
  strictly ordered levels, adjacent pairs in the expected direction, increment
  ladders consistent, wide CIs and raw scores reported.
- Human-likeness report on held-out data covers all bands/phases/pressure:
  top-1/top-3/chosen move agreement improves monotonically with level and L8
  reaches the gate; zero-probability rate and NLL meet the gate; blunder
  profile is within ±3 pp of the matched cohort at every level with adequate
  endgame and complexity samples.
- Style signatures and strength spread meet the gate; book reaches 80–120
  validated lines / ≥ 500 positions with variety preserved.
- All tests and new regression/fuzz smoke tests pass in Release, Debug,
  ASan+UBSan and all four CI jobs; large fuzz run and ≥ 1,000-game soak clean.
- Footprint budgets hold (binary ≤ 2 MB, RSS ≤ 32 MB, ≥ 200k nps, startup <
  50 ms, no runtime dependencies).
- `docs/HUMANLIKENESS.md` is the current versioned report, v1.0.0 evidence is
  preserved, README ≤ 250 lines, `VERIFICATION.md`, `DESIGN.md`, and
  `CHANGELOG.md` are current.
- Tagged `v2.0.0` release builds through tag-triggered CI, archives with
  `.sha256` are verified, and the GitHub release notes state the measured wins
  and remaining limitations.
