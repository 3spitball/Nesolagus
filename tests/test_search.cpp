#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <limits>
#include <string>
#include <thread>
#include <vector>

#include "eval.hpp"
#include "movegen.hpp"
#include "search.hpp"
#include "test_framework.hpp"
#include "time.hpp"

namespace nesolagus {

struct SearcherTestAccess {
  static int qsearch(Searcher& searcher, Board& board, int alpha, int beta,
                     int ply) {
    return searcher.qsearch(board, alpha, beta, ply);
  }
};

}  // namespace nesolagus

namespace {

using namespace nesolagus;

Board make_board(const std::string& fen) {
  Board board;
  const bool ok = board.set_fen(fen);
  CHECK(ok);
  return board;
}

SearchResult run_search(Board& board, const SearchLimits& limits) {
  Searcher searcher;
  std::atomic<bool> stop{false};
  return searcher.search(board, limits, stop);
}

bool is_legal_move(Board& board, Move move) {
  MoveList legal;
  generate_legal_moves(board, legal);
  for (const Move& candidate : legal) {
    if (candidate == move) return true;
  }
  return false;
}

}  // namespace

TEST(eval_startpos_symmetry_and_breakdown) {
  Board start;
  start.set_startpos();
  EvalBreakdown bd;
  const int score = evaluate(start, &bd);
  CHECK_EQ(score, 10);  // only tempo; symmetric position
  CHECK_EQ(bd.material.mg, 0);
  CHECK_EQ(bd.material.eg, 0);
  CHECK_EQ(bd.tapered, 0);
  CHECK_EQ(bd.tempo, 10);
  CHECK_EQ(bd.phase, 24);
  CHECK_EQ(bd.score, score);
  CHECK_EQ(bd.total_white, 10);

  Board black_to_move = make_board(
      "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR b KQkq - 0 1");
  EvalBreakdown black_bd;
  CHECK_EQ(evaluate(black_to_move, &black_bd), 10);
  CHECK_EQ(black_bd.total_white, -10);

  const std::string text = format_eval_breakdown(start);
  CHECK(text.find("eval score=10") != std::string::npos);
  CHECK(text.find("material=") != std::string::npos);
  CHECK(text.find("phase=24") != std::string::npos);
}

TEST(eval_material_and_passed_pawn) {
  Board queen_up = make_board("4k3/8/8/8/8/8/8/4KQ2 w - - 0 1");
  EvalBreakdown queen_bd;
  CHECK(evaluate(queen_up, &queen_bd) > 800);
  CHECK_EQ(queen_bd.material.mg, 900);
  CHECK_EQ(queen_bd.material.eg, 940);
  CHECK_EQ(queen_bd.phase, 4);

  Board passed = make_board("4k3/8/8/4P3/8/8/8/4K3 w - - 0 1");
  EvalBreakdown passed_bd;
  evaluate(passed, &passed_bd);
  Board blocked = make_board("4k3/8/4p3/4P3/8/8/8/4K3 w - - 0 1");
  EvalBreakdown blocked_bd;
  evaluate(blocked, &blocked_bd);
  CHECK(passed_bd.pawns.mg > blocked_bd.pawns.mg);
  CHECK(passed_bd.pawns.eg > blocked_bd.pawns.eg);
}

TEST(search_finds_mate_in_one) {
  Board board = make_board("6k1/5ppp/8/8/8/8/5PPP/R5K1 w - - 0 1");
  SearchLimits limits;
  limits.depth = 2;
  const SearchResult result = run_search(board, limits);
  CHECK_EQ(move_to_uci(result.best_move), std::string("a1a8"));
  CHECK_EQ(result.score, kMateScore - 1);
  CHECK_EQ(mate_distance_moves(result.score), 1);
  CHECK_EQ(result.depth, 2);
  CHECK(!result.pv.empty());
  CHECK(result.pv[0] == result.best_move);
}

TEST(search_finds_mate_in_two) {
  Board board = make_board("8/8/8/8/8/8/3KQ3/1k6 w - - 0 1");
  SearchLimits limits;
  limits.depth = 4;
  const SearchResult result = run_search(board, limits);
  CHECK(is_legal_move(board, result.best_move));
  CHECK_EQ(result.score, kMateScore - 3);
  CHECK_EQ(mate_distance_moves(result.score), 2);
}

TEST(search_finds_mate_in_three) {
  Board board = make_board("8/8/8/8/8/8/8/1k1KQ3 w - - 0 1");
  SearchLimits limits;
  limits.depth = 6;
  const SearchResult result = run_search(board, limits);
  CHECK(is_legal_move(board, result.best_move));
  CHECK_EQ(result.score, kMateScore - 5);
  CHECK_EQ(mate_distance_moves(result.score), 3);
}

TEST(search_handles_terminal_positions) {
  Board mated = make_board("7k/6Q1/6K1/8/8/8/8/8 b - - 0 1");
  SearchLimits limits;
  limits.depth = 3;
  const SearchResult checkmate = run_search(mated, limits);
  CHECK(checkmate.best_move.is_none());
  CHECK_EQ(checkmate.depth, 0);

  Board stalemate = make_board("7k/5Q2/6K1/8/8/8/8/8 b - - 0 1");
  const SearchResult stalemated = run_search(stalemate, limits);
  CHECK(stalemated.best_move.is_none());
  CHECK_EQ(stalemated.depth, 0);

  // Mate in one must not be masked by the fifty-move clock.
  Board fifty_mate = make_board("6k1/5ppp/8/8/8/8/5PPP/R5K1 w - - 100 80");
  const SearchResult mate = run_search(fifty_mate, limits);
  CHECK_EQ(move_to_uci(mate.best_move), std::string("a1a8"));
  CHECK(is_mate_score(mate.score));
}

TEST(search_qsearch_recognizes_stalemate) {
  // After Qg6 Black has no legal move and is not in check. At depth 1 the
  // child is a quiescence leaf, which must score the stalemate as exactly 0.
  Board board = make_board("7k/8/5K2/6Q1/8/8/8/8 w - - 0 1");
  SearchLimits limits;
  limits.depth = 1;
  const SearchResult result = run_search(board, limits);
  bool found = false;
  for (const RootCandidate& candidate : result.candidates) {
    if (move_to_uci(candidate.move) == "g5g6") {
      CHECK_EQ(candidate.score, 0);
      found = true;
    }
  }
  CHECK(found);
  CHECK(result.score > 0);
  CHECK(is_legal_move(board, result.best_move));
}

TEST(qsearch_stalemate_overrides_stand_pat_cutoff) {
  // Black has an extra knight but no legal move; the static score is positive,
  // so a stand-pat beta cutoff would otherwise score this as a win.
  Board stalemate = make_board("n6k/2p2K1p/1pP4P/1P6/8/8/8/8 b - - 0 1");
  Searcher searcher;
  std::atomic<bool> stop{false};
  Board warm = make_board(Board::kStartFen);
  SearchLimits warm_limits;
  warm_limits.depth = 1;
  searcher.search(warm, warm_limits, stop);
  CHECK_EQ(SearcherTestAccess::qsearch(searcher, stalemate, 0, 100, 1), 0);
}

TEST(search_insufficient_material_is_draw) {
  Board board = make_board("4k3/8/8/8/8/8/8/4KB2 w - - 0 1");
  SearchLimits limits;
  limits.depth = 3;
  const SearchResult result = run_search(board, limits);
  CHECK_EQ(result.score, 0);
  CHECK(is_legal_move(board, result.best_move));
}

TEST(tt_entries_are_skipped_near_fifty_move_limit) {
  Searcher searcher;
  std::atomic<bool> stop{false};
  SearchLimits limits;
  limits.depth = 2;

  // Fill the table at a low clock: every knight/king child has a real score.
  Board low = make_board("4k3/8/8/8/8/8/8/1N2K1N1 w - - 0 1");
  const SearchResult cold = searcher.search(low, limits, stop);
  CHECK(cold.score > 0);

  // The same pieces at halfmove 98 would hit those cached child scores, but
  // every quiet move now reaches the fifty-move draw at 100.
  Board near50 = make_board("4k3/8/8/8/8/8/8/1N2K1N1 w - - 98 1");
  const SearchResult hot = searcher.search(near50, limits, stop);
  CHECK_EQ(hot.score, 0);
  CHECK(!hot.candidates.empty());
  for (const RootCandidate& candidate : hot.candidates) {
    CHECK_EQ(candidate.score, 0);
  }
}

TEST(qsearch_recognizes_repetition_draw) {
  Board board = make_board(Board::kStartFen);
  const char* cycle[] = {"g1f3", "g8f6", "f3g1", "f6g8"};
  for (const char* uci : cycle) {
    Move move;
    CHECK(parse_uci_move(board, uci, move));
    board.make_move(move);
  }
  CHECK_EQ(board.halfmove_clock(), 4);
  CHECK(board.has_repetition());

  Searcher searcher;
  std::atomic<bool> stop{false};
  Board warm = make_board(Board::kStartFen);
  SearchLimits warm_limits;
  warm_limits.depth = 1;
  searcher.search(warm, warm_limits, stop);

  // The start position evaluates to +10 for the tempo, so a repetition miss
  // in quiescence would return a nonzero score here.
  CHECK_EQ(SearcherTestAccess::qsearch(searcher, board, -32000, 32000, 1), 0);
}

TEST(search_wins_free_queen) {
  Board board = make_board("4k3/8/8/3q4/4P3/8/8/4K3 w - - 0 1");
  SearchLimits limits;
  limits.depth = 2;
  const SearchResult result = run_search(board, limits);
  CHECK_EQ(move_to_uci(result.best_move), std::string("e4d5"));
}

TEST(search_respects_depth_and_node_limits) {
  Board board;
  board.set_startpos();
  SearchLimits depth_limits;
  depth_limits.depth = 3;
  const SearchResult depth_result = run_search(board, depth_limits);
  CHECK_EQ(depth_result.depth, 3);
  CHECK(depth_result.nodes > 0);
  CHECK(is_legal_move(board, depth_result.best_move));

  SearchLimits node_limits;
  node_limits.nodes = 300;
  const SearchResult node_result = run_search(board, node_limits);
  CHECK(node_result.nodes <= 300);
  CHECK(is_legal_move(board, node_result.best_move));
  // Depth 1 finishes, depth 2 is interrupted: the candidate snapshot must
  // still describe the last completed iteration.
  CHECK_EQ(node_result.depth, 1);
  CHECK_EQ(node_result.candidates.size(), std::size_t{20});
  CHECK_EQ(node_result.iteration_scores.size(), std::size_t{1});

  SearchLimits tiny_limits;
  tiny_limits.nodes = 1;
  Searcher fresh;
  std::atomic<bool> stop{false};
  const SearchResult tiny_result = fresh.search(board, tiny_limits, stop);
  CHECK(tiny_result.candidates.empty());
  CHECK(tiny_result.iteration_scores.empty());
  CHECK(is_legal_move(board, tiny_result.best_move));
}

TEST(search_searchmoves_filter) {
  Board board;
  board.set_startpos();
  Move e4;
  Move d4;
  CHECK(parse_uci_move(board, "e2e4", e4));
  CHECK(parse_uci_move(board, "d2d4", d4));

  SearchLimits limits;
  limits.depth = 2;
  limits.search_moves = {e4, d4};
  const SearchResult result = run_search(board, limits);
  CHECK(result.best_move == e4 || result.best_move == d4);
  CHECK(!result.pv.empty());
  CHECK(result.pv[0] == result.best_move);
  CHECK_EQ(result.candidates.size(), std::size_t{2});
  for (const RootCandidate& candidate : result.candidates) {
    CHECK(candidate.move == e4 || candidate.move == d4);
    CHECK_EQ(candidate.depth, 2);
  }
}

TEST(search_reports_exact_root_candidates_and_iteration_history) {
  Board board;
  board.set_startpos();
  SearchLimits limits;
  limits.depth = 3;
  Searcher searcher;
  std::atomic<bool> stop{false};
  const SearchResult result = searcher.search(board, limits, stop);
  CHECK_EQ(result.depth, 3);
  CHECK_EQ(result.candidates.size(), std::size_t{20});
  CHECK_EQ(result.iteration_scores.size(), std::size_t{3});
  CHECK_EQ(result.iteration_scores.back(), result.score);
  CHECK(result.candidates[0].move == result.best_move);
  CHECK_EQ(result.candidates[0].score, result.score);
  CHECK_EQ(result.candidates[0].depth, 3);
  CHECK(result.candidates.front().score > result.candidates.back().score);

  // Shallow diagnostics are the exact scores from the depth-2 iteration.
  Searcher shallow_searcher;
  SearchLimits shallow_limits;
  shallow_limits.depth = 2;
  const SearchResult shallow =
      shallow_searcher.search(board, shallow_limits, stop);
  CHECK_EQ(shallow.candidates.size(), std::size_t{20});
  for (std::size_t i = 0; i < result.candidates.size(); ++i) {
    const RootCandidate& candidate = result.candidates[i];
    CHECK_EQ(candidate.depth, 3);
    CHECK_EQ(candidate.shallow_depth, 2);
    CHECK(is_legal_move(board, candidate.move));
    for (std::size_t j = 0; j < i; ++j) {
      CHECK(!(result.candidates[j].move == candidate.move));
    }
    if (i > 0) CHECK(result.candidates[i - 1].score >= candidate.score);
    bool found = false;
    for (const RootCandidate& shallow_candidate : shallow.candidates) {
      if (shallow_candidate.move == candidate.move) {
        CHECK_EQ(shallow_candidate.score, candidate.shallow_score);
        found = true;
        break;
      }
    }
    CHECK(found);
  }
}

TEST(search_gives_exact_scores_in_mate_positions) {
  Board board = make_board("6k1/5ppp/8/8/8/8/5PPP/R5K1 w - - 0 1");
  SearchLimits limits;
  limits.depth = 2;
  const SearchResult result = run_search(board, limits);
  CHECK_EQ(move_to_uci(result.best_move), std::string("a1a8"));
  CHECK_EQ(result.score, kMateScore - 1);
  CHECK_EQ(result.candidates.size(), std::size_t{20});
  CHECK(result.candidates[0].move == result.best_move);
  CHECK_EQ(result.candidates[0].score, kMateScore - 1);
  // Only the mating move carries a mate score; all other root moves have real
  // non-mate scores (no null-window tie artifacts).
  for (std::size_t i = 1; i < result.candidates.size(); ++i) {
    CHECK(result.candidates[i].score < kMateThreshold);
  }
  CHECK_EQ(result.iteration_scores.size(), std::size_t{2});
  CHECK_EQ(result.iteration_scores.back(), kMateScore - 1);
}

TEST(search_stops_when_flag_set_during_infinite) {
  Board board;
  board.set_startpos();
  SearchLimits limits;
  limits.infinite = true;
  std::atomic<bool> stop{false};
  Searcher searcher;

  SearchResult result;
  std::thread worker([&]() {
    result = searcher.search(board, limits, stop);
  });
  std::this_thread::sleep_for(std::chrono::milliseconds(30));
  stop.store(true, std::memory_order_relaxed);
  worker.join();

  CHECK(result.stopped);
  CHECK(is_legal_move(board, result.best_move));
}

TEST(infinite_dominates_depth_nodes_and_time_limits) {
  Board board;
  board.set_startpos();
  SearchLimits limits;
  limits.infinite = true;
  limits.depth = 1;
  limits.nodes = 1;
  limits.soft_time_ms = 0;
  limits.hard_time_ms = 1;
  std::atomic<bool> stop{false};
  std::atomic<bool> done{false};
  Searcher searcher;
  SearchResult result;
  std::thread worker([&]() {
    result = searcher.search(board, limits, stop);
    done.store(true);
  });
  std::this_thread::sleep_for(std::chrono::milliseconds(40));
  CHECK(!done.load());
  stop.store(true);
  worker.join();
  CHECK(done.load());
  CHECK(result.stopped);
  CHECK(result.depth >= 1);
  CHECK(is_legal_move(board, result.best_move));
}

TEST(search_respects_hard_deadline) {
  Board board;
  board.set_startpos();
  SearchLimits limits;
  limits.hard_time_ms = 40;
  limits.soft_time_ms = 30;
  const SearchResult result = run_search(board, limits);
  CHECK(result.time_ms < 1000);
  CHECK(is_legal_move(board, result.best_move));
}

TEST(tt_resize_scales_entries) {
  Searcher searcher;
  CHECK_EQ(searcher.hash_mb(), 16);
  CHECK_EQ(searcher.tt_entries(), 1048576u);
  searcher.set_hash_mb(4);
  CHECK_EQ(searcher.hash_mb(), 4);
  CHECK_EQ(searcher.tt_entries(), 262144u);
  searcher.set_hash_mb(64);
  CHECK_EQ(searcher.hash_mb(), 64);
  CHECK_EQ(searcher.tt_entries(), 4194304u);
  searcher.set_hash_mb(1);
  CHECK_EQ(searcher.hash_mb(), 4);
  searcher.set_hash_mb(1000);
  CHECK_EQ(searcher.hash_mb(), 64);
}

TEST(time_budget_allocation) {
  TimeLimits limits;
  limits.move_overhead_ms = 30;
  limits.wtime_ms = 1000;
  limits.btime_ms = 2000;
  limits.winc_ms = 0;
  limits.binc_ms = 100;
  limits.movestogo = 0;
  TimeBudget white = compute_time_budget(true, limits);
  // reserve = clamp(1000/24, 220, 320) = 220; spendable = 970 - 220 = 750;
  // base = 750/64 = 11; soft = round(11 * 0.25) = 3; hard = 3 + 2 = 5.
  CHECK_EQ(white.soft_ms, 3);
  CHECK_EQ(white.hard_ms, 5);

  // Black uses a 40-move horizon (increment present) and 3/4 of binc:
  // reserve 220, spendable 1750, base = 1750/40 + 75 = 118,
  // soft = round(118 * 0.25) = 30, hard = 30 + max(2, 7) = 39.
  TimeBudget black = compute_time_budget(false, limits);
  CHECK_EQ(black.soft_ms, 30);
  CHECK_EQ(black.hard_ms, 39);

  TimeLimits movetime;
  movetime.move_overhead_ms = 30;
  movetime.movetime_ms = 100;
  TimeBudget mt = compute_time_budget(true, movetime);
  CHECK_EQ(mt.soft_ms, 70);
  CHECK_EQ(mt.hard_ms, 70);

  movetime.movetime_ms = 20;
  TimeBudget tiny = compute_time_budget(true, movetime);
  CHECK_EQ(tiny.soft_ms, 0);
  CHECK_EQ(tiny.hard_ms, 0);

  TimeLimits no_clock;
  no_clock.move_overhead_ms = 30;
  TimeBudget none = compute_time_budget(true, no_clock);
  CHECK_EQ(none.soft_ms, -1);
  CHECK_EQ(none.hard_ms, -1);

  TimeLimits last_move;
  last_move.move_overhead_ms = 30;
  last_move.wtime_ms = 1000;
  last_move.movestogo = 1;
  TimeBudget one = compute_time_budget(true, last_move);
  // spendable 750, base 750, soft = round(750 * 0.25) = 188,
  // hard = 188 + 2 + 47 = 237.
  CHECK_EQ(one.soft_ms, 188);
  CHECK_EQ(one.hard_ms, 237);
}

TEST(time_budget_handles_extreme_inputs_and_nan) {
  const long long big = std::numeric_limits<long long>::max();

  TimeLimits extreme;
  extreme.move_overhead_ms = 0;
  extreme.wtime_ms = big;
  extreme.winc_ms = big;
  extreme.movestogo = 1;
  const TimeBudget bounded = compute_time_budget(true, extreme);
  // The saturated base is scaled by 0.25 and stays within the single-move cap.
  const long long expected_soft = 1LL << 61;
  const long long expected_hard = (5LL << 59) + 2;
  CHECK_EQ(bounded.soft_ms, expected_soft);
  CHECK_EQ(bounded.hard_ms, expected_hard);

  TimeLimits big_movetime;
  big_movetime.move_overhead_ms = 0;
  big_movetime.movetime_ms = big;
  const TimeBudget mt = compute_time_budget(true, big_movetime);
  CHECK_EQ(mt.soft_ms, big);
  CHECK_EQ(mt.hard_ms, big);

  TimeLimits normal;
  normal.move_overhead_ms = 30;
  normal.movetime_ms = 100;  // usable 70 ms
  TimeOptions options;
  options.factor = 0.5;
  options.complexity = 0.0;
  CHECK_EQ(compute_time_budget(true, normal, options).soft_ms, 35);
  options.complexity = std::numeric_limits<double>::quiet_NaN();
  CHECK_EQ(compute_time_budget(true, normal, options).soft_ms, 35);

  options.factor = std::numeric_limits<double>::quiet_NaN();
  options.complexity = 0.0;
  const TimeBudget nan_factor = compute_time_budget(true, normal, options);
  CHECK_EQ(nan_factor.soft_ms, 0);
  CHECK_EQ(nan_factor.hard_ms, 0);

  options.factor = std::numeric_limits<double>::infinity();
  options.complexity = 1.0;
  const TimeBudget infinite_scale = compute_time_budget(true, normal, options);
  CHECK_EQ(infinite_scale.soft_ms, 70);
  CHECK_EQ(infinite_scale.hard_ms, 70);

  TimeLimits negative_clock;
  negative_clock.move_overhead_ms = 30;
  negative_clock.wtime_ms = -5;
  const TimeBudget no_budget = compute_time_budget(true, negative_clock);
  CHECK_EQ(no_budget.soft_ms, -1);
  CHECK_EQ(no_budget.hard_ms, -1);

  TimeLimits tiny_clock;
  tiny_clock.move_overhead_ms = 50;
  tiny_clock.wtime_ms = 40;
  const TimeBudget exhausted = compute_time_budget(true, tiny_clock);
  CHECK_EQ(exhausted.soft_ms, 0);
  CHECK_EQ(exhausted.hard_ms, 0);

  CHECK_EQ(compute_time_pressure(true, extreme), 0.0);
}

TEST(time_budget_reserve_sweep_covers_latency_and_margin) {
  const long long clocks[] = {251,   252,    300,   400,    500,
                              650,   800,    1000,  1500,   2000,
                              3000,  5000,   5304,  6000,   10000,
                              60000, 300000};
  const long long increments[] = {0, 10, 50, 100, 1000};
  const double factors[] = {0.45, 0.88, 1.0, 1.25};
  const double complexities[] = {0.0, 0.35, 0.60, 0.75, 1.0};
  const long long latencies[] = {0, 5, 20, 60, 112, 120};
  for (long long clock : clocks) {
    for (long long increment : increments) {
      for (double factor : factors) {
        for (double complexity : complexities) {
          TimeLimits limits;
          limits.move_overhead_ms = 30;
          limits.wtime_ms = clock;
          limits.btime_ms = clock;
          limits.winc_ms = increment;
          limits.binc_ms = increment;
          TimeOptions options;
          options.factor = factor;
          options.complexity = complexity;
          const TimeBudget budget = compute_time_budget(true, limits, options);
          const long long reserve =
              std::max(220LL, std::min(320LL, clock / 24));
          const long long spendable = clock - 30 - reserve;
          CHECK(budget.soft_ms >= 1);
          CHECK(budget.soft_ms <= budget.hard_ms);
          CHECK(budget.hard_ms <= spendable);
          for (long long latency : latencies) {
            CHECK(clock - budget.hard_ms - latency >= 100);
          }
        }
      }
    }
  }
}

TEST(search_keeps_partial_depth_one_candidates_on_clock_deadline) {
  Board board = make_board(
      "r1bq1rk1/pp2bppp/2n1pn2/2pp4/3P4/2PBPN2/PP1N1PPP/"
      "R1BQ1RK1 w - - 0 8");
  MoveList legal;
  generate_legal_moves(board, legal);

  // A zero hard deadline expires at the first 64-node stop check during
  // depth 1, after only a few tactical root moves have been scored.
  SearchLimits limits;
  limits.soft_time_ms = 0;
  limits.hard_time_ms = 0;
  limits.keep_partial_first = true;
  const SearchResult result = run_search(board, limits);

  CHECK(result.stopped);
  CHECK_EQ(result.depth, 1);
  CHECK(!result.candidates.empty());
  CHECK(result.candidates.size() < static_cast<std::size_t>(legal.count));
  CHECK(result.candidates[0].move == result.best_move);
  CHECK_EQ(result.score, result.candidates[0].score);
  CHECK_EQ(result.iteration_scores.size(), std::size_t{1});
  CHECK_EQ(result.iteration_scores[0], result.score);
  for (std::size_t i = 0; i < result.candidates.size(); ++i) {
    const RootCandidate& candidate = result.candidates[i];
    CHECK(is_legal_move(board, candidate.move));
    CHECK_EQ(candidate.depth, 1);
    CHECK_EQ(candidate.shallow_depth, 1);
    CHECK_EQ(candidate.shallow_score, candidate.score);
    if (i > 0) {
      CHECK(result.candidates[i - 1].score >= candidate.score);
    }
  }
}

TEST(search_discards_partial_depth_one_without_clock_opt_in) {
  Board board = make_board(
      "r1bq1rk1/pp2bppp/2n1pn2/2pp4/3P4/2PBPN2/PP1N1PPP/"
      "R1BQ1RK1 w - - 0 8");
  SearchLimits limits;
  limits.soft_time_ms = 0;
  limits.hard_time_ms = 0;
  limits.keep_partial_first = false;
  const SearchResult result = run_search(board, limits);

  CHECK(result.stopped);
  CHECK_EQ(result.depth, 0);
  CHECK(result.candidates.empty());
  CHECK(is_legal_move(board, result.best_move));
}

TEST(search_node_limit_never_keeps_partial_depth_one) {
  Board board;
  board.set_startpos();
  SearchLimits limits;
  limits.nodes = 1;
  limits.keep_partial_first = true;
  const SearchResult result = run_search(board, limits);

  CHECK(result.stopped);
  CHECK_EQ(result.depth, 0);
  CHECK(result.candidates.empty());
  CHECK(is_legal_move(board, result.best_move));
}

TEST(search_complete_depth_one_keeps_full_candidate_list) {
  Board board;
  board.set_startpos();
  MoveList legal;
  generate_legal_moves(board, legal);
  SearchLimits limits;
  limits.depth = 1;
  limits.soft_time_ms = 0;
  limits.hard_time_ms = 500;
  limits.keep_partial_first = true;
  const SearchResult result = run_search(board, limits);

  CHECK(!result.stopped);
  CHECK_EQ(result.depth, 1);
  CHECK_EQ(result.candidates.size(),
           static_cast<std::size_t>(legal.count));
  CHECK_EQ(result.iteration_scores.size(), std::size_t{1});
  for (const RootCandidate& candidate : result.candidates) {
    CHECK(is_legal_move(board, candidate.move));
    CHECK_EQ(candidate.depth, 1);
  }
  CHECK(result.candidates[0].move == result.best_move);
}
