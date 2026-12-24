# Nesolagus Design Notes

This document records the architecture, rule semantics, search/evaluation
behavior, human move-selection layer, time management, and testing strategy of
Nesolagus. It reflects the current tree; release-scoped evidence lives in
`docs/HUMANLIKENESS.md` (v1.0.0 calibration report), `docs/VERIFICATION.md`
(recorded local/CI verification and historical logs), and `docs/CHANGELOG.md`
(release notes). The post-v1.0.0 roadmap is `PLAN.md`.

## Confirmed Decisions

1. **Language:** C++17, CMake ≥ 3.20, no third-party runtime dependencies.
   Dev-only tooling may use Python (e.g., `python-chess` for differential tests).
2. **Strength range:** 8 levels targeting roughly 800–1900 estimated Elo,
   default level 6 (~1500–1600).
3. **Primary use:** local GUIs and `cutechess-cli`; default `MoveOverhead` 30 ms.
4. **License:** MIT (copyright 2026 Nesolagus developers; see `LICENSE`). No
   external data is shipped.
5. **Calibration data:** public human-game datasets may be used offline for
   Phase 4 calibration after license checks, and are never committed or shipped.
   Phase 4 used the CC0 Lichess `2014-12` standard-games database offline only.
6. **Human validation:** offline metrics only; no blind club-player test was
   run or planned (Phase 0 decision).
7. **Frozen v1.0 presets:** ship the frozen Phase 4 presets unchanged. Weak or
   failed calibration metrics stay disclosed in `docs/HUMANLIKENESS.md`; Phase 5
   does not re-tune the presets on the held-out benchmark or run further human
   evaluation.
8. **Phase 5 hardening:** fix the six post-Phase-4 audit findings without
   changing `src/presets.hpp` or the repository `build/nesolagus.exe` evidence
   binary; ship hardened current-source release packages (Linux x64 tar.gz and
   Windows x64 zip built and verified in CI, plus the local Windows x64
   package). `src/uci.cpp`, `src/search.cpp`, and `src/board.cpp` changed for
   robustness/rule fixes.

## Core Representation

### Squares and pieces (`src/types.hpp`)

- 0x88 mailbox: square = `rank * 16 + file`, `a1 = 0`, `h8 = 119`. Off-board
  squares satisfy `(sq & 0x88) != 0`, so bounds checks are a single mask.
- `Piece` encodes color and type in 0..11 (`W_PAWN`..`B_KING`), `NO_PIECE = 12`.
- Piece lists: `piece_lists_[12]` store up to 16 squares per piece kind, plus
  `piece_index_[128]` for O(1) swap-remove. This supports evaluation and
  endgame logic in later phases and is verified by `Board::is_consistent()`.

### Move encoding

16-bit `Move`:

| Bits | Field |
| --- | --- |
| 0–5 | destination square, packed as `rank * 8 + file` |
| 6–11 | origin square, packed as `rank * 8 + file` |
| 12–13 | promotion piece: 0=N, 1=B, 2=R, 3=Q |
| 14–15 | flag: `NORMAL`, `PROMOTION`, `EN_PASSANT`, `CASTLING` |

Capture status is not stored; it is derived from the board when making the
move. Castling is encoded as the king move (`e1g1`, `e1c1`, ...), matching UCI
notation. `Move(0)` acts as "no move" (`a1a1` is never legal).

### Board state (`src/board.hpp/.cpp`)

- Mailbox array, piece lists, side to move, castling rights (`WHITE_OO`,
  `WHITE_OOO`, `BLACK_OO`, `BLACK_OOO`), en passant target square, halfmove
  clock, fullmove number.
- Incremental Zobrist key (deterministic SplitMix64-seeded tables): piece
  placement, side to move, castling rights (including index 0), and the en
  passant file only when the side to move has a legal en passant capture. The
  `ep_square_` itself is kept for FEN and move generation, so a target square
  nobody can capture on does not make two otherwise identical positions
  different.
- Undo stack stores previous castling rights, ep square, halfmove/fullmove
  counters, key, and captured piece. `position_keys_` stores the key after every
  position (including the initial FEN position) for repetition detection.
- `compute_hash()` recomputes the key from scratch; tests and
  `is_consistent()` compare it with the incremental key after every random make.

### FEN (`set_fen` / `fen`)

- Accepts 4–6 fields (halfmove defaults to 0, fullmove to 1).
- Validates: 8 ranks × 8 files, valid piece chars, ≤16 pieces per side, ≤8
  pawns per side, no pawns on ranks 1/8, exactly one king per side, side
  `w`/`b`, castling chars in `KQkq` or `-` with no duplicates, ep square valid
  and on the correct rank for the side to move (rank 6 for White to move, rank
  3 for Black) and empty, non-negative numeric counters, no trailing fields.
  Each claimed castling right also requires that side's king on e1/e8 and the
  corresponding rook on h1/a1 or h8/a8.
- On failure the board is unchanged. Serialization is canonical and
  round-trips every suite position.

## Move Generation and Legality (`src/movegen.*`)

- Pseudo-legal generation supports three modes: all moves, captures (+ en
  passant + promotions), and quiets. Search/quiescence will reuse these modes.
- Castling is generated only when rights exist, king and rook are on their
  home squares, intervening squares are empty, and the king's start, transit,
  and destination squares are not attacked.
- En passant requires the target square to equal the current ep square, the
  destination to be empty, and an enemy pawn to sit behind the target.
- Legality: make the pseudo-legal move, reject if the moving side's king is in
  check, then unmake. This handles pins and en passant discovered checks
  uniformly.
- `for_each_legal_move()` keeps a legal move applied while its callback runs
  (one make/unmake per candidate) for search hot paths;
  `generate_legal_moves()` returns a list for cold callers such as UCI parsing
  and debugging.
- `parse_uci_move` lowercases/trims input and matches against generated legal
  moves; it accepts no illegal or syntactically invalid moves.

## Draw and Termination Semantics

- `in_check(color)`: attack test on the king square (pawn, knight, king,
  bishop/rook/queen rays).
- `repetition_count()`: counts occurrences of the current key scanning back at
  most `halfmove_clock_` plies through `position_keys_`, stepping by 2 plies:
  the key includes the side to move, which flips every ply, so only even
  offsets can match. The key also includes an en passant file only when a
  legal en passant capture exists, matching FIDE position identity rules.
- `has_repetition()`: early-exit helper equivalent to
  `repetition_count() >= 2` (same even-offset scan and bound), used by search
  so it stops at the first earlier occurrence instead of counting all of them.
- `is_draw_by_repetition()`: threefold (`repetition_count() >= 3`), claimable
  under FIDE rules. Search treats the second occurrence of a position as a
  draw at ply > 0 (with a `halfmove_clock >= 4` guard, via
  `has_repetition()`) to avoid repetitions; the board API keeps exposing the
  raw count for threefold claims.
- `is_fifty_move_draw()`: `halfmove_clock_ >= 100`. Inside search, checkmate on
  the 100th halfmove takes precedence over the fifty-move draw.
- `is_insufficient_material()`: K vs K, K+minor vs K, or any position with no
  pawns, rooks, queens or knights where all bishops are on same-colored
  squares (including K+B vs K+B and two same-colored bishops). K+NN vs K is
  not treated as automatic draw (mate is possible, though not forceable),
  matching common engine practice.
- `is_draw()` combines fifty-move, threefold, and insufficient material.
  Stalemate and checkmate are determined by generating legal moves
  (`legal.count == 0` with `in_check` true/false respectively).

## Evaluation (`src/eval.*`)

Evaluation is a tapered, handcrafted score in centipawns returned from the
side to move's perspective. Every term is explainable and exposed through
`EvalBreakdown` plus the one-line `format_eval_breakdown()` helper (all
breakdown terms are White-perspective; `score` matches `evaluate()`).

- **Taper:** phase counts knights/bishops as 1, rooks as 2, queens as 4, capped
  at 24 (full middlegame material). Tapered score is
  `(mg * phase + eg * (24 - phase)) / 24`.
- **Material:** MG `{100, 320, 330, 500, 900}`, EG `{120, 320, 340, 520, 940}`
  for P/N/B/R/Q; kings are worth 0.
- **Piece-square tables:** separate MG and EG 64-entry tables, written from
  White's viewpoint with rank 8 first. White indexes with `sq64 ^ 56`, Black
  with `sq64` directly (mirrored). The EG king table rewards centralization,
  providing king activity in the endgame; the MG king table rewards shelter.
- **Mobility:** per pseudo-move target (empty or enemy-occupied): knight
  4 MG / 3 EG, bishop 3 / 4, rook 2 / 3, queen 1 / 1.
- **Bishop pair:** +30 MG / +45 EG when a side has at least two bishops.
- **Rook files:** +15 MG / +10 EG on an open file (no own or enemy pawns),
  +8 / +5 on a semi-open file (no own pawns, enemy pawns present).
- **King shield (MG only):** for each of the three files around the own king,
  +12 for an own pawn one rank ahead, +6 for one two ranks ahead, else -8.
- **Pawns:** doubled pawns -12 MG / -20 EG per extra pawn on a file; isolated
  pawns -15 / -20 per pawn with no friendly pawn on adjacent files; passed
  pawns (no enemy pawn on the same or adjacent file ahead) get rank bonuses:
  MG `{0, 5, 10, 20, 35, 60, 100, 0}`, EG `{0, 10, 20, 35, 60, 100, 160, 0}`
  indexed by relative rank 0..7. Combined with the pawn PST this covers basic
  pawn races and promotion awareness.
- **Tempo:** +10 for the side to move, added after tapering.
- `evaluate(board, &breakdown)` computes all terms in a single pass (with
  separate mobility/pawn passes) and returns `score` from the side to move's
  perspective; `format_eval_breakdown(board)` prints total, tapered, phase,
  every term, tempo, and mg/eg scores.

The base evaluation is style-neutral. Style profiles are applied in the
selection layer (`src/select.*`) as a per-move bias derived from the same
evaluation terms (see "Style Bias" below).

## Search (`src/search.*`)

`Searcher` is a single-threaded iterative-deepening searcher over the current
`Board`. `search(board, limits, stop, on_info)` returns `SearchResult`
(`best_move`, `score`, `depth`, `seldepth`, `nodes`, `time_ms`, `pv`,
`stopped`, `candidates`, `iteration_scores`). Cancellation is cooperative
through an atomic flag; a node limit and hard/soft time budgets are optional.

- **Root / iterative deepening:** legal root moves come from
  `generate_legal_moves()`; a non-empty `searchmoves` subset restricts them.
  Depths run 1..64 (or the `depth` limit). The root TT move is moved to the
  front initially, and the previous iteration's scores order the root stably
  (descending). Each iteration calls the root candidate loop over every root
  move and then stores diagnostics. A triangular PV table (`kMaxPly = 64`)
  yields the reported `pv` for the last completed iteration.
- **Exact root candidate scoring:** on every iteration, every root move is
  scored independently with an open window:

  `score(move) = -negamax(board_after(move), depth - 1, -kInfinity, +kInfinity, 1)`

  Alpha-beta/PVS still runs inside each subtree; only the root move score is
  open-window. This was chosen after a PVS/null-window root was found to return
  only bounds for non-first root moves: tied shallow bounds broke candidate
  diagnostics everywhere, and near mate the null-window probes collapsed scores
  near `kMateScore`. With exact root scores, mate-in-1 reports all 29,999-type
  scores correctly and candidate ordering/shortlists are meaningful. The cost
  versus a PVS root is real: startpos depth 6 went from 69,133 nodes / 26 ms
  with a PVS root to 430,903 nodes / ~168 ms; Italian depth 6 is ~3.06M nodes /
  ~1.49 s;
  a representative middlegame depth 6 is ~2.49M nodes / ~1.13 s. The roughly 6×
  startpos overhead is accepted for Phase 3 diagnostics and calibration; the
  qsearch stalemate handling below adds roughly 13–14% time versus the pre-fix
  search.
- **Candidate diagnostics (`SearchResult` / `RootCandidate`):** after each
  completed iteration `RootCandidate` entries are rebuilt for all searched
  root moves and sorted stable-descending by deep score: `move`, `score` (deep
  score from this iteration), `shallow_score` (last score from depth 1 or 2,
  used by the temptation channel), `shallow_depth` (0 if never shallow
  searched), and `depth` (the completed iteration depth). `iteration_scores`
  receives the best root score after every completed depth for the complexity
  swing term. `result.best_move` is the first root move with the maximum score
  (ties keep the sorted order). If an iteration is interrupted by `stop` or a
  limit, the partial root scores are discarded and `candidates` remains the
  snapshot from the last completed iteration.
- **Clock partial depth-1 retention:** when `SearchLimits::keep_partial_first`
  is true (UCI sets it only for clock-mode searches, not `movetime`) and the
  hard time deadline interrupts the depth-1 root loop after at least one root
  move finished, those completed root moves are kept with their real scores,
  sorted stable-descending, and reported as `candidates` (`depth = 1`,
  `shallow_depth = 1`, `shallow_score == score`, `best_move = candidates[0]`,
  `score = candidates[0].score`, and one iteration score). The partial block
  does not emit an `info` depth line; only fully completed iterations do.
  Fixed depth/nodes/movetime/infinite searches, external `stop`, and node
  limits never retain partial depth-1 scores.
- **Stop before depth 1:** if no iteration completes and no partial clock
  depth-1 candidates were retained (e.g. `go nodes 1`, immediate `stop`, or a
  clock deadline before any root move finished), `candidates` and
  `iteration_scores` are empty and `best_move` is the legal root fallback (the
  first root move, or the TT move if it was moved to the front). UCI selection
  treats this as `fallback=1`.
- **Negamax/PVS:** alpha-beta with null-window probes for non-first legal
  moves and a full-window re-search when a probe lands between alpha and beta.
  Scores are centipawns from the side to move.
- **Mates and pruning:** mate scores are `+(kMateScore - ply)` for a side to
  move that mates and `-(kMateScore - ply)` when mated, with
  `kMateScore = 30000`. `mate_distance_moves()` converts to signed moves
  (`+N` mating in N, `-N` mated in N, using `(plies + 1) / 2` and
  `kMateThreshold = 30000 - 256`). Mate-distance pruning narrows alpha/beta at
  every negamax node. An in-check node is extended by one ply (while
  `ply + 1 < 64`).
- **Draw/terminal handling inside search:** `in_check` is computed once per
  negamax node and reused for fifty-move and extension handling. At ply > 0,
  insufficient material and the fifty-move rule (`halfmove_clock >= 100`)
  return 0, except that a side to move in check with no legal move is
  checkmated (so mate on the 100th halfmove counts). Repetition returns 0 when
  `halfmove_clock >= 4` and `has_repetition()` is true (equivalent to
  `repetition_count() >= 2`, with early exit), at negamax nodes and in
  quiescence when `ply > 0`. No legal move returns mate or stalemate 0 in both
  negamax and quiescence. At ply 0, legal root moves are always produced.
- **Quiescence:** without check, a stand-pat score cuts off at beta, raises
  alpha, and initializes the best score; only captures (including en passant)
  and promotions are generated. A stalemated side has no captures or
  promotions, so the stand-pat beta-cutoff path checks `has_legal_move(board)`
  and returns exact 0 when stalemated, and after the capture loop
  `legal_count == 0 && !has_legal_move(board)` likewise returns 0 instead of
  the static stand-pat score. Those are the only added legality scans: a
  searched capture (legal_count > 0) never triggers the post-loop scan. Delta
  pruning skips a capture/promotion when
  `stand_pat + optimistic_gain + 200 <= alpha`. In check, all evasions are
  searched, stand-pat/delta pruning are disabled, and no legal evasion returns
  a mate score. Ply 64 falls back to static evaluation.
- **Transposition table:** power-of-two entries fitting the configured 4–64 MB
  (default 16 MB = 1,048,576 entries). Each 16-byte entry holds the full 64-bit
  Zobrist key, 16-bit score, 16-bit depth, bound (NONE/UPPER/LOWER/EXACT),
  8-bit generation, and a 16-bit move. Probe requires matching key and
  sufficient depth, then applies bound cutoffs; mate scores are adjusted by ply
  on store/probe. Replacement prefers matching keys when deeper or from the
  current generation; otherwise empty, stale-generation, or deeper entries are
  replaced. The generation increments per search and wraps modulo 256; the
  table is cleared by `set_hash_mb()` (clamped, vector swapped so resizing down
  releases memory) and `clear()`. Because TT entries carry no halfmove-clock
  context, root and negamax probes/stores are skipped when `halfmove_clock >=
  80`, preventing cached scores from leaking across the fifty-move boundary.
- **Move ordering:** TT move > captures/en passant (MVV-LVA using
  `{100, 320, 330, 500, 900, 10000}`) > promotions (promoted-piece value) >
  two killer slots per ply > history for the moving color. Killers and history
  reset at the start of each search; quiet beta cutoffs update killer slots and
  add `depth * depth` to history, capped at 650000.
- **Limits/stop:** cooperative stop is checked at every node. The node limit
  stops before incrementing past the limit. The hard deadline is checked every
  64 nodes and sets `deadline_stop_` only when the time deadline itself fired
  (distinct from external `stop` and node limits, so only a clock cutoff can
  trigger partial depth-1 retention). The soft budget is checked between
  completed iterations (after the first) and prevents starting a new one. When
  the search unwinds after a stop, the best move from the last completed
  iteration is returned (or retained partial candidates in the clock depth-1
  case above). `go` with no
  explicit limit stops at default depth 6. `go infinite` dominates every other
  limit: `Searcher` ignores depth, disables the node limit and hard/soft time
  limits, searches up to the internal 64-ply cap, and if not already stopped
  waits for `stop` before returning. Thus `go infinite depth 2`, `go infinite
  nodes 200`, and `go infinite movetime 10` all keep searching until `stop`.
- **Deliberately deferred:** null-move pruning (optional in PLAN.md §4.2), LMR,
  and aspiration windows are skipped so strength remains modest and predictable.
  No ponder/multithread search.

## Human Move-Selection Layer (`src/select.*`)

The selection layer runs after the search on the same worker thread and turns
`SearchResult` candidates into one legal move plus a diagnostic decision
record. It never picks uniformly from legal moves: every non-book, non-fallback
move is sampled from the candidate set.

### RNG and seeding

- `Rng` is SplitMix64: each `next_u64()` adds `0x9E3779B97F4A7C15` and applies
  the standard mixers. `uniform01()` uses the top 53 bits; `gaussian()` uses
  Box–Muller with a cached spare and clamps `u1` away from zero.
- `mix_seed(seed, value)` is a 64-bit mixing helper. `derive_seed(seed_option,
  board)` returns a deterministic function of `(seed_option, board.key())`
  when `Seed != 0`; when `Seed == 0` it mixes clock entropy, `random_device`
  (in a try/catch fallback) and a per-process atomic counter so every decision
  can vary.
- Each decision owns its RNG (`Rng rng(decision.rng_seed)`); no shared mutable
  random state. A fixed `Seed` with fixed depth/nodes reproduces the full
  decision log and move sequence for a given position.
- RNG draw order inside a selection decision is fixed: first one clamped
  Gaussian per candidate (skipped when mate-locked), then the mistake roll,
  then the softmax pick. The book lookup uses the same seeded RNG before the
  first draw.

### Complexity estimation

`estimate_pre_search_complexity(board)` runs before the search only when a
clock budget is needed (after book lookup misses) on a copy of the board. It
counts legal moves and, for each legal move, whether it is a capture (en
passant or promotion count) and whether it gives check. `scan_tactics` does a
single pseudo-legal generation pass: make each pseudo-legal move, skip it if
the mover's king is in check, otherwise count it as legal and test
`in_check()` for whether it gives check, then unmake. This replaces the old
legal-generation pass plus second make/unmake scan while preserving the same
`legal`/`captures`/`checks` statistics. If legal ≤ 1 it returns 0. Otherwise
with `stats.legal`, `stats.captures`, `stats.checks`:

- `move_term = clamp01((legal - 8) / 24)` (0 at ≤8 legal moves, 1 at ≥32)
- `tactical_term = clamp01((captures + checks) / 6)`
- `check_term = in_check ? 1 : 0`
- pre-search complexity = `clamp01(0.30*move_term + 0.45*tactical_term + 0.25*check_term)`.

`estimate_complexity(board, candidates, iteration_scores)` is computed after
search. It returns 0 only when `legal <= 1 && candidates.size() <= 1`;
otherwise:

- same `move_term`, `tactical_term`, `check_term`;
- `gap_term = 1 - clamp01(|candidates[0].score - candidates[1].score| / 200)`
  when there are at least two candidates, else 0 (a close best/second-best
  decision is more complex);
- `swing_term = clamp01(max_swing / 150)` where `max_swing` is the largest
  absolute difference between consecutive `iteration_scores`;
- complexity = `clamp01(0.22*move_term + 0.28*tactical_term + 0.22*gap_term +
  0.18*swing_term + 0.10*check_term)`.

### Time pressure

`compute_time_pressure(white_to_move, limits)` returns 0 when no clock exists,
otherwise `clamp01(1 - usable_ms / 2000)` where `usable_ms` is `movetime -
MoveOverhead` if `movetime` is set, else the side-to-move's clock minus
`MoveOverhead` (all clamped to ≥ 0). It reaches 1 at zero usable time.
Pressure raises noise, temperature, and mistake probability in the selection
formulas below.

### Style bias

`estimate_style_bias(board, move, style)` returns centipawns clamped to
±60, always 0 for `Balanced`. It evaluates `EvalBreakdown` before and after
making `move` on a copy of the board, takes MG terms from the moving side's
perspective (sign-flipped for Black), and computes deltas `d_material`,
`d_pawns`, `d_king_safety`, `d_mobility`, `d_bishop_pair`, plus whether the
move is a capture, a castle, gives check, the moving piece type, the move's
relative destination rank (`rank` for White, `7 - rank` for Black), and the
number of attacker attacks on the 8 squares around the enemy king after the
move (`ring_attacks`).

- **Solid:** `0.15*d_material + 0.25*d_pawns + 0.22*d_king_safety +
  0.15*d_bishop_pair + (is_capture ? 5 : 0) + (is_castle ? 8 : 0)`.
- **Aggressive:** `0.22*d_mobility + 0.22*d_king_safety + 0.12*d_pawns +
  (gives_check ? 12 : 0) + (is_capture ? 2 : 0) + pawn-advance bonus
  (+4 for relative rank ≥3, another +4 for ≥4, another +4 for ≥5 when the
  moving piece is a pawn) + 3 * ring_attacks`.

The bias is added inside the perceived-score function for every candidate, so
it influences normal shortlist sampling, temptation scores, and mistakes
consistently. `Balanced` leaves base search decisions untouched. Internally,
non-`Balanced` decisions compute one `EvalBreakdown before` for the position
and call `style_bias_with_before()` for each candidate (N+1 evaluations
instead of 2N); public `estimate_style_bias()` computes the same `before` and
returns identical values, and `Balanced` skips pre/post-move evaluations
entirely.

### Selection pipeline (`select_move`)

Inputs: `board`, `SearchResult result`, `SelectionContext` (level, style,
seed, time pressure). If `result.candidates` is empty (stopped before depth 1
or no legal moves), the layer sets `fallback=true`, returns
`result.best_move`, and records a single chosen candidate with
`deep_score = result.score` and `probability = 1.0` when the move is not none;
no noise, sampling, or mistake logic runs.

Otherwise the decision computes:

- `complexity = estimate_complexity(...)`, `pressure = clamp01(input)`.
- `noise_sd_cp = mate_lock ? 0 : preset.noise_cp * (0.70 + 0.60*complexity) *
  (1.0 + 0.80*pressure)`.
- `temperature_cp = preset.temperature_cp * (0.80 + 0.40*complexity) *
  (1.0 + 0.75*pressure)`, raised to at least 1.0; if mate-locked it is capped
  at 4.0 before the floor.
- `mistake_prob = mate_lock ? 0 : min(0.75, preset.mistake_prob * (0.60 +
  0.80*complexity) * (1.0 + 0.60*pressure))`.
- `mistake_severity_cp = preset.mistake_severity_cp`.
- `mate_lock` is true when the best deep score is a winning mate for the side
  to move (`candidates[0].deep_score > kMateThreshold`).

Per candidate (in search order):

1. `style_bias = estimate_style_bias(board, move, style)`.
2. Unless mate-locked, draw `z = clamp(gaussian(), -2.5, 2.5)`; otherwise
   `z = 0`. `noise = lround(z * noise_sd_cp)`.
3. `perceived = deep_score + style_bias + noise`.

Sorting and shortlist:

- Sort candidate indices stable by `perceived` descending; ties by
  `deep_score` descending.
- If mate-locked, shortlist every candidate whose deep score is a winning mate
  with the same `mate_distance_moves()` as the best (shortest winning mates
  only).
- Otherwise shortlist the contiguous sorted prefix whose `perceived >=
  best_perceived - shortlist_margin_cp`. If the prefix were empty, use the
  best-perceived candidate. Shortlisted candidates get flag `S`.

Temptation pool and mistake channel (only when not mate-locked and there are
at least two candidates):

- Every candidate with `loss = best_deep - deep_score` satisfying
  `0 < loss <= mistake_severity_cp` is marked tempting (flag `T`) and enters
  the temptation pool. The pool includes candidates inside or outside the
  shortlist.
- For each tempting candidate, if neither its shallow nor deep score is a mate
  score, `shallow_bonus = max(0, min(shallow_score - deep_score,
  mistake_severity_cp))`; otherwise 0. Its temptation score is `perceived +
  shallow_bonus` (noisy/style-blended score plus credit for having looked
  better at depth 1–2).
- Draw one `uniform01()` as the mistake roll. If the pool is non-empty and
  `roll < mistake_prob`, the active pool is the temptation pool, active scores
  are temptation scores, and temperature is multiplied by 1.25 (`mistake=1`).
  Otherwise the active pool is the shortlist with perceived scores.

Sampling:

- Active scores are converted to softmax weights `exp((score - max_active) /
  temperature)`; non-active candidates keep probability 0. Weights are
  normalized over the active pool (if the total were non-positive, the first
  active candidate gets weight 1).
- Draw `pick = uniform01() * total_weight` and choose the first active
  candidate in pool order whose cumulative weight exceeds `pick`; the last
  active candidate is the fallback if rounding leaves no earlier hit.
- The chosen candidate gets probability > 0 and flag `C`; flags can combine
  (`SC`, `TC`, `STC`). `decision.move` is the chosen candidate's move and
  `decision.mistake_taken` records whether the temptation pool was used.

Mate lock: forced wins never add noise, keep temperature ≤ 4 cp, have zero
mistake probability and an empty temptation pool, and restrict the shortlist
to shortest winning mates. Losing positions (negative mate score for the side
to move) are not mate-locked and follow normal sampling.

### Decision log (`format_decision`)

When `debug on`, UCI emits exactly one line before `bestmove`:

```text
info string decision move=M best=B level=L style=S complexity=C pressure=P
noise_sd=N temp=T mistake_p=M severity=V mistake=0|1 mate_lock=0|1
fallback=0|1 book=0|1 rng=R shortlist=K candidates=[m:d,sh,bias,noise,per,prob,flags;...]
```

(actual output is a single line; shown wrapped here). Formatting: `complexity`,
`pressure`, `mistake_p`, and probabilities use 3 decimals; `noise_sd` and `temp`
use 1 decimal; `severity` and `shortlist` are integers; flags are a string of
`S`/`T`/`C` in that order or `-` when none apply.

Semantics:

- `move=` is the chosen/sampled move (book reply or fallback move when
  applicable).
- `best=` is the search's best root move (`candidates[0].move`, or `none` if
  there are no candidates). It can differ from `move=` because selection may
  sample another shortlisted or tempting candidate.
- Candidate tuple fields are `move:deep_score,shallow_score,style_bias,noise,
  perceived,probability,flags`.
- In normal search decisions only active-pool candidates have positive
  probability; probabilities sum to 1 (to rounding).
- Book decisions (`book=1`) are single-candidate logs: the candidate has flag
  `C`, probability 1.000, all numeric score/noise fields are 0, `shortlist=0`,
  and `best=move=` the book move.
- Fallback decisions (`fallback=1`) are single-candidate logs with flag `C`,
  probability 1.000, `move=best=` the searcher's legal fallback move, and
  `deep_score=result.score`.
- `rng=` is the derived 64-bit seed; changing `Seed` changes it and the
  stochastic decisions. Forced single-move and terminal positions answer
  before a selection decision and emit no decision line.

## Levels, Style, and Presets (`src/presets.hpp`)

`LevelPreset` fields: `max_depth`, `time_factor`, `shortlist_margin_cp`,
`temperature_cp`, `noise_cp`, `mistake_prob`, `mistake_severity_cp`. Only
these parameters change between levels; the code path is identical. The
presets are monotonic (higher levels deeper, longer, tighter shortlist, lower
temperature/noise, lower mistake probability and severity) and unit-tested.

| Level | Target Elo | max_depth | time | margin | temp | noise | mistake_p | severity |
| --- | --- | --- | --- | --- | --- | --- | --- | --- |
| 1 | ~800 | 2 | 0.45 | 180 | 140 | 90 | 0.300 | 300 |
| 2 | ~950 | 3 | 0.55 | 155 | 115 | 75 | 0.240 | 260 |
| 3 | ~1100 | 4 | 0.65 | 130 | 95 | 62 | 0.180 | 225 |
| 4 | ~1250 | 5 | 0.75 | 110 | 78 | 50 | 0.135 | 190 |
| 5 | ~1400 | 6 | 0.88 | 90 | 62 | 40 | 0.095 | 155 |
| 6 (default) | ~1550 | 8 | 1.00 | 72 | 48 | 30 | 0.065 | 125 |
| 7 | ~1700 | 10 | 1.12 | 58 | 36 | 22 | 0.040 | 95 |
| 8 | ~1900 | 12 | 1.25 | 45 | 26 | 15 | 0.022 | 70 |

The Elo figures are working targets, not calibrated FIDE ratings; Phase 4
measured relative strength and human-likeness with these presets frozen (see
`docs/HUMANLIKENESS.md`). Styles are `Balanced` (default; zero bias), `Solid`,
and `Aggressive`; a Romantic/gambit style is a post-v1 extension.

## Opening Book (`data/book.txt`, `src/book.*`, `src/book_data.hpp.in`)

- **Format:** each non-comment line is space-separated UCI moves from the
  start position, then `|`, then an integer weight in 1..50. Comment lines
  start with `#`; blank lines are ignored. Maximum line length accepted by the
  parser is 64 plies; weights outside 1..50, missing separators, illegal moves,
  or more than one `|` are rejected with an error message and leave the
  previously loaded book unchanged.
- **Embedded data:** `data/book.txt` has 56 hand-curated lines (54 at 10 plies,
  1 at 9 plies, 1 at 8 plies), per-line weights 3..13 with total weight 400.
  Distinct position keys with outgoing moves: 332; distinct move edges: 387;
  40 positions branch (maximum branching 8). No line is a strict prefix of
  another, and every leaf position is out of book, so a game leaves the book
  no later than move 6 (after at most 5 full moves; a few rare low-weight
  lines end earlier).
- **Start-position weights:** `e2e4` 180 (45%), `d2d4` 112 (28%), `g1f3` 48
  (12%), `c2c4` 40 (10%), `g2g3` 6, `b1c3` 5, `b2b3` 5, `f2f4` 4. Ordering
  `e4 > d4 > Nf3 > c4` and first-move shares are tested.
- **Build-time embedding:** CMake reads `data/book.txt`, configures
  `src/book_data.hpp.in` into `${build}/generated/book_data.hpp` as a raw
  string literal `kBookText`, and registers the data file with
  `CMAKE_CONFIGURE_DEPENDS` so book edits trigger reconfigure. `Book::Book()`
  parses the embedded text.
- **Lookup and weights:** positions are keyed by `Board::key()` (canonical
  Zobrist, including side/castling/ep identity). Along each line, the line
  weight is added to every position/move edge before each move; shared
  prefixes and transpositions (same key reached by different move orders)
  accumulate weights. `load_text()` validates every stored move as legal from
  its keyed position, and the position map is immutable afterwards, so
  `choose_move` directly samples stored entries proportionally to total weight
  with the supplied `Rng` (no board copy, legal regeneration, or per-call
  revalidation) and returns `Move::none()` when out of book. Tests cover
  accumulated replies, a real transposition key, direct stored-entry choice
  and out-of-book leaves, weighted frequency within 7 percentage points over
  1,000 draws, reproducibility, and malformed parser inputs.
- **UCI gating:** a book reply is attempted only when `OwnBook` is true, the
  `go` has a computable time budget (`has_clock_budget`), is not `infinite`,
  has no `depth`/`nodes` limit, and has no `searchmoves`. A hit answers
  instantly with `bestmove` and no `info depth`; with `debug on` it logs a
  single-candidate `book=1` decision with probability 1.000. The book RNG seed
  is `derive_seed(Seed, board)`, so seeding a fixed value makes book replies
  deterministic and varied across seeds. Out-of-book positions fall through to
  the normal search/selection path. Book lookup runs before pre-search
  complexity and time-budget computation, so book hits do no search-side work.

## Time Management (`src/time.*`)

`TimeLimits` carries UCI clock fields, `MoveOverhead`, and an optional
`movetime`. `TimeOptions` carries the level `factor` and pre-search
`complexity` (0..1). `compute_time_budget(white_to_move, limits, options)`
returns `soft_ms` (stop starting new iterations) and `hard_ms` (abort the
running search); `-1` means no limit. UCI parses non-negative times (clamped
to 24 h) and `movestogo` (1..1000; 0 is ignored), ignoring malformed/negative
tokens.

Let `overhead = max(0, MoveOverhead)`. Scaling and arithmetic are overflow-safe:

- `clamp01(value)` maps nonpositive values and NaN to 0 and values above 1 to
  1. Complexity is clamped this way (NaN complexity → 0); nonpositive or NaN
  `factor` becomes 0, while a positive infinity `factor` saturates the budget
  to its cap.
- `scale_ms(value, scale, cap)` rejects nonpositive `value`/`cap` or
  nonpositive/NaN `scale`, computes in `double`, returns 0 for
  nonpositive/NaN products, and clamps to `cap` before casting to `long long`
  (so huge or infinite doubles never invoke undefined behavior). Normal
  rounding is `floor(value * scale + 0.5)` clamped to `cap`.
- `mul_div_floor(a, num, den)` computes `floor(a * num / den)` for nonnegative
  `a` and `num <= den` as `(a / den) * num + ((a % den) * num) / den`, avoiding
  product overflow; `sat_add` saturates at `LLONG_MAX` for `base` and `hard`
  computations.
- **Fixed `movetime`:** overrides clock fields.
  `usable = max(0, movetime - overhead)` and
  `soft = hard = scale_ms(usable, factor * (1 + 0.30 * complexity), usable)`
  (capped at `usable`). This mapping is unchanged from v1 and is not subject to
  the clock reserve, horizon, or clock complexity curve.
- **Clock reserve:** `remaining` is the side-to-move's clock; if absent
  (opponent-only clock or no clock fields) the result is `{-1, -1}`.
  `reserve = clamp(remaining / 24, 220, 320)` (integer division) and
  `usable = max(0, remaining - overhead)`; `spendable = max(0, usable - reserve)`.
  The 220 ms floor is empirically justified: local 4-game-concurrent `1+0`
  runs measured up to ~112 ms non-search response latency (a 178 ms log latency
  around a 66 ms search). The floor reserves 120 ms for scheduling/pipe latency
  plus the 100 ms Phase 2 minimum own-clock margin. Reserve grows gently above
  ~5.3 s and saturates at 320 ms. If `spendable == 0` (including remaining at
  or below `overhead + 220 ms`), both budgets are 0 and UCI uses the synchronous
  emergency path.
- **Clock horizon and base:** `increment = max(0, side increment)`;
  `moves_left = movestogo > 0 ? movestogo : (increment > 0 ? 40 : 64)`;
  `base = sat_add(spendable / moves_left, mul_div_floor(increment, 3, 4))`.
  Sudden death uses 64 moves so a typical 50–60 move game does not slide into
  the reserve floor; increment time controls use 40 because the increment term
  supplies most of the budget.
- **Clock complexity curve:** let
  `smoothstep(t) = t*t*(3 - 2*t)`,
  `high = smoothstep(clamp01((complexity - 0.69) / 0.06))`, and
  `scale = factor * (0.25 + 0.62*complexity + 2.20*high)`. The curve allocates
  0.25·factor at complexity 0, 0.405 at 0.25, 0.622 at 0.60, 0.6685 at 0.675,
  then rises steeply to 2.915 at 0.75 and 3.07 at 1.0; its mean over the `1+0`
  decisions is ~0.92. Quiet positions spend short depth-1 searches; tactical
  and high-branching positions receive the extra time. This replaced the v1
  flat 0.30 multiplier.
- **Smooth single-move cap:**
  `cap = max(1, min(spendable, scale_ms(spendable, fraction, spendable)))`
  where `t = clamp01((spendable - 150) / 650)` and
  `fraction = 0.50 + 0.30 * t*t*(3 - 2*t)`. The cap rises smoothly from 50% of
  spendable at ≤150 ms to 80% at ≥800 ms, removing the old 400 ms cliff.
- **Soft and hard targets:**
  `soft = max(1, min(scale_ms(base, scale, cap), cap))`;
  `hard = max(soft, min(cap, sat_add(soft, max(2, soft / 4))))`.
  `hard` never exceeds `spendable`, so
  `remaining - hard >= overhead + reserve >= 220 ms`. With `overhead = 30 ms`,
  the reserve floor covers up to 120 ms measured response latency and still
  leaves the 100 ms minimum own-clock margin. Zero-budget clocks are reserved
  for genuinely impossible clocks, not routine high-level `1+0` play.

The adaptive budget replaced the v1 fixed 200 ms reserve and 50%/80% cap cliff
at 400 ms spendable, which drove high levels to zero spendable time and caused
7.53% fallbacks (4,796/63,725 decisions) in the 560-game `1+0` baseline
round-robin. In the chosen `v2g` design, an interrupted clock-mode depth-1
search keeps its completed root candidates (above), so even a zero-budget
search usually still feeds real candidates to selection instead of recording a
fallback. The 560-game `1+0` matrix, increment ladders, and unit tests are
recorded in [VERIFICATION.md](VERIFICATION.md); strength and human-likeness
were not re-measured in Phase 2.

`compute_time_pressure(white_to_move, limits)` uses the same `usable` time
(movetime or side clock minus overhead, clamped ≥ 0) and returns 0 without a
clock, otherwise `clamp01(1 - usable / 2000)`. The clock reserve does not enter
pressure; a clock at 230 ms with 30 ms overhead reads pressure 0.90 while its
spendable budget is zero.

## UCI Session (`src/uci.*`)

`Uci` takes arbitrary `std::istream`/`std::ostream` (in-process unit tests use
string streams); `main.cpp` wires `std::cin`/`std::cout`. Output goes through a
mutex-protected `send()` because `go` runs `Searcher` on a `std::thread` worker.

- **Commands:** case-insensitive `uci`, `isready`, `setoption`, `ucinewgame`,
  `position` (`startpos` or `fen` + optional `moves`), `go`, `stop`, `debug`,
  `quit`. Unknown commands, `ponderhit`, blank lines, and malformed arguments
  are ignored without crashing. `quit` and the destructor stop and join any
  active search.
- **Options:** declared in `uci` from `presets.hpp` and validated by
  `setoption`; out-of-range/malformed values are ignored. All options are
  active in Phase 3: `Level` (1–8), `Style` (`Balanced`/`Solid`/`Aggressive`),
  `Hash` (4–64 MB), `MoveOverhead` (0–5000 ms), `OwnBook` (`true`/`false`),
  `Seed` (0–2147483647). Changing `Hash` stops and joins an active search, then
  reallocates the TT.
- **Debug:** `debug on` enables decision logging; `debug off` disables it
  (default off); other `debug` modes are ignored and leave the state
  unchanged. The debug flag is snapshotted per search worker.
- **`position`:** malformed FENs leave the current board untouched; `moves`
  stops at the first illegal/malformed move, keeping the legal prefix.
  Starting a new `position` stops and joins any active search first (emitting
  that search's `bestmove`). `ucinewgame` also stops/joins, resets the board to
  startpos, and clears TT/killers/history.
- **`go` parsing:** accepts `depth`, `nodes`, `movetime`, `wtime`, `btime`,
  `winc`, `binc`, `movestogo`, `infinite`, and `searchmoves`; unknown tokens
  are ignored. `depth` is capped at 64; times at 24 h; `movestogo` at 1000.
  With no limits the searcher defaults to depth 6. `searchmoves` consumes
  consecutive following tokens that parse as legal moves from the current
  position, then resumes parsing any remaining tokens as `go` options; if no
  moves match, all legal moves are searched. A second `go` while a search is
  active and not stopped is ignored. If `stop` was already sent for the active
  search (for example a pipelined `stop` then `go`), `handle_go` joins that
  stopped search with `stop_search_and_wait()`, clears the stop flag, and then
  starts the new search; if the worker already marked itself inactive before
  emitting its last output, the next `go` joins the still-finishing worker to
  preserve output order (see below).
- **Terminal/forced moves:** if the position has no legal move, `go` answers
  `bestmove 0000` immediately (no decision log). If there is exactly one legal
  move and the command is not `infinite`, `go` answers `bestmove <move>`
  immediately with no search or decision log; `infinite` on a forced position
  still waits for `stop`/`quit` (the worker searches that move and returns it).
- **Budgets, book, and level cap order:** after parsing, `go` snapshots all
  options. The forced-move shortcut (`legal.count == 1 && !infinite`) replies
  immediately before any book/budget work. Otherwise `go` derives
  `has_clock_budget = has_time_field && !infinite && (movetime >= 0 ||
  own_clock >= 0)` from the parsed tokens without evaluating the board, then
  runs the book gate first: `OwnBook && has_clock_budget && depth == 0 &&
  nodes == 0 && searchmoves.empty()`. On a book hit the worker is not started;
  debug logs the single-candidate `book=1` decision (probability 1.0) and
  `bestmove` is sent immediately, so no pre-search complexity or time budget is
  computed. On a book miss (or gate failure), if `has_clock_budget` it computes
  pre-search complexity, calls `compute_time_budget` with the level's time
  factor, sets `limits.soft/hard` from the returned budget and
  `limits.keep_partial_first = (movetime < 0 && hard_ms >= 0)` (clock mode
  only; fixed `movetime`/depth/nodes/infinite keep the all-or-nothing
  contract), and computes `compute_time_pressure` when a budget is present.
  Then, when not `infinite`
  and a real limit exists (`depth > 0 || nodes > 0 || soft >= 0 || hard >= 0`),
  the level depth cap applies:
  `limits.depth = limits.depth > 0 ? min(limits.depth, preset.max_depth) :
  preset.max_depth`. A plain `go` has no explicit limit and therefore keeps
  the searcher's default depth 6 at every level; `go infinite` is neither
  budgeted nor capped and the searcher ignores any co-specified depth, node,
  or time limits.
- **Worker and stop:** `handle_go` ignores a second `go` while
  `search_active_` is true and `stop_` is unset. If `stop_` is already set for
  the active search (e.g. pipelined `stop` then `go`), it calls
  `stop_search_and_wait()` to join the stopped worker and clears `stop_` before
  handling the new command; it also joins any joinable finished worker first.
  The worker captures the option snapshot, limits, pressure, and debug flag by
  value, and reads `board_`/`searcher_` only while the session waits for it to
  finish. `search()` invokes `on_info` after each completed iteration;
  `select_move` runs after search. Before sending the final decision/`bestmove`
  (and its flush), the worker stores `search_active_ = false`; a GUI sending
  the next `go` immediately after reading `bestmove` cannot observe a stale
  active flag, and `handle_go` joins the still-finishing worker so output order
  is preserved (covered by a blocking-output-buffer regression test). With
  `debug on` the formatted decision line is sent before `bestmove`. `stop` sets
  the atomic cancellation flag; the worker unwinds promptly and emits exactly
  one `bestmove` (selected from completed candidates, or `0000` if none).
  `stop` with no active search is silently ignored. `isready` always answers
  `readyok` immediately, including during search.
- **Zero-budget fast path:** when a non-infinite `go` has
  `soft_ms == 0 && hard_ms == 0` (the clock is at or below `MoveOverhead` plus
  the 220 ms reserve floor, or a sub-floor `movetime`), `handle_go` runs the
  same search/selection/output sequence synchronously on the main thread
  instead of starting a worker. This removes worker wake-up latency from the
  emergency reply while still stopping inside search after at most 64 nodes and
  emitting one legal `bestmove`. In clock mode the hard-deadline cutoff can
  retain completed partial depth-1 candidates (above), so selection normally
  runs on real candidates rather than logging `fallback=1`. All other searches
  use the worker as described above.
- **`info` output:** each completed iteration calls back with UCI `info depth D
  seldepth S score cp X|mate N nodes N nps N time MS pv ...`; `mate` is signed
  as in `mate_distance_moves()`. `nps = nodes * 1000 / max(1, time_ms)`. Only
  completed iterations are reported. The decision line is `info string
  decision ...` (see the format above).
- `wait_for_search()` is a test helper that joins without requesting
  cancellation; tests must not read/replace output while the worker is active
  (they wait first, or send `stop` then wait).

## Repository Layout

```text
CMakeLists.txt              # parses kEngineVersion from src/version.hpp
docs/                       # DESIGN, HUMANLIKENESS (v1.0.0 report), VERIFICATION, CHANGELOG
data/book.txt               # hand-curated weighted opening book (embedded at configure time)
src/
  types.hpp                 # colors, pieces, 0x88 squares, 16-bit Move, MoveList
  version.hpp               # single engine identity/version source (kEngineVersion)
  presets.hpp               # UCI option defaults, frozen level presets, Options
  board.hpp / board.cpp     # board, FEN, make/unmake, Zobrist, draw rules
  movegen.hpp / movegen.cpp # legal move generation, early legal-move probe, UCI moves, perft helpers
  eval.hpp / eval.cpp       # tapered evaluation and printable breakdown
  time.hpp / time.cpp       # soft/hard clock budget, complexity bonus, pressure
  search.hpp / search.cpp   # iterative deepening, exact root candidates, subtree PVS, qsearch, TT
  select.hpp / select.cpp   # RNG, complexity, style bias, shortlist/softmax, mistake channel, decision log
  book.hpp / book.cpp       # opening-book parser/lookup/weighted choice
  text.hpp                  # shared ASCII trim/lowercase/split helpers
  book_data.hpp.in          # header template for the embedded book text
  uci.hpp / uci.cpp         # async UCI session, book/debug/level integration, go/info/stop handling
  main.cpp                  # CLI entry point (--version/--help)
tests/
  test_framework.hpp / test_main.cpp
  test_board.cpp            # 18 cases
  perft.cpp / perft_positions.hpp
  test_search.cpp           # 27 cases
  test_select.cpp           # 15 cases (includes frozen v1 preset table guard)
  test_book.cpp             # 4 cases
  test_uci.cpp              # 22 cases
  uci_client.py             # scripted end-to-end UCI client + version identity check
  test_tools.py             # 13 Python dev-tool/packager unit tests
tools/                      # dev-only helpers, not shipped
  dump_moves.cpp            # batch FEN -> legal moves / perft
  differential.py           # python-chess cross-check
  neso_harness.py           # shared UCI/log analysis, fingerprints, CIs, Elo fit
  match.py                  # cutechess-cli gauntlet/round-robin calibration runner
  selfplay.py               # fixed-limit and clocked self-play runner
  anchor_engine.py          # random and material-only UCI calibration anchors
  human_eval.py             # CC0 human-benchmark extraction and evaluation
  package_release.py        # deterministic release archive packaging + version verification
.github/workflows/ci.yml    # build/test matrix, sanitizers, version/tag check, artifacts
```

## Testing Strategy

- **Minimal framework:** `tests/test_framework.hpp` registers `TEST(name)`
  functions via static registration; `CHECK`/`CHECK_EQ` report failures with
  file/line and continue with other tests. No third-party dependency.
- **Board tests (`test_board`, 18 tests):** encoding, FEN (including
  validation of duplicate castling letters and castling rights unsupported by
  king/rook home-square placement), attacks, pins, checks, en passant,
  castling, promotions, UCI parsing, draw rules, `has_repetition()` matching
  `repetition_count() >= 2` across a threefold cycle, generation modes,
  randomized make/unmake + hash restoration.
- **Perft:** standard CPW positions; `perft` makes pseudo-legal moves and skips
  those leaving the mover in check (castling is pre-validated), then verifies
  the board is restored (FEN, key, ply, consistency).
- **Search tests (`test_search`, 27 tests):** evaluation symmetry/breakdown,
  material/passed-pawn terms, mate in 1/2/3, terminal and draw rules inside
  search, free-piece capture, depth/node limits, `searchmoves`, exact root
  candidates/iteration history, exact scores in mate positions, qsearch
  stalemate exact-0 scoring and stand-pat cutoff override, TT entries skipped at
  `halfmove_clock >= 80`, qsearch repetition draw at `halfmove_clock >= 4`,
  node-limit snapshot behavior, stop during infinite search, `go infinite`
  dominating depth/nodes/time in `Searcher`, hard deadline, TT resize,
  adaptive time-budget allocation and extreme/NaN/inf inputs, a reserve sweep
  covering measured latency and the 100 ms margin across clock/increment/factor/
  complexity values, partial depth-1 retention on clock deadlines, its opt-out
  and node-limit exclusion, and full candidates after a completed depth-1
  search with generous hard time.
- **Selection tests (`test_select`, 15 tests):** SplitMix64 reproducibility/
  range and Gaussian bounds, level preset validity and strict monotonicity,
  frozen v1 preset table guard, adaptive time-budget options/pressure and the
  220 ms reserve floor (including with a complexity bonus), adaptive reserve
  growth/saturation, smooth 50%–80% cap ramp, pre-search complexity curve
  values, extreme/NaN/inf factors, simulated `1+0`/`3+2`/`5+3`/`movestogo`
  clock sequences with injected latency asserting budgets never exceed
  spendable time, pre/post-search complexity behavior, style bias consistency
  across styles and shared pre-move evaluation equivalence, deterministic
  candidate-only selection, style bias flowing into perceived scores,
  temptation mistake-channel flags/bounds/probability and shallow bonus,
  mate-lock cleanliness, legal search fallback with probability 1.0, book
  decision probability 1.0, real search-feeds-selection/truncated-search
  fallback, and decision-log fields/flags/probability normalization.
- **Book tests (`test_book`, 4 tests):** embedded data validation (line count
  30–80, plies 8–10, weights 1–50, uniqueness, legality, no strict-prefix
  lines, first-move weights/order/shares), branch weight aggregation,
  transpositions, legal leaves/out-of-book, direct stored-entry choice for a
  custom loaded book, weighted choice reproducibility and distribution, parser
  comments/malformed rejection/atomic replacement.
- **UCI unit tests (`test_uci`, 22 tests):** Phase 0–2 handshake, option
  validation, position/ucinewgame, async `go` modes, `searchmoves`/mate info,
  `go infinite` + `isready` + `stop`, infinite dominance over co-specified
  limits, blocking-output finish-race next-`go` acceptance, pipelined `stop`
  followed by a new `go`, quit during search, forced-move behavior, Hash
  resize, malformed input; Phase 3 debug log format/determinism/seed change,
  debug off/unknown modes, instant weighted book replies, in-book and
  out-of-book behavior, book skipping for restricted `go`/opponent-only clocks,
  single-candidate book/fallback probability 1.0, level preset depth caps vs
  plain `go`, tiny clocks and nodes=1 fallback, `movestogo` with tiny clocks,
  and zero-budget clock partial depth-1 retention (`fallback=0`, partial
  candidate list, no partial `info depth`). Tests wait for the worker before
  reading/replacing output, or send `stop`/`quit` then wait. The handshake test
  also asserts `id name` uses the current `version.hpp` identity.
- **Tool unit tests (CTest `tool_unit_tests`, 13 tests):** Python unit tests for
  the dev-only tooling: decision parsing/validation, match issue counting,
  policy-metric tie breaking, PGN move numbering from FEN, paired blunder
  deltas, shared complexity buckets, clocked self-play fixed-flag rejection,
  match resume metadata/binary fingerprints (including `dir`-relative
  engines/args), per-level/Stockfish cache config fingerprints with schema
  invalidation, `pair_elo` two-engine guard, and version-source/packager
  binary-version checks.
- **Scripted subprocess client (`tests/uci_client.py`, CTest
  `uci_handshake`):** stdlib-only end-to-end checks of handshake, noise
  handling, `go depth`, forced move, mate-score formatting, `go infinite` +
  `isready` + `stop`, `go infinite` with co-specified limits waiting for
  `stop`, rapid consecutive `go depth 1` after `bestmove`, clean `quit`,
  `--version` (must equal `Nesolagus <kEngineVersion>` from `src/version.hpp`,
  matching `id name`), plus Phase 3 checks: debug decision format/determinism/seed
  variation/off/unknown mode, book instant weighted variety and seed
  reproducibility, OwnBook off, in-book/out-of-book, candidate probability
  checks including book/fallback 1.0, restricted/opponent-only `go` book
  gating, level depth caps (including plain `go`), tiny-clock response, and
  nodes=1 fallback log.
- **Reference cross-check:** `tools/dump_moves.cpp` (batch FEN → sorted legal
  moves or perft count) is compared to `python-chess` on seed positions,
  biased random playouts, and many random games; it is dev-only, not shipped.
  Missing `python-chess` makes the test exit 77 (CTest reports it as skipped/
  passed via `SKIP_RETURN_CODE`).
- **Phase 5 malformed-input fuzzing (dev-only):** a standalone randomized UCI
  stdin fuzzer (kept outside the repository and package) drives fixed edge
  commands, random token lines, oversize inputs, malformed FEN/options/moves,
  and raw byte fragments, then checks exit status, `readyok`, a final
  legal-format `bestmove`, and sanitizer output.
- **CI:** `.github/workflows/ci.yml` builds and runs CTest on Linux GCC, Linux
  Clang, and Windows MSVC in Release, plus a Linux Clang ASan+UBSan job. The
  GCC job installs `python-chess` so the full differential quick check runs;
  other jobs skip it. Book header generation happens during CMake configure on
  all platforms. Each Release job uploads its built binary as an artifact
  (`actions/upload-artifact@v4`); the Linux GCC and Windows MSVC jobs also
  package and verify a release archive via `tools/package_release.py`
  (`--platform linux-x64` / `win64`; the version is read from
  `src/version.hpp`, and the packager rejects binaries whose `--version` or
  UCI `id name` disagree) and upload the archive plus `.sha256` file. Each job
  also reads the version from `src/version.hpp` and, on tag builds, fails if
  the tag is not `v<version>`. Recorded CI runs are in
  [docs/VERIFICATION.md](VERIFICATION.md).

## Phase 4 Calibration Tooling (dev-only, `tools/`)

None of these scripts are required to build or run the engine, and none are
shipped. They require Python 3.7+; `python-chess` is needed for the
material/random anchors, fixed-depth self-play, and human-benchmark extraction
and evaluation (`zstandard` is additionally needed for `.pgn.zst` extraction).
Measured results live in `docs/HUMANLIKENESS.md`; raw outputs and datasets are
kept outside the repository.

- **`tools/neso_harness.py`:** UCI subprocess wrappers, cutechess-cli debug-log
  and PGN analysis, anomaly/termination scanning, candidate-probability
  validation, opening/ECO/first-move counts, clock-margin/latency/timing-by-
  complexity aggregation, Wilson and normal-approximation CIs, and logistic
  Elo fitting. It records `candidate_count` per engine so candidate-level
  style/noise means can be weighted by candidates rather than decisions.
- **`tools/match.py`:** gauntlet/round-robin driver around `cutechess-cli`,
  including engine-spec parsing, `-debug all` logs, JSON summaries per pairing,
  optional `--resume` reuse keyed by metadata/games, and result-format
  validation. `_merge_engine_stats` combines engine stats across pairings
  weighted by candidate counts for style/noise means and by decisions for
  complexity/pressure means, falling back to decisions when an older cached
  summary lacks `candidate_count`.
- **`tools/selfplay.py`:** direct fixed-limit self-play (`go depth N`/`go nodes
  N`; deterministic for nonzero `Seed`, with movetext SHA-256 hashes, decision
  logs, latency and timing-by-complexity) and clocked self-play through
  cutechess-cli (same log analysis as matches). Phase 5 cleanup removed a
  no-op transcript loop.
- **`tools/anchor_engine.py`:** Python calibration anchors — a seeded random
  legal mover and a depth-limited material-only alpha-beta mover.
- **`tools/human_eval.py`:** `extract` streams a PGN or `.pgn.zst` (local or
  cached download), filters rated standard games by rating band, samples one
  non-forced position per game with seeded reservoir sampling, and writes
  metadata outside the repo. `evaluate` drives levels/styles over `ucinewgame` +
  `isready` + `position` + `go movetime`, with `OwnBook=false`, records the
  decision log, and compares engine and human moves against a cached Stockfish
  reference: top-1/top-3/rank/NLL, blunder profile by band/phase/complexity,
  latency by complexity, and anomalies. Top-level `human_baseline.blunder`
  calls `_blunder_profile(..., include_complexity=False)` (keys: `by_band`,
  `by_phase`, `overall`); per-level `blunder.engine` and `blunder.human` keep
  `by_complexity`. `--resume` reuses per-level JSON only when the full config
  and positions signature match. Phase 5 cleanup also removed the dead
  `_with_complexity` helper.

## Verification

Recorded local verification, CI run tables, release artifact hashes, fuzz/soak
logs, and the historical Phase 0–5 verification detail live in
[docs/VERIFICATION.md](VERIFICATION.md). Current behavior is documented in the
sections above; the frozen v1.0.0 calibration report is
[docs/HUMANLIKENESS.md](HUMANLIKENESS.md).
