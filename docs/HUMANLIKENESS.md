# Nesolagus Human-Likeness and Calibration Report — v1.0.0 (frozen)

> **Release-scoped v1.0.0 report.** This document preserves the calibration and
> validation evidence for Nesolagus **v1.0.0** (tag `v1.0.0`, commit `9294130`).
> The v1.0.0 binary reported `Nesolagus 0.1.0`; v1.0.1 fixes the version
> identity (now `1.0.1`) with no preset, selection, book, or time-management
> change. No measurement below was rewritten. Recorded verification and CI logs
> for v1.0.0 and later releases live in [VERIFICATION.md](VERIFICATION.md);
> release notes are in [CHANGELOG.md](CHANGELOG.md). At the v1.0.0 release the
> suite had 8 CTest targets; the current v1.0.1 tree has 9 targets, 78 C++
> unit cases, and 13 Python tool unit tests.

This report records the Phase 4 calibration and validation of Nesolagus
v0.1.0: frozen level/style presets, anchor and round-robin strength matches at
`1+0`, `3+2`, and `5+3`, style and clock-behavior checks, and a held-out
human-move benchmark from CC0 Lichess games. It documents methodology,
sample sizes, confidence intervals, and the metrics that are weak or failed.
Raw match outputs, the held-out position file, and the human benchmark source
PGN live outside the repository and are never shipped.

*Phase 4 results below are frozen and unchanged. Phase 5 hardening/release
status is recorded in the Section 9 scorecard, Section 10, and
`docs/VERIFICATION.md`.*

**Freeze date (local):** 2026-12-23. The preset parameters in `src/presets.hpp`
were frozen unchanged from Phase 3; the only post-Phase-3 behavioral change
was clock safety (`src/time.cpp`, `src/uci.cpp`) after scaled `1+0` testing
reproduced flagging with the Phase 3 reserve. The held-out position file was
extracted before the freeze hashes were recorded, but no engine evaluation
against it was run or inspected until after the freeze. No engine parameter
was tuned on held-out results.

## 1. Frozen Presets and Build

`Level` changes only preset parameters; the selection code path is identical
across levels. Styles add a style bias to every candidate's perceived score
(clamped to ±60 cp); `Balanced` adds no bias. See `docs/DESIGN.md` for the
selection formulas.

| Level | Target Elo (working) | Max depth (real limit) | Time factor | Shortlist margin (cp) | Temp (cp) | Noise SD (cp) | Mistake p | Severity (cp) |
| --- | --- | --- | --- | --- | --- | --- | --- | --- |
| 1 | ~800 | 2 | 0.45 | 180 | 140 | 90 | 0.300 | 300 |
| 2 | ~950 | 3 | 0.55 | 155 | 115 | 75 | 0.240 | 260 |
| 3 | ~1100 | 4 | 0.65 | 130 | 95 | 62 | 0.180 | 225 |
| 4 | ~1250 | 5 | 0.75 | 110 | 78 | 50 | 0.135 | 190 |
| 5 | ~1400 | 6 | 0.88 | 90 | 62 | 40 | 0.095 | 155 |
| 6 (default) | ~1550 | 8 | 1.00 | 72 | 48 | 30 | 0.065 | 125 |
| 7 | ~1700 | 10 | 1.12 | 58 | 36 | 22 | 0.040 | 95 |
| 8 | ~1900 | 12 | 1.25 | 45 | 26 | 15 | 0.022 | 70 |

Clock-mode budget after the Phase 4 safety fix:
`spendable = max(0, remaining - MoveOverhead - 200)`; a fixed 200 ms safety
margin is held on top of `MoveOverhead`. The single-move hard cap is 80% of
spendable time normally and 50% when spendable is at most 400 ms. When
spendable is zero, `go` replies synchronously on the main thread with a zero
budget (the search stop check fires after at most 64 nodes), avoiding worker
wake-up latency. `movetime` is unaffected by the clock-mode margin and scales
`movetime - MoveOverhead` by level/complexity.

Freeze hashes (SHA-256):

| File | SHA-256 |
| --- | --- |
| `src/presets.hpp` | `831D944D91A011E9F6D012ED44F281CD5202A80D539C40A70A26A31393A1677E` |
| `src/time.cpp` | `7A641794618EE96F1ABAE5E26C7F0498C95FB0C4682F5CE3B4B411A7E6AADA7B` |
| `src/time.hpp` | `8B6207BC1CD59C3E3FC6983661C8463F689BB7DB67F6E4758B89CFF56473B6EE` |
| `src/uci.cpp` | `A94BF3F02F0C7A6620A6305E897B6B2060FDCE717E90D2DA4DB0ECCAD68C9096` |
| `build/nesolagus.exe` | `F108DAF4004A95BAB1A79576C4FC120A0C0BCB2FE0E50650B9F8428CEAFE71CA` |

All hashes are SHA-256; source hashes were recorded before the final
calibration runs and did not change afterward. No git repository existed at
the Phase 4 freeze, so no commit hash was recorded; the release repository,
GitHub Actions CI verification, and annotated `v1.0.0` tag were added later
(Section 10).

## 2. Methodology

### 2.1 Environment and tooling

- **Machine:** Windows 11 development host, Intel Core i5-12400F (6 cores / 12
  threads), 32 GB RAM, with normal desktop background load. This is a shared
  development machine, not an isolated benchmark host; concurrency was kept
  modest to avoid inducing artificial timing pathologies.
- **Build:** Release LLVM-MinGW GCC, CMake + Ninja. MSVC and GitHub CI were not
  available locally during Phase 4 (no MSVC toolset; no git repository then);
  local verification is CTest only. This limitation applies to the whole
  Phase 4 report; Phase 5 additions, the local git setup, and the later GitHub
  Actions CI verification are noted in Section 10.
- **Match runner:** `tools/match.py` drives `cutechess-cli` 1.5.1 pairings and
  parses PGNs plus `-debug all` logs through `tools/neso_harness.py`. The
  harness collects game results, openings/ECOs/first moves, per-engine decision
  counts (book, mistakes, mate locks, fallbacks), decision probability
  validation, engine response latencies, own-clock margins, anomalies, and
  mean-field logistic ratings.
- **Engine options in matches:** `Style=Balanced`, `Hash=8`,
  `MoveOverhead=30`, `OwnBook=true`, `Seed=0` unless stated otherwise. Games
  are capped at `maxmoves 120`. Matches use even game counts; colors alternate
  between games.
- **Anchors:**
  - `Random`: `tools/anchor_engine.py --mode random --seed 7`, uniform random
    legal move selection (dev-only Python).
  - `Material`: `tools/anchor_engine.py --mode material --seed 7 --depth 2`, a
    depth-2 alpha-beta searcher using material only (dev-only Python).
  - `SF1320`, `SF1600`, `SF2000`: Stockfish 19 (`id name Stockfish 19`) with
    `UCI_LimitStrength=true`, `UCI_Elo=1320/1600/2000`, `Hash=8`, `Threads=1`.
    These labels are Stockfish's own limited-strength settings, not calibrated
    FIDE Elo. The anchor links below show they are imperfectly spaced: at 1+0
    SF1320 scored only 8.3% against SF1600, and SF1600 18.8% against SF2000.
- **Dev dependencies:** Python 3.7.9, `python-chess` 1.10.0, `zstandard` 0.21.0
  (extraction only). None of this is required to build or run the engine.

### 2.2 Metrics and confidence intervals

- **Score / Elo difference:** for a two-engine match, `p = score / games` and
  `Elo_diff = -400 * log10(1/p - 1)` from the perspective of engine A; 95% CI
  uses the outcome variance (`win=1, draw=0.5, loss=0`) and the delta method
  (`1.96 * slope * SE`). Extreme 0% or 100% scores have no finite Elo estimate
  and are reported as undetermined. Pairing Elo CIs are wide: at 24 games a
  35% score carries roughly ±140–180 Elo; treat small differences as noise.
- **Round-robin ratings:** mean-zero logistic maximum-likelihood ratings fit
  jointly to all pair points. In the round-robin runs the fit hit its iteration
  cap (`ratings_converged=false`), so individual ratings are indicative only;
  the raw score percentages and pair results are primary.
- **Own-clock margin:** the log timestamp difference between the engine's
  `bestmove` line and the preceding `go` line (integer milliseconds), compared
  with the engine's own remaining clock reported in that `go` line:
  `margin = own_clock_at_go - response_latency`. Positive means the engine
  answered before its clock reached zero; the harness does not add the
  opponent's think time back to the engine's clock between moves. Margins are
  available for Nesolagus only because the anchors do not emit debug logs.
- **Anomalies:** the harness scans logs for illegal moves, time losses/forfeits,
  disconnects, no response, stalls, crashes, and errors, and validates each
  decision's candidate probabilities and chosen move. "0 anomalies / 0
  probability issues" below means none were found.
- **Human-move metrics** (defined in Section 7): top-1/top-3 probability rank
  agreement with the human move, chosen-move exact match, negative
  log-likelihood (NLL) with probability floor `0.001`, blunder rate at
  `>= 200 cp` Stockfish depth-10 loss, and latency. Rate CIs are Wilson 95%
  intervals; mean CIs are normal-approximation 95% intervals; blunder losses
  are capped at 2000 cp for mean-loss reporting.

## 3. Strength Calibration at `1+0`

### 3.1 Level ladder vs anchors (`1+0`, 688 games in 44 tasks)

Each level played 24 games vs SF1320, 24 vs SF1600, 8 vs SF2000, 12 vs
Material, and 8 vs Random. All 44 tasks exited 0 with **0 anomalies and 0
probability issues**. Across the 608 level-vs-anchor games, Nesolagus moves logged by the harness
reached a maximum response latency of 102 ms and the minimum own-clock margin
was **221 ms** (available 238 ms, latency 17 ms).

| Level | SF1320 (24g) | SF1600 (24g) | SF2000 (8g) | Material (12g) | Random (8g) |
| --- | --- | --- | --- | --- | --- |
| 1 | 0.5/24, 2.1%, −668.8±347.7 | 0.5/24, 2.1%, −668.8±347.7 | 0/8, 0% | 12/12, 100% | 8/8, 100% |
| 2 | 0.5/24, 2.1%, −668.8±347.7 | 0.5/24, 2.1%, −668.8±347.7 | 0/8, 0% | 12/12, 100% | 8/8, 100% |
| 3 | 6.0/24, 25.0%, −190.8±154.6 | 0/24, 0% | 0/8, 0% | 12/12, 100% | 7.5/8, 93.8%, +470.4±363.2 |
| 4 | 2.5/24, 10.4%, −373.8±219.1 | 2.0/24, 8.3%, −416.6±256.9 | 0/8, 0% | 12/12, 100% | 8/8, 100% |
| 5 | 5.0/24, 20.8%, −231.9±163.4 | 1.0/24, 4.2%, −544.7±355.3 | 0/8, 0% | 12/12, 100% | 8/8, 100% |
| 6 | 4.5/24, 18.8%, −254.7±175.6 | 0/24, 0% | 0/8, 0% | 12/12, 100% | 8/8, 100% |
| 7 | 8.5/24, 35.4%, −104.4±137.9 | 0.5/24, 2.1%, −668.8±347.7 | 1/8, 12.5%, −338.0±389.1 | 12/12, 100% | 8/8, 100% |
| 8 | 11.5/24, 47.9%, −14.5±139.1 | 1.5/24, 6.2%, −470.4±266.0 | 1/8, 12.5%, −338.0±389.1 | 12/12, 100% | 8/8, 100% |

Score percentages are from the level's perspective; Elo difference is relative
to the named anchor, with 95% CI. Anchor-vs-anchor links at `1+0`:

| Match | Games | Result for first anchor | Elo diff ± 95% CI |
| --- | --- | --- | --- |
| Random vs Material | 20 | 8.0/20 (40.0%) | −70.4±65.1 |
| Material vs SF1320 | 20 | 0/20 (0%) | undetermined |
| SF1320 vs SF1600 | 24 | 2.0/24 (8.3%) | −416.6±219.1 |
| SF1600 vs SF2000 | 16 | 3.0/16 (18.8%) | −254.7±200.8 |

Observations:

- Every level beat the Material and Random anchors: all level-vs-Material games
  were won, and every Random game was won except one draw by L3 (7.5/8). Even
  L1 is therefore clearly above random/material play in these samples.
- L8 is the strongest level against SF1320 in this sample (47.9%, −14.5 Elo),
  followed by L7 (35.4%). L1 and L2 tie at 2.1%, while **L3 (25.0%) and L4
  (10.4%) are inverted**, and L6 (18.8%) sits below L5 (20.8%) and below L3.
- Against SF1600, all levels score at most 6.2% (L8 1.5/24) and the 95% CIs
  overlap heavily; these data do not resolve level ordering.
- No engine loss on time or anomaly occurred at `1+0`, including under the
  44-task matrix where up to six games ran concurrently in batches.

### 3.2 Eight-level round-robin (`1+0`, 560 games)

All 8 levels played a full round-robin, 20 games per pairing (28 pairings),
with 4 concurrent games. Total: **560 games, 0 anomalies, 0 probability
issues**, 34 distinct opening names / 56 ECO codes (243 s elapsed including
all pairings).

| Level | Score / 140 | Score % | MLE rating (not converged) | Fallbacks | Decisions |
| --- | --- | --- | --- | --- | --- |
| 1 | 22.0 | 15.7% | −263.8 | 37 | 6356 |
| 2 | 37.0 | 26.4% | −162.0 | 84 | 7706 |
| 3 | 65.0 | 46.4% | −10.7 | 432 | 8534 |
| 4 | 72.5 | 51.8% | +26.5 | 628 | 8663 |
| 5 | 86.0 | 61.4% | +93.6 | 857 | 8862 |
| 6 | 92.0 | 65.7% | +124.2 | 873 | 8424 |
| 7 | 93.0 | 66.4% | +129.4 | 925 | 8140 |
| 8 | 92.5 | 66.1% | +62.8 | 1021 | 7866 |

Total decisions 64,551: 5,582 book, 9,384 mistakes, 778 mate locks, 4,857
fallbacks, 0 probability issues. Latency median 5 ms, p90 32 ms, max 219 ms;
worst own-clock margin 212 ms (available 243 ms, latency 31 ms). First moves
across the 560 games: `e4`×238, `d4`×155, `Nf3`×77, `c4`×61, `g3`×9, `Nc3`×8,
`b3`×6, `f4`×6.

Key pair results (first-named score out of 20):

- L1 and L2 lost every pairing; L1's best was 7.5 vs L2 and its worst 0.5 vs
  L8. L2 beat only L1 (12.5–7.5).
- L3 beat L4 11.5–8.5, lost to L2 6–14 and to L5–L8 (8–12, 6–14, 3–17,
  6.5–13.5).
- L4 beat L1–L3, lost to L5 8.5–11.5, L6 9–11, L7 9–11, L8 6–14.
- **L5 beat L8 13.5–6.5 (+127.0±116.4 Elo)**, but lost to L6 7.5–12.5 and L7
  7.5–12.5.
- L6 beat L7 11.5–8.5 and lost to L8 9–11.
- L7 and L8 drew 10–10.

**Weak result (1+0 ordering):** L8 leads the SF1320 gauntlet but in the
round-robin is statistically level with L7 (66.1% vs 66.4%) and loses the
head-to-head to L5; the MLE also places L8 below L5, L6, and L7. In addition,
L3 beat L4 but lost every other pairing except L1, and L1/L2 are nearly
indistinguishable. The 95% Elo CIs for most pairings are ±100–180 Elo, so
much of this is small-sample noise, but the L5 > L8 result is a real
clock-pressure/systematic weakness candidate rather than a significant
strength separation. Fallback counts rise with level at `1+0` (37 at L1 to
1021 at L8), suggesting deeper/longer levels hit the zero-budget path more
often. This is examined at `3+2` and `5+3` in Section 4.

## 4. Strength Calibration at `3+2` and `5+3`

A level ladder against SF1320 was also run at `3+2` and `5+3` (4 games per
level at each TC; `Style=Balanced`, `Hash=8`, `MoveOverhead=30`,
`OwnBook=true`, `Seed=0`; two match workers with up to 4 games running
concurrently). These are small smoke ladders intended to detect
clock-dependent strength collapse, not precise rating measurements.

### 4.1 `3+2` ladder (32 games)

32 games (8 levels × 4), **0 anomalies, 0 probability issues, 0 fallbacks**;
about 24 minutes elapsed.

| Level | W/D/L | Score / 4 | Score % | Elo diff ± 95% CI |
| --- | --- | --- | --- | --- |
| 1 | 0/0/4 | 0.0 | 0.0% | undetermined |
| 2 | 0/0/4 | 0.0 | 0.0% | undetermined |
| 3 | 0/2/2 | 1.0 | 25.0% | −190.8±262.1 |
| 4 | 0/1/3 | 0.5 | 12.5% | −338.0±389.1 |
| 5 | 2/1/1 | 2.5 | 62.5% | +88.7±347.7 |
| 6 | 3/0/1 | 3.0 | 75.0% | +190.8±454.0 |
| 7 | 2/1/1 | 2.5 | 62.5% | +88.7±347.7 |
| 8 | 4/0/0 | 4.0 | 100.0% | undetermined (extreme score) |

Total from the levels' perspective: 11 wins, 5 draws, 16 losses (13.5/32,
42.2%). Decisions 1,781: 56 book, 199 mistakes, 33 mate locks, 0 fallbacks.
Nesolagus moves logged by the harness reached a maximum response latency of
5,088 ms (median 118 ms, p90 2,003 ms) and the minimum Nesolagus own-clock
margin was **726 ms** (available 2,731 ms, latency 2,005 ms, L7). SF1320's
minimum own-clock margin was 482 ms (per-match JSON worst including all engines:
482–569 ms). Terminations: 13 White mates, 14 Black mates, 4 maximal-length
draws, 1 threefold-repetition draw. Openings: 18 distinct names / 21 ECO codes;
first moves `d4`×9, `Nf3`×9, `e4`×8, `c4`×5, `b3`×1.

### 4.2 `5+3` ladder (32 games)

32 games (8 levels × 4), **0 anomalies, 0 probability issues, 0 fallbacks**.

| Level | W/D/L | Score / 4 | Score % | Elo diff ± 95% CI |
| --- | --- | --- | --- | --- |
| 1 | 0/0/4 | 0.0 | 0.0% | undetermined |
| 2 | 0/1/3 | 0.5 | 12.5% | −338.0±389.1 |
| 3 | 2/1/1 | 2.5 | 62.5% | +88.7±347.7 |
| 4 | 2/2/0 | 3.0 | 75.0% | +190.8±262.1 |
| 5 | 1/1/2 | 1.5 | 37.5% | −88.7±347.7 |
| 6 | 3/0/1 | 3.0 | 75.0% | +190.8±454.0 |
| 7 | 4/0/0 | 4.0 | 100.0% | undetermined (extreme score) |
| 8 | 3/0/1 | 3.0 | 75.0% | +190.8±454.0 |

Total from the levels' perspective: 15 wins, 5 draws, 12 losses (17.5/32,
54.7%). Decisions 1,901: 63 book, 209 mistakes, 43 mate locks, 0 fallbacks.
Nesolagus moves reached a maximum response latency of 7,276 ms (median 61 ms,
p90 3,002 ms) and the minimum Nesolagus own-clock margin was **959 ms**
(available 3,980 ms, latency 3,021 ms, L7). SF1320's minimum own-clock margin
was 717 ms (per-match JSON worst including all engines: 717–765 ms).
Terminations: 12 White mates, 15 Black mates, 5 maximal-length draws.
Openings: 16 distinct names / 21 ECO codes; first moves `e4`×12, `Nf3`×8,
`d4`×6, `c4`×5, `Nc3`×1.

### 4.3 Timing by complexity at the increment time controls

Non-book Nesolagus decisions grouped by the pre-search complexity bucket (mean
latency in ms, sample count in parentheses; book replies are excluded):

| TC | [0.0, 0.2) | [0.2, 0.4) | [0.4, 0.6) | [0.6, 0.8) | [0.8, 1.0] |
| --- | --- | --- | --- | --- | --- |
| `3+2` | 210.0 (93) | 286.9 (442) | 906.0 (805) | 1,320.2 (360) | 1,481.4 (25) |
| `5+3` | 57.1 (155) | 362.3 (533) | 1,115.6 (736) | 1,694.9 (381) | 2,090.6 (33) |

Mean latency rises across all five buckets at both increment TCs. The high
absolute values for L6–L8 reflect the increment term in the budget: the base
budget includes 3/4 of the increment, so with a 2 s or 3 s increment those
levels plan roughly 1.6–2.9 s per move and are often capped below the full
complexity bonus. At `1+0` the increment term is zero, so the same levels
collapse to very short budgets and zero-budget fallbacks.

### 4.4 Interpretation and weak results

- **Clock-dependent strength is real and large.** The same frozen presets
  performed far better against the same SF1320 anchor once increment was
  present: pooled across `3+2` and `5+3` (8 games per level, descriptive only),
  scores were L1 0/8, L2 0.5/8, L3 3.5/8, L4 3.5/8, L5 4/8, L6 6/8, L7 6.5/8,
  L8 7/8. Zero-budget fallbacks vanished (0 in 64 games, versus 4,857 in the
  560-game `1+0` round-robin). The `1+0` matrix and round-robin therefore
  understate incremental-TC strength by a wide margin; the conservative
  200 ms margin trades `1+0` strength for zero time losses.
- **Level ordering is still weak/not established.** Four games per level has a
  half-point granularity and 95% CIs of about ±262–454 Elo, so one or two
  games dominate. The increment ladders are not strictly monotonic: L4 scored
  below L3 at `3+2`; L5 scored below L6 and L7 at `3+2` and below L3, L4,
  L6, L7 and L8 at `5+3`; L8's 4/4 at `3+2` and L7's 4/4 at `5+3` are extreme-score samples
  with no finite Elo estimate. Across `1+0`, `3+2`, and `5+3`, the robust
  findings are only that L1/L2 are clearly weakest and that L6–L8 are clearly
  stronger than L1/L2; a complete monotonic ordering of all eight presets is
  not demonstrated at any time control. This is the main failed/weak
  calibration metric of Phase 4.

## 5. Style Calibration (Level 6)

Style was evaluated at `1+0` with `Hash=8, MoveOverhead=30, OwnBook=true`.

### 5.1 Style round-robin (60 games) and style strength

Each style pairing played 20 games; **0 anomalies, 0 probability issues**
(52.6 s). Total 8,126 decisions: 597 book, 594 mistakes, 54 mate locks, 878
fallbacks. Latency median 4 ms, p90 35 ms, max 101 ms; worst own-clock margin
226 ms (available 237 ms, latency 11 ms).

| Pairing | Result (first style) | Elo diff ± 95% CI |
| --- | --- | --- |
| Balanced vs Solid | 10.5–9.5 (52.5%) | +17.4±115.9 |
| Balanced vs Aggressive | 6–14 (30.0%) | −147.2±108.4 |
| Solid vs Aggressive | 13–7 (65.0%) | +107.5±109.9 |

Mean-zero MLE ratings (not converged): `Solid` +31.6, `Aggressive` +7.0,
`Balanced` −38.6. First moves across the 60 games: `e4`×28, `d4`×24, `Nf3`×3,
`c4`×3, `g3`×2. Mean absolute style bias per decision: Balanced 0.0 cp, Solid
2.38 cp, Aggressive 6.43 cp; the bias is nonzero in the decision logs, so the
style mechanism is active and not a no-op.

Style strength against SF1320 (24 games each, `1+0`):

| Style | Score / 24 | Score % | Elo diff ± 95% CI | Decisions (book / mistakes / fallbacks) |
| --- | --- | --- | --- | --- |
| Balanced | 4.5 | 18.8% | −254.7±175.6 | 1,173 (41 / 71 / 125) |
| Solid | 8.5 | 35.4% | −104.4±145.0 | 1,302 (51 / 82 / 58) |
| Aggressive | 7.5 | 31.2% | −137.0±141.6 | 1,427 (49 / 95 / 133) |

All three style matches had 0 anomalies and 0 probability issues. The point
estimates favor Solid, then Aggressive, then Balanced, but the CIs are wide
and overlap substantially. The aggregate style round-robin scores (Solid
56.3%, Aggressive 52.5%, Balanced 41.3%) and SF1320 gauntlet point in the same
direction, though Balanced edged Solid 10.5–9.5 head-to-head. A fixed-seed
non-held-out probe at depth 5 on four positions
(`startpos` Italian, a middlegame FEN, Kiwipete, and a rook endgame) confirmed:
Balanced bias is zero everywhere; Solid and Aggressive produce nonzero biases
on every tested position; repeated Balanced runs are byte-for-byte
deterministic in chosen move, bias map, complexity, and bestmove. The probe
exited 0.

**Weak/unresolved result:** the style sample is small (60 style games plus 48
strength games). The apparent strength ordering of styles is not statistically
established, and `Aggressive` also logged more fallbacks than Balanced in the
gauntlet (133 vs 125, with Solid at 58); that could be a style-selection or
clock-pressure effect and was not tuned. Style is clearly behaviorally active,
but its Elo cost/benefit is uncertain at 1+0.

## 6. Clock Behavior, Self-Play, and Variety

### 6.1 The `1+0` time-loss failure and the safety margin

Phase 3's time manager used `usable = remaining - MoveOverhead` and capped a
move at 80% of usable (50% when usable ≤ 400 ms). It passed the Phase 3
60-game spot matrix, but when the matrix was scaled to `1+0` it produced time
losses: old failed `1+0` runs had own-clock margins of −52, −1, and −2 ms with
response latencies up to 103 ms (e.g. L8 vs SF1320: available 51 ms, latency
103 ms). Two fixes were applied:

1. Hold a fixed **200 ms safety margin** in addition to `MoveOverhead`:
   `spendable = max(0, remaining - MoveOverhead - 200)`, with budgets and the
   80%/50% cap based on `spendable`; zero when nothing is spendable.
2. For a non-infinite `go` with `soft_ms == 0 && hard_ms == 0`, run the search
   and output synchronously on the main thread (zero-budget fast path) so
   worker scheduling cannot delay an emergency move.

Post-fix results across the 1,376 `1+0` clocked games summarized in this
report (688-game matrix, 560-game round-robin, 60-game style round-robin, 48
style-strength games, 20 L6 self-play games): **zero time losses, zero
anomalies, zero probability issues**, and every logged Nesolagus own-clock
margin was positive. The minimum Nesolagus margin was 221 ms in the 608-game
level-vs-anchor portion of the matrix (maximum response latency 102 ms),
212 ms in the round-robin, 226 ms in the style round-robin, 223 ms in the
style-strength matches, and 224 ms in L6 self-play. The Material and Random
anchors never fell below 677 ms and 981 ms respectively. Stockfish's own clock
margins were also positive; being a different time manager they dipped lower
(51–74 ms across individual matches). The `3+2` and `5+3` ladders in Section 4
likewise had zero time losses, anomalies, or fallbacks (64 games, minimum
Nesolagus own-clock margins 726 ms and 959 ms).

This safety comes at a cost: at `1+0`, the engine frequently reaches a
zero-spendable clock and replies via the zero-budget path (logged as
`fallback=1` with a single legal candidate and probability 1.0), which is why
fallbacks are common in `1+0` data (4,857 across the 560-game RR; 529 across
20 L6 self-play games). The fallback move is the searcher's legal root move,
never a random-legal fallback, but the shallow effective search is a
clock-control limitation of the conservative reserve and likely contributes to
the `1+0` level-ordering weakness above. Lower levels (L1/L2) fall back rarely
because their depth/time factors are small; higher levels fall back more
because they try to spend more time.

### 6.2 L6 clocked self-play at `1+0` (20 games)

20 games, `OwnBook=true`, `Seed=0`, 4 concurrent games, 10.4 s, 0 anomalies, 0
probability issues. Results: 2 White wins, 6 Black wins, 12 draws; the two
seat labels split 10–10 (each 4 wins, 12 draws, 4 losses). 2,702 decisions:
200 book, 170 mistakes, 13 mate locks, 529 fallbacks. Latency median 5 ms,
p90 35 ms, max 163 ms; worst own-clock margin 224 ms (available 236 ms,
latency 12 ms). First moves: `e4`×9, `d4`×6, `Nf3`×4, `Nc3`×1; 14 distinct
opening names and 16 ECO codes across the 20 games.

Latency by complexity bucket (non-book decisions):

| Complexity bucket | Decisions | Mean latency (ms) | Median (ms) | p90 (ms) |
| --- | --- | --- | --- | --- |
| [0.0, 0.2) | 601 | 1.2 | 1.0 | 2.0 |
| [0.2, 0.4) | 336 | 6.1 | 4.0 | 15.0 |
| [0.4, 0.6) | 961 | 18.1 | 11.0 | 42.0 |
| [0.6, 0.8) | 596 | 19.1 | 14.0 | 38.0 |
| [0.8, 1.0] | 8 | 7.5 | 7.0 | 10.0 |

The trend is flat-to-rising from the lowest to the [0.6, 0.8) bucket; the
top bucket has only 8 samples and is lower. In the 560-game RR the same
pattern appears (means 2.3, 5.6, 16.1, 16.4, 11.7 ms for 6,950 / 10,686 /
24,759 / 16,162 / 412 decisions), and in the held-out human benchmark
(section 8). Book moves are instant and excluded from complexity latency.

**What this shows / does not show:** clocked play is legal, stable, varied in
openings, fast in book, and free of time losses in all tested games. Timing
responds to complexity up to the 0.8 bucket, but the highest bucket is
under-sampled and does not show a clean monotonic increase. The `1+0` fallback
rate is a disclosed weakness.

## 7. Held-Out Human-Move Benchmark

### 7.1 Data source, license, and composition

- **Source:** Lichess open database, standard rated games, `2014-12`:
  `https://database.lichess.org/standard/lichess_db_standard_rated_2014-12.pgn.zst`
  (259,216,467 bytes, SHA-256
  `4589a1af622a893d196bc8eaede657652ce65dc79d2f289ff65fadd6a7076af4`).
  Lichess publishes this database under **CC0 1.0 Universal**. The file was
  downloaded to a temporary cache outside the repository and is never
  committed or shipped.
- **Extraction:** `tools/human_eval.py extract --seed 202412 --per-band 200
  --bands 1400:1600,1600:1800 --min-ply 12 --max-ply 60`. Both players'
  ratings had to lie inside the band (`low <= elo < high`), rated standard
  games only, no custom start FEN, not a variant. For each eligible game, one
  ply was sampled uniformly from `[12, min(60, len(moves)-1)]`; positions that
  were forced (fewer than 2 legal moves), game over, or whose human move was
  illegal were skipped at the game level. Reservoir sampling with the fixed
  seed chose 200 positions per band from 190,153 and 196,546 eligible games
  respectively, out of 1,350,176 games scanned.
- **Size and composition:** 400 positions (200 per band), 400 unique FENs,
  one non-forced position per game. Phases (opening if ply < 20; endgame if
  non-pawn material Q9 R5 B3 N3 ≤ 13; else middlegame): 92 opening, 302
  middlegame, 6 endgame. Side to move: 192 White, 208 Black. Ply range 12–60,
  mean 32.1, fullmove range 7–31. Mean White/Black rating 1602.4/1602.5; band
  1400–1600 mean 1485/1536, band 1600–1800 mean 1668/1721. Game results:
  198 White wins, 180 Black wins, 22 draws. Termination: 276 Normal, **124
  Time forfeit**. Top time controls include `300+0` (59), `60+0` (48),
  `180+0` (41), `120+0` (32), `600+0` (18), `300+8` (18); most sampled human
  moves therefore come from fast online games.
- **Metadata:** position file `positions.json` in the temporary extraction
  directory (not in repository); extraction took 986.5 s. Benchmark source
  statistics and per-position metadata (`id`, band, FEN, human move, ECO,
  opening, etc.) are retained outside the repository.

### 7.2 Evaluation method

- **Engine:** frozen Release `build/nesolagus.exe`; levels 1–8, `Style=Balanced`,
  `Hash=8`, `MoveOverhead=30`, `OwnBook=false` (deliberately disabled so every
  position measures the move-selection policy rather than returning a book
  move), `Seed=12345` (per-position RNG derived from `(Seed, position key)`,
  so all levels face the same random stream at a given position).
- **Per position:** `ucinewgame` + `isready` reset the search state, then
  `position fen ...` and `go movetime 200`. That is 400 positions × 8 levels =
  3,200 decisions, each with decision logging enabled and validated.
- **Reference engine:** Stockfish 19, `Threads=1`, `Hash=16`,
  `UCI_LimitStrength=false`, `Skill Level=20`, `go depth 10`, used only as an
  offline reference evaluator. For a move, the reference loss is
  `max(0, eval_before - (-eval_after))` where both positions are evaluated at
  depth 10; checkmate/stalemate/insufficient-material positions are terminal
  values. A blunder is loss ≥ 200 cp; mean loss is capped at 2000 cp. The
  reference evaluations are cached by FEN in `sf_cache.json` outside the
  repository. The same Stockfish reference is applied to every human move and
  every engine-selected move, with the caveat that it is one clean depth-10
  reference, not perfect play.
- **Metrics:** the decision log lists every legal root move; moves outside the
  active shortlist/temptation pool carry probability 0, so
  `human_move_in_candidates` only checks presence in the full legal-candidate
  list. Top-1/top-3 agreement rank that full candidate list (descending
  probability, then deep score); when fewer than three moves have positive
  probability, ranks 2–3 can be occupied by zero-probability moves, so
  positive-probability-only top-3 counts are also reported. "Chosen" is exact
  equality of the engine's actual `bestmove` with the human move; a human move
  with zero probability has NLL at the floor. NLL is
  `-log(max(p_human, 0.001))`; "finite NLL" excludes zero-probability
  positions. Blunder rates are broken down by rating band, phase, and engine
  complexity bucket `[0,0.2), [0.2,0.4), [0.4,0.6), [0.6,0.8), [0.8,1.0]`;
  human comparison records use the same per-level complexity bucket for each
  position. Latency is wall-clock milliseconds for `go` through `bestmove`.

## 8. Held-Out Human-Move Results

All 8 levels completed 400 decisions each (3,200 decisions total) with
**0 anomalies and 0 decision-probability issues** on every level. The
`human_move_in_candidates` check was 400/400 (100%, Wilson CI 99.0–100.0%)
at every level by construction: the decision log contains every legal root
move, so presence in the full candidate list is uninformative and is not used
as agreement evidence. The Stockfish depth-10 reference top-1 match with the
human move is **35.8% (31.2–40.6) [143/400]**.

### 8.1 Move agreement, chosen move, and decision distribution

| Level | Top-1 | Top-3 (full list) | Top-3 (positive-prob only) | Chosen move | Zero-prob human move | NLL floor | Finite NLL (n) | Mean p(human) |
| --- | --- | --- | --- | --- | --- | --- | --- | --- |
| 1 | 14.8% (11.6–18.6) [59/400] | 32.0% (27.6–36.7) [128/400] | 25.8% (21.7–30.3) [103/400] | 16.8% (13.4–20.7) [67/400] | 45.2% (40.4–50.1) [181/400] | 4.340 [4.09, 4.59] | 2.220 [2.05, 2.38] (n=219) | 0.1308 |
| 2 | 17.5% (14.1–21.5) [70/400] | 36.2% (31.7–41.1) [145/400] | 28.2% (24.1–32.9) [113/400] | 14.2% (11.2–18.0) [57/400] | 50.2% (45.4–55.1) [201/400] | 4.430 [4.17, 4.69] | 1.930 [1.75, 2.10] (n=199) | 0.1467 |
| 3 | 17.8% (14.3–21.8) [71/400] | 37.5% (32.9–42.3) [150/400] | 29.5% (25.2–34.1) [118/400] | 15.8% (12.5–19.6) [63/400] | 49.8% (44.9–54.6) [199/400] | 4.310 [4.04, 4.57] | 1.730 [1.56, 1.90] (n=201) | 0.1673 |
| 4 | 19.0% (15.5–23.1) [76/400] | 40.2% (35.6–45.1) [161/400] | 33.0% (28.6–37.8) [132/400] | 18.5% (15.0–22.6) [74/400] | 48.5% (43.6–53.4) [194/400] | 4.170 [3.89, 4.44] | 1.580 [1.42, 1.74] (n=206) | 0.1898 |
| 5 | 21.2% (17.5–25.5) [85/400] | 43.0% (38.2–47.9) [172/400] | 35.5% (31.0–40.3) [142/400] | 22.0% (18.2–26.3) [88/400] | 46.5% (41.7–51.4) [186/400] | 3.990 [3.71, 4.27] | 1.450 [1.30, 1.59] (n=214) | 0.2082 |
| 6 | 23.5% (19.6–27.9) [94/400] | 46.5% (41.7–51.4) [186/400] | 39.8% (35.1–44.6) [159/400] | 24.2% (20.3–28.7) [97/400] | 44.0% (39.2–48.9) [176/400] | 3.770 [3.48, 4.05] | 1.300 [1.17, 1.43] (n=224) | 0.2358 |
| 7 | 26.8% (22.7–31.3) [107/400] | 51.7% (46.9–56.6) [207/400] | 44.8% (40.0–49.6) [179/400] | 26.8% (22.7–31.3) [107/400] | 39.8% (35.1–44.6) [159/400] | 3.510 [3.23, 3.79] | 1.270 [1.15, 1.39] (n=241) | 0.2555 |
| 8 | 28.2% (24.1–32.9) [113/400] | 54.2% (49.4–59.1) [217/400] | 47.0% (42.2–51.9) [188/400] | 27.8% (23.6–32.3) [111/400] | 38.0% (33.4–42.8) [152/400] | 3.360 [3.08, 3.65] | 1.190 [1.08, 1.31] (n=248) | 0.2786 |

Rates are Wilson 95% CIs; NLL means are normal-approximation 95% CIs. Top-3
(full list) counts include **25, 32, 32, 29, 30, 27, 28, and 29** positions
per level (232/3,200 = 7.25% overall) where the human move has probability 0
but still appears in the top three of the full candidate list; the
positive-probability-only column removes those. All top-1 matches have
positive probability.

| Level | Rank 1 | Rank 2 | Rank 3 | Rank 4–5 | Rank 6–10 | Rank 11+ | Mean rank | Median rank |
| --- | --- | --- | --- | --- | --- | --- | --- | --- |
| 1 | 59 | 30 | 39 | 45 | 88 | 139 | 9.94 | 7.0 |
| 2 | 70 | 37 | 38 | 43 | 77 | 135 | 9.31 | 6.0 |
| 3 | 71 | 44 | 35 | 60 | 73 | 117 | 8.35 | 5.0 |
| 4 | 76 | 48 | 37 | 52 | 83 | 104 | 7.76 | 5.0 |
| 5 | 85 | 47 | 40 | 55 | 87 | 86 | 7.03 | 4.5 |
| 6 | 94 | 53 | 39 | 54 | 85 | 75 | 6.58 | 4.0 |
| 7 | 107 | 61 | 39 | 50 | 70 | 73 | 6.17 | 3.0 |
| 8 | 113 | 64 | 40 | 50 | 63 | 70 | 5.89 | 3.0 |

Counts are out of 400 positions per level; rank uses the full candidate list
(probability descending, then deep score), so ranks 2–3 can contain
zero-probability candidates when fewer than three moves have positive
probability.

By rating band (200 positions per band per level; each cell is top-1 / chosen
/ NLL floor / zero-prob rate):

| Level | 1400–1600 | 1600–1800 |
| --- | --- | --- |
| 1 | 19.0% / 19.5% / 4.180 / 44.0% | 10.5% / 14.0% / 4.500 / 46.5% |
| 2 | 21.5% / 17.0% / 4.300 / 50.5% | 13.5% / 11.5% / 4.550 / 50.0% |
| 3 | 20.0% / 18.5% / 4.160 / 48.5% | 15.5% / 13.0% / 4.450 / 51.0% |
| 4 | 22.5% / 20.5% / 3.940 / 45.5% | 15.5% / 16.5% / 4.390 / 51.5% |
| 5 | 25.0% / 27.5% / 3.850 / 45.0% | 17.5% / 16.5% / 4.130 / 48.0% |
| 6 | 27.0% / 27.0% / 3.690 / 44.0% | 20.0% / 21.5% / 3.850 / 44.0% |
| 7 | 30.0% / 30.0% / 3.480 / 40.5% | 23.5% / 23.5% / 3.540 / 39.0% |
| 8 | 32.0% / 30.0% / 3.430 / 40.5% | 24.5% / 25.5% / 3.300 / 35.5% |

Key observations:

- **Agreement generally improves with level but is below the Stockfish
  reference at every level.** Top-1 rises from 14.8% (L1) to 28.2% (L8),
  positive-only top-3 from 25.8% to 47.0%, and exact chosen-move agreement from
  16.8% to 27.8%. L8's top-1 95% CI (24.1–32.9%) is entirely below the
  Stockfish top-1 reference (35.8%, 31.2–40.6%); the gap at L8 is 7.6
  percentage points. The progression is not strictly monotonic: L2's chosen
  agreement (14.2%) is below L1 (16.8%), and L2's NLL floor (4.430) is worse
  than L1 (4.340) with the highest zero-probability rate (50.2%). L7 and L8
  are nearly tied on top-1/chosen (26.8%/26.8% vs 28.2%/27.8%).
- **Zero-probability human moves dominate the floor NLL.** Across
  level-positions, the human move receives probability 0 in 1,448/3,200 cases
  (45.25%; range 38.0% at L8 to 50.2% at L2). These are correlated
  observations (the same 400 positions evaluated under 8 levels), but at every
  level roughly two in five human moves are outside the engine's active
  positive-probability set. Conditional on a positive probability, finite NLL
  falls from 2.220 (L1, n=219) to 1.190 (L8, n=248), mean human probability
  rises from 0.1308 to 0.2786, and mean rank falls from 9.94 to 5.89 (median
  7.0 to 3.0). Even at L8, 70/400 human moves rank 11th or lower and 152/400
  have zero probability. The decision distribution is therefore sparse and
  overconfident relative to human moves, not merely "occasionally wrong."
- **The lower band is easier for the engine at every level.** Top-1 is higher
  in 1400–1600 than in 1600–1800 for all eight levels (e.g., 32.0% vs 24.5%
  at L8), as is chosen-move agreement. NLL floor also favors the lower band at
  L1–L6, but reverses at L7–L8 (L8: 3.430 vs 3.300) alongside a lower
  zero-probability rate in the higher band. Per-band CIs (n=200) are wide
  (roughly ±5–7 pp for rates), so band splits are descriptive.

### 8.2 Blunder profile

Blunder = reference loss ≥ 200 cp (Stockfish 19 depth 10; mean loss capped at
2000 cp). Human cohort baseline: **13.2% (10.3–16.9) [53/400]**, mean loss
113.86 cp [84.72, 142.99]. The paired delta is the mean within-position
difference (engine blunder indicator minus human blunder indicator) with a
normal 95% CI.

| Level | Engine blunder rate (95% CI) | Engine mean loss cp (95% CI) | Paired Δ engine − human, pp (95% CI) | Both / engine-only / human-only / neither |
| --- | --- | --- | --- | --- |
| Human | 13.2% (10.3–16.9) [53/400] | 113.86 [84.72, 142.99] | reference | — |
| 1 | 30.2% (25.9–34.9) [121/400] | 189.03 [163.66, 214.40] | **+17.00 [+12.03, +21.97]** | 30 / 91 / 23 / 256 |
| 2 | 25.2% (21.2–29.7) [101/400] | 159.41 [139.57, 179.25] | **+12.00 [+6.94, +17.06]** | 21 / 80 / 32 / 267 |
| 3 | 21.2% (17.5–25.5) [85/400] | 134.05 [117.37, 150.73] | **+8.00 [+3.11, +12.89]** | 18 / 67 / 35 / 280 |
| 4 | 14.2% (11.2–18.0) [57/400] | 103.31 [89.71, 116.91] | +1.00 [−3.60, +5.60] | 11 / 46 / 42 / 301 |
| 5 | 12.8% (9.8–16.4) [51/400] | 99.47 [83.32, 115.61] | −0.50 [−4.83, +3.83] | 13 / 38 / 40 / 309 |
| 6 | 11.8% (8.9–15.3) [47/400] | 80.08 [69.65, 90.51] | −1.50 [−5.89, +2.89] | 10 / 37 / 43 / 310 |
| 7 | 8.8% (6.4–11.9) [35/400] | 73.20 [63.51, 82.89] | **−4.50 [−8.40, −0.60]** | 12 / 23 / 41 / 324 |
| 8 | 5.2% (3.5–7.9) [21/400] | 63.79 [55.48, 72.11] | **−8.00 [−11.72, −4.28]** | 7 / 14 / 46 / 333 |

Bold deltas have 95% CIs excluding 0. L4–L6 are within 1.5 pp of the cohort
with CIs spanning 0; L1–L3 blunder significantly more than the cohort
(+8.0 to +17.0 pp), while L7–L8 blunder significantly less (−4.5 and −8.0 pp).
Engine mean loss also declines monotonically with level (189.03 → 63.79 cp),
and the paired table shows that at L8 only 7 positions are blunders for both,
versus 46 human-only blunders.

Blunder rate by rating band (n=200 per cell):

| Level | 1400–1600 | 1400–1600 mean cp | 1600–1800 | 1600–1800 mean cp |
| --- | --- | --- | --- | --- |
| Human | 13.0% (9.0–18.4) [26/200] | 133.98 | 13.5% (9.4–18.9) [27/200] | 93.73 |
| 1 | 28.0% (22.2–34.6) [56/200] | 193.06 | 32.5% (26.4–39.3) [65/200] | 185.00 |
| 2 | 23.0% (17.7–29.3) [46/200] | 150.51 | 27.5% (21.8–34.1) [55/200] | 168.31 |
| 3 | 17.5% (12.9–23.4) [35/200] | 125.31 | 25.0% (19.5–31.4) [50/200] | 142.79 |
| 4 | 11.0% (7.4–16.1) [22/200] | 96.17 | 17.5% (12.9–23.4) [35/200] | 110.45 |
| 5 | 10.0% (6.6–14.9) [20/200] | 98.22 | 15.5% (11.1–21.2) [31/200] | 100.71 |
| 6 | 10.5% (7.0–15.5) [21/200] | 75.84 | 13.0% (9.0–18.4) [26/200] | 84.31 |
| 7 | 8.0% (5.0–12.6) [16/200] | 67.50 | 9.5% (6.2–14.4) [19/200] | 78.89 |
| 8 | 4.5% (2.4–8.3) [9/200] | 60.82 | 6.0% (3.5–10.2) [12/200] | 66.77 |

Blunder rate by game phase (opening = 92 positions, middlegame = 302,
endgame = 6, the same positions at every level):

| Level | Opening (n=92) | Middlegame (n=302) | Endgame (n=6) |
| --- | --- | --- | --- |
| Human | 7.6% (3.7–14.9) [7/92] | 15.2% (11.6–19.7) [46/302] | 0.0% (0.0–39.0) [0/6] |
| 1 | 28.3% (20.1–38.2) [26/92] | 31.5% (26.5–36.9) [95/302] | 0.0% (0.0–39.0) [0/6] |
| 2 | 23.9% (16.4–33.6) [22/92] | 26.2% (21.5–31.4) [79/302] | 0.0% (0.0–39.0) [0/6] |
| 3 | 18.5% (11.9–27.6) [17/92] | 22.5% (18.2–27.6) [68/302] | 0.0% (0.0–39.0) [0/6] |
| 4 | 16.3% (10.1–25.2) [15/92] | 13.9% (10.5–18.3) [42/302] | 0.0% (0.0–39.0) [0/6] |
| 5 | 14.1% (8.5–22.7) [13/92] | 12.6% (9.3–16.8) [38/302] | 0.0% (0.0–39.0) [0/6] |
| 6 | 16.3% (10.1–25.2) [15/92] | 10.6% (7.6–14.6) [32/302] | 0.0% (0.0–39.0) [0/6] |
| 7 | 6.5% (3.0–13.5) [6/92] | 9.6% (6.8–13.5) [29/302] | 0.0% (0.0–39.0) [0/6] |
| 8 | 5.4% (2.3–12.1) [5/92] | 5.3% (3.3–8.4) [16/302] | 0.0% (0.0–39.0) [0/6] |

Engine mean losses by phase track the rates (e.g., L1 opening 182.36 cp,
middlegame 193.24 cp; L8 69.0 and 61.98 cp); the endgame cells have only 6
positions and suppress meaningful means (0/6 blunders for both human and
engine at all levels).

Blunder rate by engine complexity bucket (engine rate / human rate on the
same per-level bucket assignment; count in parentheses; buckets 1–3 shown):

| Level | [0.2,0.4) engine / human | [0.4,0.6) engine / human | [0.6,0.8) engine / human |
| --- | --- | --- | --- |
| 1 | 16.7% (7/42) / 11.9% (5/42) | 25.2% (61/242) / 11.6% (28/242) | 45.5% (51/112) / 17.9% (20/112) |
| 2 | 17.1% (7/41) / 9.8% (4/41) | 22.2% (53/239) / 12.6% (30/239) | 33.3% (38/114) / 14.9% (17/114) |
| 3 | 10.8% (4/37) / 13.5% (5/37) | 18.8% (45/239) / 12.6% (30/239) | 28.2% (33/117) / 13.7% (16/117) |
| 4 | 2.8% (1/36) / 13.9% (5/36) | 13.0% (31/238) / 13.0% (31/238) | 20.5% (24/117) / 12.8% (15/117) |
| 5 | 5.7% (2/35) / 14.3% (5/35) | 11.8% (28/238) / 12.6% (30/238) | 17.0% (20/118) / 13.6% (16/118) |
| 6 | 2.9% (1/35) / 14.3% (5/35) | 11.8% (28/237) / 12.7% (30/237) | 14.3% (17/119) / 13.5% (16/119) |
| 7 | 5.7% (2/35) / 14.3% (5/35) | 7.6% (18/238) / 13.0% (31/238) | 11.8% (14/119) / 12.6% (15/119) |
| 8 | 5.7% (2/35) / 14.3% (5/35) | 2.9% (7/238) / 13.0% (31/238) | 10.1% (12/119) / 12.6% (15/119) |

The remaining buckets are too small to interpret: `[0.0,0.2)` has 1–2
positions per level (engine and human both 0 blunders), and `[0.8,1.0]` has
5–7 positions per level (engine/human blunders: L1 2/2 vs 0/2, L2 3/5 vs 2/5,
L3 3/6 vs 2/6, L4–L6 1/7 vs 2/7, L7 1/6 vs 2/6, L8 0/6 vs 2/6). Engine
blunder rates rise across buckets 1→2→3 for L1–L6 (steeply for L1–L3), and
for L7 (5.7% → 7.6% → 11.8%); L8 is less regular (5.7% → 2.9% → 10.1%).
Compared with the human rates, L1–L3 over-blunder in the two largest buckets
(especially `[0.6,0.8)`), L4–L6 are roughly matched in `[0.4,0.6)` and
somewhat above in `[0.6,0.8)` (14.3–20.5% vs 12.8–13.6% human), and L7–L8
are at or below the human rates.

### 8.3 Timing, search, and anomalies

`go movetime 200` with `MoveOverhead=30` gives a 170 ms usable budget. Every
move completed; all 8 levels had 0 anomalies and 0 decision issues.

| Level | Latency mean ms [95% CI] | Median | p90 | Max | Mean depth [95% CI] | Mean nodes [95% CI] | Elapsed s | Anomalies / issues |
| --- | --- | --- | --- | --- | --- | --- | --- | --- |
| 1 | 5.5 [4.75, 6.24] | 3.4 | 10.8 | 94.4 | 2.00 [1.99, 2.00] | 7,825 [7,049, 8,601] | 6.7 | 0 / 0 |
| 2 | 21.7 [19.99, 23.43] | 17.2 | 42.6 | 115.4 | 2.99 [2.98, 3.00] | 33,194 [31,100, 35,289] | 12.5 | 0 / 0 |
| 3 | 73.4 [69.75, 76.98] | 69.25 | 128.2 | 135.6 | 3.85 [3.81, 3.89] | 123,675 [118,185, 129,165] | 32.6 | 0 / 0 |
| 4 | 137.2 [134.37, 140.03] | 145.5 | 156.4 | 157.2 | 4.08 [4.03, 4.13] | 160,941 [154,479, 167,403] | 56.9 | 0 / 0 |
| 5 | 166.3 [164.74, 167.87] | 170.4 | 170.5 | 171.2 | 4.17 [4.11, 4.22] | 179,466 [172,318, 186,615] | 68.5 | 0 / 0 |
| 6 | 170.0 [169.19, 170.85] | 170.4 | 170.5 | 171.5 | 4.17 [4.10, 4.23] | 179,436 [171,980, 186,892] | 69.9 | 0 / 0 |
| 7 | 170.4 [169.52, 171.28] | 170.5 | 170.7 | 223.2 | 4.03 [3.96, 4.10] | 147,956 [141,827, 154,085] | 70.8 | 0 / 0 |
| 8 | 170.1 [169.28, 170.95] | 170.5 | 170.6 | 181.7 | 4.09 [4.02, 4.17] | 160,480 [153,557, 167,403] | 70.4 | 0 / 0 |

Total benchmark engine time was about 388 s (6.5 minutes). Mean latency by
complexity bucket (ms; n in parentheses):

| Level | [0.0,0.2) | [0.2,0.4) | [0.4,0.6) | [0.6,0.8) | [0.8,1.0] |
| --- | --- | --- | --- | --- | --- |
| 1 | 0.8 (2) | 3.6 (42) | 4.4 (242) | 8.6 (112) | 6.0 (2) |
| 2 | 1.5 (1) | 11.1 (41) | 19.9 (239) | 29.5 (114) | 20.9 (5) |
| 3 | 4.7 (1) | 35.8 (37) | 72.1 (239) | 88.2 (117) | 77.9 (6) |
| 4 | 40.8 (2) | 95.5 (36) | 138.7 (238) | 148.6 (117) | 139.4 (7) |
| 5 | 105.5 (2) | 150.3 (35) | 167.2 (238) | 170.1 (118) | 170.5 (7) |
| 6 | 170.4 (2) | 170.4 (35) | 169.7 (237) | 170.5 (119) | 170.5 (7) |
| 7 | 170.4 (2) | 170.5 (35) | 169.9 (238) | 171.4 (119) | 170.7 (6) |
| 8 | 170.4 (2) | 170.5 (35) | 169.8 (238) | 170.6 (119) | 170.6 (6) |

Observations:

- Latency rises with level from 5.5 ms (L1) to 170.0–170.4 ms (L5–L8), then
  saturates at the 170 ms usable budget. Depth and nodes also stall around
  depth 4.0–4.2 and 148k–179k nodes for L4–L8, so under fixed 200 ms the
  benchmark separates low/mid levels by search time but cannot compare the
  search depth of high levels. L7's 223.2 ms maximum is one scheduling
  outlier (median 170.5, p90 170.7) and caused no anomaly.
- By complexity, mean latency rises monotonically across buckets 0→3 for
  L1–L4 (e.g., L3 4.7 → 35.8 → 72.1 → 88.2 ms; L4 40.8 → 95.5 → 138.7 →
  148.6 ms). At L5–L8 the fixed 170 ms budget is the binding cap, so
  complexity-dependent thinking time is flattened out (bucket means
  150–171 ms at L5; 170–171 ms at L6–L8). The top bucket `[0.8,1.0]` has only
  1–7 positions per level; its mean is lower than bucket 3 at L1–L4 and flat
  at L5–L8.

### 8.4 Interpretation and weak results

- **Move agreement and decision calibration are weak.** Every level is below
  the Stockfish top-1 reference, gives zero probability to 38–50% of human
  moves, and puts 70–139 of 400 human moves at rank 11 or lower. The best
  level (L8) reaches only 28.2% top-1, 27.8% chosen, 47.0% positive-only
  top-3, floor NLL 3.360, and still leaves 38.0% at zero probability and
  70/400 at rank 11+. Ordering across levels is directional but not clean (L2
  dips below L1 on chosen agreement and floor NLL; L7/L8 are nearly tied).
  The full-list top-3 metric is inflated by 6–8 pp at every level through
  zero-probability rank slots; the positive-only counts are the honest
  top-3 measure.
- **Overall blunder rate matches the 1400–1800 cohort only at L4–L6.** L4
  (14.2%, +1.0 pp), L5 (12.8%, −0.5 pp), and L6 (11.8%, −1.5 pp) have paired
  CIs including zero and mean losses of 80–103 cp vs 113.86 cp human. L1–L3
  over-blunder by 8–17 pp (CIs exclude 0), driven by the opening and
  middlegame and by the `[0.4,0.6)` and `[0.6,0.8)` complexity buckets;
  L7–L8 under-blunder by 4.5–8.0 pp (CIs exclude 0). Level target Elos span
  roughly 800–1900 while the benchmark contains only 1400–1600 and 1600–1800
  cohorts, so L1–L3 being weaker and L7–L8 being stronger than the cohort is
  directionally expected; what is not demonstrated is a per-level match to
  each level's own target cohort, which would require human data for every
  band.
- **Phase and complexity detail are mostly descriptive.** The endgame has 6
  positions (0/6 blunders for both), so no endgame claim is possible. Opening
  and middlegame subgroup CIs overlap frequently (n=92 and n=302); L4–L6
  middlegame rates (13.9%, 12.6%, 10.6%) are consistent with human 15.2%, but
  their opening point estimates (16.3%, 14.1%, 16.3%) remain above human 7.6%.
  The complexity trend (more blunders at higher complexity) is present for
  L1–L6 in the populated buckets but with small counts and overlapping
  subgroup CIs at L4–L6, and not clean at L8; the lowest and highest buckets
  have n=1–7. Clock pressure was not varied in this benchmark (fixed
  200 ms movetime), so "errors increase under low time" is not tested here;
  the clocked-game evidence is in Sections 4 and 6.
- **Timing by complexity holds at L1–L4 and saturates at L5–L8** because the
  170 ms usable `movetime` budget caps thinking time; the `[0.8,1.0]` bucket
  is under-sampled. Book moves were disabled in this benchmark
  (`OwnBook=false`), so book speed is covered by the match/self-play sections.

## 9. Phase 4 Target Scorecard

Status terms: **PASS** (target met on the evidence collected), **WEAK**
(measured but uncertain or partial), **FAIL** (measured and missed), and
**UNVERIFIED** (not tested or not available locally).

| Area (PLAN.md §7/§2) | Evidence | Status |
| --- | --- | --- |
| Frozen presets; no tuning on held-out split | Presets unchanged from Phase 3 (SHA-256 hashes above); only clock-safety behavior changed; positions extracted before freeze but no engine evaluation run/inspected until after freeze; hashes re-verified after evaluation | **PASS** |
| Calibration tooling (`tools/match.py`, `selfplay.py`, `human_eval.py`, harness, anchors) | Implemented, smoke-tested, and used for all matches, style/clock probes, and the 3,200-decision human evaluation; outputs kept outside the repository | **PASS** |
| Anchor coverage: random, material-only, limited-strength Stockfish; `1+0`, `3+2`, `5+3` | 688-game `1+0` anchor matrix, 560-game `1+0` round-robin, 32-game ladders at `3+2` and `5+3`; every level beat Random (8/8; L3 7.5/8) and Material (12/12) | **PASS** (coverage); anchor Elo spacing itself is poor (SF1320−SF1600 = −417, SF1600−SF2000 = −255 Elo) |
| Ordered level estimates / sensible strength ordering (PLAN §7.2) | Not monotonic at any TC: `1+0` matrix L3 > L4 and L6 < L3/L5; `1+0` round-robin L3 beat L4, L5 beat L8 13.5–6.5, L7/L8 tied, MLE not converged; `3+2` L4 < L3 and L5 < L6/L7; `5+3` L5 < L3/L4/L6/L7 and extreme 4/4 scores at L8/L7. Robustly only L1/L2 weakest and L6–L8 stronger than L1/L2 | **FAIL** (main weak metric) |
| No time-control pathologies | 0 time losses, anomalies, or probability issues in 1,376 clean `1+0` games and 64 increment games; minimum Nesolagus own-clock margins 221/212/226/223/224 ms at `1+0`, 726 ms at `3+2`, 959 ms at `5+3` | **PASS** for time safety/legality; **WEAK** for `1+0` strength because zero-budget fallbacks (37→1,021) understate clocked strength |
| Move agreement vs human cohort (top-1/top-3, "close to cohort") | Top-1 14.8–28.2% (all below Stockfish top-1 reference 35.8%); full-list top-3 32.0–54.2% includes 25–32 zero-probability ranks per level; positive-only top-3 25.8–47.0%; chosen 14.2–27.8%; zero-prob 38.0–50.2%; L2 dips below L1 | **FAIL / WEAK** (below the only available reference; no level matches a human move distribution) |
| Blunder profile within a few pp of cohort overall | L4 14.2% (+1.0 pp), L5 12.8% (−0.5 pp), L6 11.8% (−1.5 pp), paired CIs include 0; L1 +17.0, L2 +12.0, L3 +8.0 pp (CIs > 0); L7 −4.5, L8 −8.0 pp (CIs < 0) | **PASS for L4–L6**; **FAIL for L1–L3** (excess) and **L7–L8** (deficit) against the fixed 1400–1800 cohort |
| Blunder profile by phase/complexity; errors increase in sharp/low-time positions | Opening/middlegame/band rates reported with CIs; L1–L3 over-blunder in both phases and populated complexity buckets, L4–L6 close in middlegame/`[0.4,0.6)` but above in `[0.6,0.8)`, L7–L8 at/below human; endgame n=6 and extreme buckets n=1–7 unusable; fixed movetime means clock-pressure blunder response is untested | **WEAK / PARTIAL** (complexity trend present L1–L6; phase CIs mostly descriptive; clock-pressure blunder comparison **UNVERIFIED**) |
| Decision distribution calibration (NLL/rank) | Floor NLL 4.340→3.360 (L2 worse than L1 at 4.430), finite NLL 2.220→1.190 (n=199–248), mean rank 9.94→5.89 (median 7→3), but 45.25% of level-positions at zero probability and 70–139/400 at rank 11+ | **WEAK** (improves with level but sparse/overconfident; no human reference distribution defined) |
| Variety: distinct openings, no single line dominating across 20 games | `1+0` round-robin 34 opening names / 56 ECO codes over 560 games; L6 self-play 20 games 14 openings / 16 ECO codes; increment ladders 16–18 openings / 21 ECO codes; first moves spread (`e4` 238, `d4` 155, `Nf3` 77, `c4` 61, `g3` 9, `Nc3` 8, `b3` 6, `f4` 6 in the round-robin) | **PASS** (descriptive) |
| Timing: book fast; thinking time rises with complexity | Book replies are instant and excluded from complexity latency; complexity means rise across buckets at `3+2`/`5+3` (all five buckets) and in `1+0` round-robin and L6 self-play up to `[0.6,0.8)`; held-out 200 ms benchmark rises at L1–L4 then caps at ~170 ms at L5–L8; top bucket sparse (1–8 samples) and often lower | **PASS** at increment TCs and L1–L4 fixed-movetime; **WEAK** at L5–L8 under fixed `movetime 200` and in highest bucket |
| Blind club-player test (>55% judged human at default level) | Not run (Phase 0 decision: offline metrics only); no human-classification evidence exists | **UNVERIFIED** (documented limitation) |
| Documentation, CIs, weak metrics, license hygiene | This report; CC0 Lichess source with SHA-256; raw benchmark data, positions, and all match/eval outputs remain outside the repository; 3,200/3,200 human-eval decisions validated with 0 anomalies/issues | **PASS** |
| Local/CI verification (MSVC, GitHub CI) | Local LLVM-MinGW CTest passes: Phase 4 pre-audit Release 8/8 (9.7 s), Debug 31.1 s, ASan/UBSan 19.0 s; post-audit Phase 5 Release 8/8 (9.70 s), Debug 31.98 s, ASan/UBSan 18.35 s. GitHub Actions run 51558757711 passed on commit 45946fd: Linux GCC 15.2.0 8/8 (9.32 s, differential passed, linux-x64 package verified), Linux Clang 21.1.8 8/8 (6.95 s), Windows MSVC 19.52.37032.0 8/8 (9.83 s, win64 package verified), Linux ASan+UBSan 8/8 (14.53 s). Tag-triggered run 51560355898 passed on commit 9294130: Linux GCC 8/8 (9.33 s, differential passed, package verified), Linux Clang 8/8 (8.21 s), Windows MSVC 8/8 (9.75 s, package verified), Linux ASan+UBSan 8/8 (15.35 s) | **PASS** on GitHub-hosted Ubuntu 26.04 / Windows Server 2025 runners; local MSVC/Linux host still unavailable |
| Phase 5 hardening/release | Six audit findings fixed; post-audit Release/Debug/ASan CTest 8/8; 1,000 fixed-limit + 200 clocked self-play games with 0 anomalies, probability issues, or clocked time losses; 46-process malformed-input fuzz run with 0 failures; deterministic `tools/package_release.py` verified locally and in CI for win64/linux-x64; public `3spitball/Nesolagus` with annotated v1.0.0 tag and published [v1.0.0 GitHub Release](https://github.com/3spitball/Nesolagus/releases/tag/v1.0.0) carrying the tag-run Linux/Windows archives and `.sha256` files; all four tag-run CI jobs passed (Section 10) | **PASS**; weak/failed calibration metrics stay disclosed and presets stay frozen |

**Phase 4 exit assessment:** The Phase 4 exit criterion in `PLAN.md` is
measurement of the Section 7 metrics against held-out data with confidence
intervals and freezing the v1 presets. That reporting and freeze is complete,
but the calibration **targets are only partly met**: level strength ordering
failed, human move agreement and decision-distribution calibration are weak
or below the only available reference, and blunder matching succeeds only for
L4–L6 overall against the sampled 1400–1800 cohort. Time safety, clock
behavior at increment TCs, style activity, opening variety, book speed, and
the overall L4–L6 blunder rate are supported. The blind club-player test,
per-level target-cohort human data, and clock-pressure blunder response stay
unverified. Phase 5 local hardening, GitHub Actions CI, repository
publication, and the published `v1.0.0` GitHub Release are recorded in the
scorecard, Section 10, and `docs/VERIFICATION.md`.

## 10. Limitations and Unverified Items

- **No blind club-player test** was planned (Phase 0 decision) and none was
  run; human-likeness evidence is offline metric-based only.
- **MSVC and Linux builds were verified in CI, not on the local machine.**
  This desktop has no MSVC toolset and no Linux toolchain/WSL distro, so local
  checks and the local Windows x64 package used LLVM-MinGW GCC. GitHub Actions
  run `51558757711` passed all four jobs on commit `45946fd` (initial Linux
  archive 158,693 bytes / SHA-256
  `dae5b1b3c0aca1fcda4fbf20014c0610e96c6ff3ad4b31f6abb23f4fa21b7bb8`; initial
  Windows archive 140,800 bytes / SHA-256
  `f8cda190349a0e420955c771f83d548868bd4ee94b02c516503033b2a7b211f3`; the Windows
  runner's docs differed only by CRLF checkout line endings, and
  `.gitattributes` now pins LF). The docs-updated commit `9294130` and
  annotated tag `v1.0.0` then passed tag-triggered run `51560355898`: Linux
  GCC 15.2.0 (CTest 8/8 in 9.33 s, `differential` passed, linux-x64 tar.gz
  built and verified on Linux), Linux Clang 21.1.8 (8/8 in 8.21 s), Windows
  MSVC 19.52.37032.0 (8/8 in 9.75 s, win64 zip built and verified), and Linux
  ASan+UBSan (8/8 in 15.35 s; leak detection on). The repository
  `3spitball/Nesolagus` is now public and the
  [`v1.0.0` GitHub Release](https://github.com/3spitball/Nesolagus/releases/tag/v1.0.0)
  was published on 2026-12-24 from the tag run's archives; both archive hashes
  match their released `.sha256` files, packaged docs byte-match the repository
  LF files at the tag, the Windows archive contains the 161,280-byte MSVC
  binary, and extracted `nesolagus.exe` ran locally (`Nesolagus 0.1.0`,
  `uciok`, `readyok`, `bestmove g2g3`). Full CI artifact and release details
  are in `docs/VERIFICATION.md`.
- **No tuning on held-out data:** presets are frozen unchanged from Phase 3
  (only the clock-safety fix changed time behavior). The held-out human
  metrics were inspected once after freeze and did not drive changes. This
  means the report measures the honest frozen behavior, including weak
  metrics, rather than a tuned fit.
- **Sample sizes:** 1+0 level matches are 24 (or 8) games each; style matches
  are 20–24 games; 3+2 and 5+3 ladders are 4 games/level (32 games each).
  Confidence intervals are wide and small differences should not be
  over-interpreted. Round-robin mean-field logistic ratings did not converge,
  so pair scores and overall scores are primary.
- **Anchor calibration:** Stockfish `UCI_LimitStrength`/`UCI_Elo` anchors are
  not reliable absolute Elo benchmarks (anchor links show large gaps:
  SF1320−SF1600 = −417 Elo, SF1600−SF2000 = −255 Elo at these game counts and
  TC). Reported level Elo differences are relative to these anchors only.
- **Human benchmark caveats:** only the 1400–1600 and 1600–1800 rating bands
  were sampled (200 positions each) while the engine level targets span
  roughly 800–1900 Elo, so per-level target-cohort matching cannot be assessed
  for L1–L3 or L7–L8; one move per game; positions from online rated games
  with 124/400 time-forfeit terminations and mostly fast time controls; online
  ratings are not club ratings; Stockfish depth 10 is a reference, not ground
  truth; the 6 endgame positions are too few for endgame-specific conclusions;
  band splits (200 positions each) limit per-band precision.
- **Complexity/human comparison:** human blunder rates by complexity use the
  engine's per-position complexity buckets, so they are matched to the
  engine's own decision difficulty; they are not an independent human
  complexity label.
- **`1+0` limitations:** the conservative 200 ms safety margin + zero-budget
  fallback is a deliberate clock-safety trade-off. Positive clock margins and
  zero time losses are verified on this machine and these games, not a proof
  against every possible OS stall or GUI clock convention. Phase 5 added 1,000
  fixed-limit and 200 clocked self-play games with zero anomalies or
  probability issues and zero clocked time losses (worst own-clock margin
  240 ms), plus malformed-input fuzzing; these remain single-machine samples,
  not exhaustive proof (details in `docs/VERIFICATION.md`).
- **Phase 5 scope:** Phase 5 fixed six audit findings, added audit-fix
  regression tests and a UCI edge-case test, fuzzed malformed input, ran the
  soak/self-play checks, and added deterministic release packaging
  (`tools/package_release.py`, exercised locally for win64 and in CI for
  win64/linux-x64). It then initialized a local git repository, pushed the
  commit + annotated `v1.0.0` tag to GitHub `3spitball/Nesolagus`, made the
  repository public, and published the `v1.0.0` GitHub Release from the
  tag-triggered CI run; all four jobs passed (Linux GCC/Clang Release, Windows
  MSVC Release, and Linux ASan+UBSan), with linux-x64 and win64 archives
  verified and attached with `.sha256` checksums. It did
  not re-tune the frozen presets or run new human evaluation, so every
  calibration number above remains a Phase 4 measurement. Phase 5 changed
  `src/uci.cpp`, `src/search.cpp`, `src/board.cpp`, tests, docs, and dev
  tooling; the Phase 4 hash table's `src/presets.hpp`, `src/time.cpp`,
  `src/time.hpp`, and repository `build/nesolagus.exe` hashes still match,
  while `src/uci.cpp` now hashes to
  `5A28821ED3BCF92C33F374EC3882FD283980595D2C70FFDD98D6BA8B01219C61`.
  The UCI `id name`/`--version` string remains `Nesolagus 0.1.0` because
  `src/presets.hpp` stays frozen for evidence; the release packages are
  labeled v1.0.0.

## 11. Reproducibility Notes

All tooling lives in `tools/` and writes outside the repository by default.
Representative commands (run from the repository root with the dev Python
environment; engine specs shown in `tools/match.py --help`):

```text
# 1+0 round-robin (8 levels, 20 games/pair, 4 concurrent)
python tools/match.py --mode round-robin --tc 1+0 --games 20 --maxmoves 120 \
  --concurrency 4 --cutechess <cutechess-cli> --out-dir <temp-out> \
  --engine "<spec L1>" ... --engine "<spec L8>"

# Gauntlet / ladder against an anchor
python tools/match.py --mode gauntlet --tc 1+0 --games 24 --maxmoves 120 \
  --concurrency 2 --cutechess <cutechess-cli> --out-dir <temp-out> \
  --engine "<nesolagus spec L8>" --opponent "<Stockfish limited spec>"

# Clocked self-play
python tools/selfplay.py --mode clocked --tc 1+0 --games 20 --maxmoves 120 \
  --concurrency 4 --cutechess <cutechess-cli> --out-dir <temp-out> \
  --level 6 --style Balanced --hash-mb 8 --move-overhead-ms 30

# Held-out human benchmark (temporary data; never commit)
python tools/human_eval.py extract --source <lichess-2014-12.pgn.zst> \
  --out <temp>/positions.json --seed 202412 --per-band 200 \
  --bands 1400:1600,1600:1800 --min-ply 12 --max-ply 60
python tools/human_eval.py evaluate --positions <temp>/positions.json \
  --out-dir <temp>/eval --engine build/nesolagus.exe \
  --levels 1,2,3,4,5,6,7,8 --styles Balanced --movetime-ms 200 \
  --seed 12345 --hash-mb 8 --move-overhead-ms 30 \
  --stockfish <stockfish.exe> --sf-depth 10 --sf-threads 1 --sf-hash-mb 16
```

Match/benchmark outputs and the benchmark data are intentionally not committed.
The test suite remains runnable with `ctest --test-dir build --output-on-failure`
(Release locally 8/8); `tools/human_eval.py evaluate --resume` reuses per-level
JSON when config and positions signature match.
