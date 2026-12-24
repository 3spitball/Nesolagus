# Nesolagus — Lightweight Human-Like Chess Engine Plan

## 1. Vision

**Nesolagus** is a small, dependency-free UCI chess engine that plays plausible club-level chess: sensible plans, recognizable openings, consistent style, natural thinking times, and rating-calibrated mistakes. It should feel like a human opponent rather than a weak engine choosing noisy moves.

The core idea is to keep the chess machinery lightweight and handcrafted, and put the "human" behavior in three places: **move selection**, **error modeling**, and **time management**.

**Proposed v1 targets**

| Property | Target |
| --- | --- |
| Strength | 8 levels, roughly 800–1900 estimated Elo; default around 1500–1600 |
| Size | Single native binary, ≤ 2 MB stripped, no third-party runtime dependencies |
| Memory | ≤ 32 MB typical RSS (16 MB default transposition table) |
| Speed | ≥ 200k nodes/sec on a reference desktop machine |
| Compatibility | UCI in common GUIs, `cutechess-cli` |
| Stability | No crashes, illegal moves, or time losses in long self-play runs |

These Elo figures are working targets. Engine-anchor and human-cohort estimates are only approximations of human rating.

---

## 2. What "Human-Like" Means

"Human-like" is a behavioral requirement, not just "weakened Stockfish." v1 is designed around five properties:

1. **Plausible moves.** Every move should come from a comprehensible plan or tactical idea. Random legal moves are never the error mechanism.
2. **Calibrated mistakes.** Blunder rate and error size should match the selected rating band. Mistakes should correlate with position complexity and clock pressure, and should look like tempting miscalculations rather than arbitrary noise.
3. **Consistent style.** A style (solid, balanced, aggressive) expresses stable preferences across the whole game, not random per-move flavor.
4. **Natural time use.** Fast in book and forced positions, slower in sharp or uncertain ones, with jitter and visible pressure on a low clock — while never flagging.
5. **Variety and openings.** Human opening lines, weighted choices at book branches, and varied play from identical starting positions.

**Non-goals for v1:** maximizing Elo, competing with top engines, neural networks/NNUE, cloud evaluation, tablebases, pondering, Chess960, multi-threading, a GUI, in-engine commentary, or an online-play bot.

**Key stance:** handcrafted search and evaluation are sufficient because the engine does not need superhuman strength. Avoiding tablebases and deep tactical search is also what keeps its vision human.

---

## 3. Assumptions and Recommended Stack

- Greenfield project, currently an empty workspace; one developer.
- **Language:** C++17. Build with CMake (≥ 3.20). No third-party runtime dependencies.
- **Dev-only tooling:** Python 3 for calibration, dataset analysis, and match orchestration; optional `python-chess` for protocol tests. Nothing Python is needed to run the engine.
- **Platform:** 64-bit Windows and Linux first; single-threaded.
- **Alternative:** Rust is a fine substitute if preferred. The architecture below is language-agnostic; C++17 is recommended mainly for small binaries, simple tooling, and easy UCI integration.

---

## 4. Architecture

### 4.1 Core chess module

- **Board:** 0x88 mailbox representation with piece lists, castling rights, en passant square, halfmove clock, and move counters. Chosen over bitboards because it is compact, easy to verify, and fast enough for the target node rate; bitboards remain an optimization option if benchmarks miss budget.
- **Moves:** 16-bit move encoding with flags for captures, en passant, castling, and promotion.
- **Legality:** Generate pseudo-legal moves, make the move, and reject moves that leave the own king in check. Include full support for castling through check, en passant pins, promotions, and underpromotions.
- **State handling:** Make/unmake with an undo stack; Zobrist hashing for repetition detection and transposition tables.
- **Draw rules:** Stalemate, checkmate, insufficient material, threefold repetition, and fifty-move rule must be handled correctly inside search.
- **Formats:** FEN parsing/serialization, UCI move parsing/formatting; SAN optional (tests/docs only).

### 4.2 Search module

A conventional but deliberately modest single-threaded search:

- Iterative-deepening negamax with alpha-beta pruning and principal variation search.
- Quiescence search for captures and promotions, with stand-pat and delta pruning.
- Transposition table: 16 MB default, configurable 4–64 MB; Zobrist-keyed with generation/age replacement.
- Move ordering: transposition move, MVV-LVA, killers, history heuristic.
- Check extension and basic mate-distance pruning.
- Null-move pruning is optional and can be disabled if it makes the engine tactically superhuman at its strength band. Keep the search selective enough to miss things humans miss, not so deep that it never blunders at low levels.
- Hard node/time checks inside search so `stop` and clock deadlines are honored promptly.

### 4.3 Evaluation module

Tapered evaluation (midgame/endgame interpolation) in centipawns, with a printable breakdown for debugging:

- Material values and piece-square tables.
- Mobility, bishop pair, rook on open/semi-open files, king safety/pawn shield in the middlegame, king activity in the endgame.
- Pawn structure: doubled, isolated, passed pawns; basic pawn races and promotion awareness.
- Tempo.
- Style modifiers on top of the base evaluation (see 4.5).

No learned weights, no NNUE, no external evaluation files. All terms should be explainable and testable.

### 4.4 Human move-selection layer

This is the distinguishing component and sits at the root of search.

1. **Candidate generation.** Iterative deepening produces root moves with scores. Collect the top candidates and keep their search diagnostics.
2. **Perceived score.** For each candidate, compute `perceived = search_score + style_bias + sampled_noise`. Noise magnitude depends on level, complexity, and clock pressure; it is seeded for reproducible tests.
3. **Shortlist and sampling.** Keep candidates within a level-dependent margin of the best perceived score and sample with a softmax whose temperature depends on level and clock. Better moves remain more likely; choices vary between games.
4. **Mistake channel.** With probability `p_mistake(level, complexity, time_pressure)`, widen the choice to "tempting" moves: moves that look good at shallow depth or with the noisy evaluation but lose material or position under clean, deeper search. This models human calculation error far better than picking uniformly from legal moves. Cap and tune this probability per level; lower levels should make more and larger errors, not bizarre ones.
5. **Complexity estimate.** Blend legal move count, number of captures/checks, gap between best and second-best move, and score swing across iterative-deepening iterations. Complexity increases thinking time and mistake probability.
6. **Consistency.** Style biases apply inside the same perceived-score function, so an aggressive profile consistently values initiative and king attack in both good moves and mistakes.

Logging each root decision (perceived scores, actual deeper score, shortlist, sampled move, flags) is required for calibration and debugging.

### 4.5 Levels, style, and time

- **Levels 1–8:** presets over a small number of tunable values: time/depth budget, candidate margin, softmax temperature, mistake probability/severity, and evaluation noise. Target points from about 800 to 1900 estimated Elo, default level 6 (~1500–1600). Only parameters change between levels; the code path is identical.
- **Styles:** Balanced (default), Solid, and Aggressive in v1. Solid values material safety, trades, structure, and king safety; Aggressive values initiative, piece activity, king attacks, and pawn advances. A Romantic/gambit style is a post-v1 extension.
- **Time management:**
  - Instant reply for book/forced moves.
  - Base allocation from remaining time, increment, and `movestogo`.
  - Complexity/uncertainty bonus and optional small jitter.
  - Low-time mode: shallower search, higher mistake/temperature settings, strict reserve.
  - Hard deadline = `min(planned_time, remaining_time − reserve)`; reserve includes a configurable `MoveOverhead` option and a safety margin. The engine must never exceed the clock.
- **Opening book:** 30–80 hand-curated human lines (8–10 plies max) covering common club openings, with branch weights for variety. Stored as a small text file and validated in tests. No engine-generated opening novelty. Out of book by move 5–6.
- **Endgames:** No tablebases. Basic endgame evaluation (passed pawns, king activity, rook activity) plus search for mates. This preserves human conversion and mistakes.

### 4.6 UCI interface

- **Commands:** `uci`, `isready`, `ucinewgame`, `position` (startpos/FEN + moves), `go`, `stop`, `quit`, plus `setoption`.
- **Go modes:** `wtime`, `btime`, `winc`, `binc`, `movestogo`, `movetime`, `depth`, `nodes`, `infinite`; optional `searchmoves`. No `ponder` in v1.
- **Options:** `Level` (1–8), `Style` (Balanced/Solid/Aggressive), `Hash` (4–64 MB), `MoveOverhead` (ms, default suitable for online play), `OwnBook` (on/off), `Seed` (0 = varied, nonzero = deterministic at fixed depth/nodes).
- **Output:** standard `info` lines with depth, seldepth, score (`cp`/`mate`), nodes, nps, time, and PV; always end `go` with exactly one legal `bestmove`, including on `stop` or forced moves.
- **Honesty about timing:** deterministic replay is guaranteed for fixed depth/nodes with a fixed seed, not for wall-clock games.
- **Scope:** standard chess only. Ignore unknown commands defensively; never crash on malformed input.

---

## 5. Proposed Repository Layout

```text
Nesolagus/
  CMakeLists.txt
  README.md
  docs/
    DESIGN.md
    HUMANLIKENESS.md        # metrics, benchmark method, calibration report
  src/
    main.cpp                # CLI entry point and UCI loop
    uci.hpp / uci.cpp
    board.hpp / board.cpp   # 0x88 board, FEN, make/unmake, legality, Zobrist
    movegen.hpp / movegen.cpp
    eval.hpp / eval.cpp
    search.hpp / search.cpp
    select.hpp / select.cpp # candidates, noise, mistake model, style
    time.hpp / time.cpp
    book.hpp / book.cpp
    presets.hpp             # levels, styles, tunable defaults
  data/
    book.txt
  tests/
    perft.cpp
    test_board.cpp
    test_search.cpp
    test_select.cpp
    test_uci.cpp
  tools/                    # dev-only Python; not shipped in the binary
    selfplay.py
    match.py
    human_eval.py
```

Exact file boundaries can be simplified during implementation; the separation between core chess, search, and the human layer should remain.

---

## 6. Milestones

Effort assumes one developer and is approximate: about **3–5 focused weeks** total.

### Phase 0 — Foundations (1–2 days)

Set up CMake, the binary entry point, a minimal test runner, CI for Windows and Linux, and the UCI loop with `uci`/`isready`/`quit`.

**Exit:** builds cleanly on both platforms; UCI handshake works with a scripted client; decisions in this plan are confirmed.

### Phase 1 — Rules and Correctness (3–5 days)

Implement board, FEN, move generation, make/unmake, Zobrist hashing, draw rules, and the perft test suite.

**Exit:**
- Standard perft suite passes, including startpos depth 5 (4,865,609), Kiwipete depth 4 (4,085,603), and positions 3–6 at depth 4.
- Randomized make/unmake, hash restore, and FEN round-trip tests pass.
- Sanitizer runs are clean; legality cross-checks against a reference library are clean.

### Phase 2 — Search, Evaluation, and Baseline UCI (4–6 days)

Implement iterative-deepening alpha-beta, quiescence, transposition table, move ordering, base evaluation, time allocation, and full `go` handling.

**Exit:**
- Finds forced mates in a mate-in-2/3 suite.
- Plays complete legal games through `cutechess-cli`/`python-chess`; never flags in clocked test games.
- Beats a random mover essentially 100% and a basic material-only engine decisively.
- Meets the node-rate and memory budgets.

### Phase 3 — Human Layer v1 (5–8 days)

Add candidate scoring, softmax selection, mistake channel, complexity estimation, style profiles, level presets, opening book, and decision logging.

**Exit:**
- All 8 levels play distinct, stable games; strength ordering is sensible.
- No random-legal-move fallback; mistakes trace to the temptation/shortlist mechanism.
- Clocked games show varied thinking times and no time losses.
- Book lines are legal and fully validated.

### Phase 4 — Calibration and Validation (5–8 days)

Build the match/self-play harness and human-move benchmark. Tune level parameters, mistake probabilities, style weights, and time behavior. Freeze presets and write `docs/HUMANLIKENESS.md`.

**Exit:** metrics in Section 7 are measured against held-out data and reported with confidence intervals; v1 presets are frozen.

### Phase 5 — Hardening and Release (3–4 days)

Long self-play soak, malformed-input fuzzing, UCI edge cases (`stop` during search, `infinite`, tiny clocks, `movestogo`), performance cleanup, packaging, README, license, and v1.0 tag.

**Exit:** definition of done below is met and reproducible release builds exist for Windows and Linux x64.

---

## 7. Test and Calibration Strategy

### 7.1 Correctness and robustness

- Perft suite and unit tests for FEN, Zobrist, castling, en passant, promotions, and draw rules.
- Differential legality checks against a reference implementation during development only.
- UCI protocol tests: every `go` mode, stop timing, forced moves, option changes, unknown commands, and `quit` while searching.
- Property tests: random playouts with make/unmake and hash invariants; book legality; time allocator never exceeds its computed reserve.
- Self-play soak of at least 1,000 games across levels and time controls; zero crashes, illegal moves, or time losses.

### 7.2 Strength calibration

- Round-robin and gauntlet matches against anchors: random mover, material-only baseline, and limited-strength Stockfish (or similar) at multiple settings. Optional external check against Maia/Lichess bots if licenses and setup permit.
- Report estimated ratings with error bars; require ordered level estimates and no time-control pathologies.
- Run at 1+0, 3+2, and 5+3 to catch clock-dependent strength collapse.

### 7.3 Human-likeness validation

Use a held-out benchmark of positions from human games in the target rating bands (e.g., 1400–1600 and 1600–1800), one position per game, skipping forced positions and very early opening moves. Human datasets must be license-checked and are never shipped.

Compare each level against its target cohort on:

- **Move agreement:** top-1 and top-3 agreement with human moves; tune to be close to the cohort, not to maximize agreement at all costs.
- **Blunder profile:** fraction of moves losing ≥ 200 cp at a clean reference depth, broken down by phase and complexity bucket. Target within a few percentage points of the human cohort, with errors increasing in sharp/low-time positions rather than uniformly.
- **Decision distribution:** calibration of the engine's stochastic policy (negative log-likelihood / rank distribution), so it is not merely "occasionally bad" but human-like in how often and how far it deviates.
- **Variety and timing:** distinct opening lines across 20 games from the same start position; no single line dominating; book moves are fast; thinking time rises with complexity.

**Blind sanity test:** have club-level players classify short games or paired positions as human or engine. Aim for the default level to be judged human more often than chance (≥ 55%); treat this as directional evidence, not proof.

Targets should be finalized in Phase 4 after baseline measurements. Do not tune on the held-out split.

---

## 8. Definition of Done for v1

- All correctness suites pass; 1,000-game soak shows zero crashes, illegal moves, or time losses.
- UCI works in at least two GUIs/clients, including protocol edge cases.
- Eight level presets and three styles ship with measured strength evidence and ordered levels.
- Held-out human-likeness report is published, including any failed or weak metrics.
- Release binary ≤ 2 MB stripped, typical RSS ≤ 32 MB at default hash, startup < 50 ms, ≥ 200k nps on the reference machine, no network code.
- README covers build, UCI usage, options, level guidance, and known limitations; license is included for code and all shipped data.

---

## 9. Risks and Mitigations

| Risk | Mitigation |
| --- | --- |
| "Human-like" collapses into random-feeling moves | Temptation-based errors, style-consistent scoring, and held-out human-likeness metrics; never use uniform random moves |
| Strength and human-likeness fight each other | Treat level (strength) and style (preferences) as separate controls; evaluate both axes |
| Overfitting the benchmark | Hold-out split, multiple rating bands, multiple time controls, report confidence intervals |
| Time losses online | Hard reserve + `MoveOverhead`, node/time checks inside search, clock-edge tests at 1+0 and tiny remaining time |
| Rules or search bugs at rare positions | Exhaustive perft, randomized invariants, differential testing, sanitizer builds |
| Engine becomes tactically superhuman at high levels | Cap depth/selectivity, no tablebases, keep extensions modest, validate blunder profile at every level |
| Scope creep | Explicit non-goals; optional features deferred to post-v1 |
| Data or book licensing | Hand-author book lines or use verified public-domain/CC0 material; do not ship external datasets |

---

## 10. Post-v1 Ideas

Only after v1 is validated: optional Syzygy probing (off by default), pondering, Chess960, a WASM build for a web demo, an "explain this move" view generated from evaluation features, additional style packs, a larger weighted human opening book, and human clock profiles (e.g., slow league player vs. blitz player).

---

## 11. Decisions to Confirm Before Phase 0

1. **Language:** C++17 (recommended) or Rust?
2. **Strength range:** 800–1900 with default around 1500–1600 — does that match the intended audience?
3. **Primary use:** local GUIs, `cutechess-cli`, and/or Lichess bots? This sets the default `MoveOverhead` and test matrix.
4. **License:** MIT/Apache-2.0/other, and permission to use public human-game datasets for offline calibration.
5. **Human testing:** is a small blind test with club players available, or should human-likeness rely on offline metrics only?

Once these are settled, Phase 0 can begin immediately.
