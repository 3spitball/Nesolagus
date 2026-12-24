#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <limits>
#include <string>
#include <vector>

#include "board.hpp"
#include "movegen.hpp"
#include "presets.hpp"
#include "search.hpp"
#include "select.hpp"
#include "test_framework.hpp"
#include "time.hpp"

namespace {

using namespace nesolagus;

Board make_board(const std::string& fen) {
  Board board;
  const bool ok = board.set_fen(fen);
  CHECK(ok);
  return board;
}

Move legal_move(Board& board, const std::string& uci) {
  Move move;
  const bool ok = parse_uci_move(board, uci, move);
  CHECK(ok);
  return move;
}

RootCandidate candidate(Move move, int deep, int shallow) {
  RootCandidate c;
  c.move = move;
  c.score = deep;
  c.shallow_score = shallow;
  c.shallow_depth = 2;
  c.depth = 4;
  return c;
}

SearchResult result_from(const std::vector<RootCandidate>& list,
                         const std::vector<int>& history = {}) {
  SearchResult result;
  result.candidates = list;
  if (!result.candidates.empty()) {
    result.best_move = result.candidates[0].move;
    result.score = result.candidates[0].score;
    result.depth = result.candidates[0].depth;
  }
  result.iteration_scores = history;
  return result;
}

SearchResult result_from(std::initializer_list<RootCandidate> list,
                         const std::vector<int>& history = {}) {
  return result_from(std::vector<RootCandidate>(list), history);
}

SelectionContext context_for(int level, Style style, long long seed,
                             double pressure = 0.0) {
  SelectionContext context;
  context.level = level;
  context.style = style;
  context.seed = seed;
  context.time_pressure = pressure;
  return context;
}

double probability_sum(const SelectionDecision& decision) {
  double sum = 0.0;
  for (const SelectionCandidate& c : decision.candidates) {
    sum += c.probability;
  }
  return sum;
}

int index_of_move(const SelectionDecision& decision, Move move) {
  for (std::size_t i = 0; i < decision.candidates.size(); ++i) {
    if (decision.candidates[i].move == move) return static_cast<int>(i);
  }
  return -1;
}

}  // namespace

TEST(rng_is_deterministic_and_bounded) {
  Rng a(1234567), b(1234567), c(7654321);
  bool different = false;
  for (int i = 0; i < 8; ++i) {
    const uint64_t x = a.next_u64();
    CHECK_EQ(x, b.next_u64());
    if (x != c.next_u64()) different = true;
  }
  CHECK(different);

  Rng uniform(42);
  double sum = 0.0;
  const int samples = 20000;
  for (int i = 0; i < samples; ++i) {
    const double value = uniform.uniform01();
    CHECK(value >= 0.0);
    CHECK(value < 1.0);
    sum += value;
  }
  const double mean = sum / samples;
  CHECK(mean > 0.49 && mean < 0.51);

  Rng normal(99);
  double zsum = 0.0;
  double zsq = 0.0;
  for (int i = 0; i < samples; ++i) {
    const double z = normal.gaussian();
    CHECK(std::isfinite(z));
    zsum += z;
    zsq += z * z;
  }
  const double zmean = zsum / samples;
  const double zvar = zsq / samples - zmean * zmean;
  CHECK(std::fabs(zmean) < 0.05);
  CHECK(zvar > 0.95 && zvar < 1.05);

  Rng first(7), second(7);
  CHECK_EQ(first.gaussian(), second.gaussian());
  CHECK_EQ(first.gaussian(), second.gaussian());
  CHECK_EQ(first.gaussian(), second.gaussian());

  Board start;
  start.set_startpos();
  Board other = make_board(
      "rnbqkbnr/pppppppp/8/8/4P3/8/PPPP1PPP/RNBQKBNR b KQkq e3 0 1");
  CHECK_EQ(derive_seed(42, start), derive_seed(42, start));
  CHECK(derive_seed(42, start) != derive_seed(43, start));
  CHECK(derive_seed(42, start) != derive_seed(42, other));
  CHECK(derive_seed(42, start) != derive_seed(0, start));
  CHECK(derive_seed(0, start) != derive_seed(0, start));
  CHECK(mix_seed(1, 2) != mix_seed(2, 1));
}

TEST(level_presets_are_valid_and_monotonic) {
  CHECK_EQ(kMinLevel, 1);
  CHECK_EQ(kMaxLevel, 8);
  CHECK_EQ(kDefaultLevel, 6);
  CHECK_EQ(kLevelCount, 8);
  for (int level = kMinLevel; level <= kMaxLevel; ++level) {
    const LevelPreset& p = level_preset(level);
    CHECK(p.max_depth >= 1 && p.max_depth <= 64);
    CHECK(p.time_factor > 0.0 && p.time_factor <= 2.0);
    CHECK(p.shortlist_margin_cp > 0);
    CHECK(p.temperature_cp > 0.0);
    CHECK(p.noise_cp >= 0.0);
    CHECK(p.mistake_prob > 0.0 && p.mistake_prob < 1.0);
    CHECK(p.mistake_severity_cp > 0);
    if (level > kMinLevel) {
      const LevelPreset& q = level_preset(level - 1);
      CHECK(p.max_depth > q.max_depth);
      CHECK(p.time_factor > q.time_factor);
      CHECK(p.shortlist_margin_cp < q.shortlist_margin_cp);
      CHECK(p.temperature_cp < q.temperature_cp);
      CHECK(p.noise_cp < q.noise_cp);
      CHECK(p.mistake_prob < q.mistake_prob);
      CHECK(p.mistake_severity_cp < q.mistake_severity_cp);
    }
  }
  CHECK(&level_preset(0) == &level_preset(kMinLevel));
  CHECK(&level_preset(99) == &level_preset(kMaxLevel));
}

TEST(v1_preset_table_is_frozen) {
  // Exact v1 values (see docs/HUMANLIKENESS.md). Changing any entry requires
  // a behavior release, updated calibration evidence, and this expected table.
  struct Expected {
    int max_depth;
    double time_factor;
    int margin;
    double temperature;
    double noise;
    double mistake_prob;
    int severity;
  };
  const Expected expected[kLevelCount] = {
      {2, 0.45, 180, 140.0, 90.0, 0.300, 300},
      {3, 0.55, 155, 115.0, 75.0, 0.240, 260},
      {4, 0.65, 130, 95.0, 62.0, 0.180, 225},
      {5, 0.75, 110, 78.0, 50.0, 0.135, 190},
      {6, 0.88, 90, 62.0, 40.0, 0.095, 155},
      {8, 1.00, 72, 48.0, 30.0, 0.065, 125},
      {10, 1.12, 58, 36.0, 22.0, 0.040, 95},
      {12, 1.25, 45, 26.0, 15.0, 0.022, 70},
  };
  for (int i = 0; i < kLevelCount; ++i) {
    const LevelPreset& p = kLevelPresets[i];
    CHECK_EQ(p.max_depth, expected[i].max_depth);
    CHECK_EQ(p.time_factor, expected[i].time_factor);
    CHECK_EQ(p.shortlist_margin_cp, expected[i].margin);
    CHECK_EQ(p.temperature_cp, expected[i].temperature);
    CHECK_EQ(p.noise_cp, expected[i].noise);
    CHECK_EQ(p.mistake_prob, expected[i].mistake_prob);
    CHECK_EQ(p.mistake_severity_cp, expected[i].severity);
  }
}

TEST(time_budget_options_and_pressure) {
  TimeLimits limits;
  limits.move_overhead_ms = 30;
  limits.wtime_ms = 1000;
  limits.btime_ms = 1000;
  const TimeBudget base = compute_time_budget(true, limits);
  // reserve = clamp(1000/24, 220, 320) = 220; spendable = 970 - 220 = 750;
  // base = 750/64 = 11; soft = round(11 * 0.25) = 3; hard = 3 + 2 + 0 = 5.
  CHECK_EQ(base.soft_ms, 3);
  CHECK_EQ(base.hard_ms, 5);

  TimeOptions options;
  options.factor = 0.5;
  const TimeBudget half = compute_time_budget(true, limits, options);
  CHECK_EQ(half.soft_ms, 1);
  CHECK_EQ(half.hard_ms, 3);

  options.factor = 1.0;
  options.complexity = 1.0;
  const TimeBudget complex = compute_time_budget(true, limits, options);
  // complexity 1.0 -> multiplier 0.25 + 0.62 + 2.20 = 3.07.
  CHECK_EQ(complex.soft_ms, 34);
  CHECK_EQ(complex.hard_ms, 44);
  CHECK(complex.soft_ms > base.soft_ms);

  // A huge factor caps the single move at the smooth 80% cap of spendable.
  limits.movestogo = 1;
  TimeOptions fast;
  fast.factor = 4.0;
  fast.complexity = 1.0;
  const TimeBudget capped = compute_time_budget(true, limits, fast);
  CHECK_EQ(capped.soft_ms, 596);
  CHECK_EQ(capped.hard_ms, 596);
  CHECK(capped.hard_ms <= 1000 - 30 - 220);
  limits.movestogo = 0;

  // The adaptive reserve floor is 220 ms above MoveOverhead; at or below it
  // the budget is zero and UCI takes the synchronous emergency path.
  TimeLimits floor_clock;
  floor_clock.move_overhead_ms = 30;
  floor_clock.wtime_ms = 250;  // usable 220 == reserve 220
  const TimeBudget floor_budget = compute_time_budget(true, floor_clock);
  CHECK_EQ(floor_budget.soft_ms, 0);
  CHECK_EQ(floor_budget.hard_ms, 0);
  TimeOptions low_boost;
  low_boost.complexity = 1.0;
  const TimeBudget floor_boost_budget =
      compute_time_budget(true, floor_clock, low_boost);
  CHECK_EQ(floor_boost_budget.soft_ms, 0);
  CHECK_EQ(floor_boost_budget.hard_ms, 0);
  floor_clock.wtime_ms = 251;  // usable 221 -> spendable 1
  const TimeBudget tiny_budget = compute_time_budget(true, floor_clock);
  CHECK_EQ(tiny_budget.soft_ms, 1);
  CHECK_EQ(tiny_budget.hard_ms, 1);

  // The reserve grows as remaining/24 above ~5.3 s and saturates at 320 ms.
  TimeLimits long_clock;
  long_clock.move_overhead_ms = 0;
  long_clock.wtime_ms = 10000;
  long_clock.movestogo = 1;
  TimeOptions huge_factor;
  huge_factor.factor = 100.0;
  huge_factor.complexity = 1.0;
  const TimeBudget reserve_cap =
      compute_time_budget(true, long_clock, huge_factor);
  // reserve = min(320, 10000/24) = 320 -> spendable 9680 -> cap 80% = 7744.
  CHECK_EQ(reserve_cap.soft_ms, 7744);
  CHECK_EQ(reserve_cap.hard_ms, 7744);
  long_clock.wtime_ms = 6000;  // reserve = 250 -> spendable 5750 -> cap 4600
  const TimeBudget reserve_mid =
      compute_time_budget(true, long_clock, huge_factor);
  CHECK_EQ(reserve_mid.soft_ms, 4600);
  CHECK_EQ(reserve_mid.hard_ms, 4600);
  long_clock.wtime_ms = 5300;  // reserve = 220 -> spendable 5080
  CHECK_EQ(compute_time_budget(true, long_clock, huge_factor).soft_ms, 4064);
  long_clock.wtime_ms = 5304;  // reserve = 221 -> spendable 5083
  CHECK_EQ(compute_time_budget(true, long_clock, huge_factor).soft_ms, 4066);

  // The single-move cap rises smoothly from 50% at 150 ms spendable to 80% at
  // 800 ms spendable (no 400 ms cliff).
  TimeLimits cap_clock;
  cap_clock.move_overhead_ms = 30;
  cap_clock.movestogo = 1;
  cap_clock.wtime_ms = 400;  // spendable 150 -> 50% cap
  TimeBudget cap = compute_time_budget(true, cap_clock, huge_factor);
  CHECK_EQ(cap.soft_ms, 75);
  CHECK_EQ(cap.hard_ms, 75);
  cap_clock.wtime_ms = 650;  // spendable 400 -> smooth cap 240
  cap = compute_time_budget(true, cap_clock, huge_factor);
  CHECK_EQ(cap.soft_ms, 240);
  CHECK_EQ(cap.hard_ms, 240);
  cap_clock.wtime_ms = 1000;  // spendable 750 -> smooth cap 596
  cap = compute_time_budget(true, cap_clock, huge_factor);
  CHECK_EQ(cap.soft_ms, 596);
  CHECK_EQ(cap.hard_ms, 596);
  CHECK(cap.hard_ms > 750 / 2);
  CHECK(cap.hard_ms < 750 * 4 / 5);
  cap_clock.wtime_ms = 1050;  // spendable 800 -> 80% cap
  cap = compute_time_budget(true, cap_clock, huge_factor);
  CHECK_EQ(cap.soft_ms, 640);
  CHECK_EQ(cap.hard_ms, 640);

  // Low clock with increment: horizon 40 and 3/4 of the increment.
  TimeLimits low_clock;
  low_clock.move_overhead_ms = 30;
  low_clock.wtime_ms = 500;
  low_clock.winc_ms = 50;
  // spendable 250; base = 250/40 + floor(50*3/4) = 6 + 37 = 43.
  const TimeBudget low_budget = compute_time_budget(true, low_clock);
  CHECK_EQ(low_budget.soft_ms, 11);
  CHECK_EQ(low_budget.hard_ms, 15);
  const TimeBudget low_boost_low_budget =
      compute_time_budget(true, low_clock, low_boost);
  CHECK_EQ(low_boost_low_budget.soft_ms, 130);  // capped at 50%-ish cap 130
  CHECK_EQ(low_boost_low_budget.hard_ms, 130);

  TimeLimits stalled;
  stalled.move_overhead_ms = 30;
  stalled.wtime_ms = 10;  // usable = 0 -> no time to spend
  const TimeBudget stalled_budget = compute_time_budget(true, stalled);
  CHECK_EQ(stalled_budget.soft_ms, 0);
  CHECK_EQ(stalled_budget.hard_ms, 0);

  TimeLimits movetime;
  movetime.move_overhead_ms = 30;
  movetime.movetime_ms = 100;
  TimeOptions half_time;
  half_time.factor = 0.5;
  const TimeBudget mt_half = compute_time_budget(true, movetime, half_time);
  CHECK_EQ(mt_half.soft_ms, 35);
  CHECK_EQ(mt_half.hard_ms, 35);
  const TimeBudget mt_full =
      compute_time_budget(true, movetime, TimeOptions{});
  CHECK_EQ(mt_full.soft_ms, 70);
  CHECK_EQ(mt_full.hard_ms, 70);
  TimeOptions boosted;
  boosted.complexity = 1.0;
  const TimeBudget mt_boosted = compute_time_budget(true, movetime, boosted);
  CHECK_EQ(mt_boosted.soft_ms, 70);  // never exceeds the usable movetime
  CHECK_EQ(mt_boosted.hard_ms, 70);
  TimeOptions boosted_half;
  boosted_half.factor = 0.5;
  boosted_half.complexity = 1.0;
  const TimeBudget mt_boosted_half =
      compute_time_budget(true, movetime, boosted_half);
  CHECK_EQ(mt_boosted_half.soft_ms, 46);  // round(70 * 0.5 * 1.3)
  CHECK_EQ(mt_boosted_half.hard_ms, 46);

  TimeLimits none;
  none.move_overhead_ms = 30;
  CHECK_EQ(compute_time_pressure(true, none), 0.0);

  TimeLimits rich;
  rich.move_overhead_ms = 30;
  rich.wtime_ms = 100000;
  CHECK_EQ(compute_time_pressure(true, rich), 0.0);

  TimeLimits one_second;
  one_second.move_overhead_ms = 30;
  one_second.wtime_ms = 1000;
  CHECK(std::fabs(compute_time_pressure(true, one_second) - 0.515) < 1e-9);

  TimeLimits low;
  low.move_overhead_ms = 30;
  low.wtime_ms = 100;
  CHECK(std::fabs(compute_time_pressure(true, low) - 0.965) < 1e-9);

  TimeLimits mt_low;
  mt_low.move_overhead_ms = 30;
  mt_low.movetime_ms = 100;
  CHECK(std::fabs(compute_time_pressure(true, mt_low) - 0.965) < 1e-9);

  TimeLimits dead;
  dead.move_overhead_ms = 30;
  dead.movetime_ms = 10;
  CHECK_EQ(compute_time_pressure(true, dead), 1.0);

  TimeLimits wrong_side;
  wrong_side.move_overhead_ms = 30;
  wrong_side.wtime_ms = 100;
  CHECK_EQ(compute_time_pressure(false, wrong_side), 0.0);
}

TEST(time_budget_pre_search_complexity_curve) {
  // Clock 10000, overhead 30, reserve 320 => spendable 9650, base 150.
  TimeLimits limits;
  limits.move_overhead_ms = 30;
  limits.wtime_ms = 10000;
  TimeOptions options;

  const struct {
    double complexity;
    long long soft;
    long long hard;
  } expected[] = {
      {0.0, 38, 49},     {0.25, 61, 78},   {0.60, 93, 118},
      {0.675, 100, 127}, {0.72, 269, 338}, {0.75, 437, 548},
      {1.0, 461, 578},
  };
  for (const auto& row : expected) {
    options.factor = 1.0;
    options.complexity = row.complexity;
    const TimeBudget budget = compute_time_budget(true, limits, options);
    CHECK_EQ(budget.soft_ms, row.soft);
    CHECK_EQ(budget.hard_ms, row.hard);
  }

  // Level factors scale the budget linearly while the cap is not binding.
  options.factor = 0.45;
  options.complexity = 0.75;
  const TimeBudget low_level = compute_time_budget(true, limits, options);
  CHECK_EQ(low_level.soft_ms, 197);
  CHECK_EQ(low_level.hard_ms, 248);
  options.factor = 1.25;
  const TimeBudget high_level = compute_time_budget(true, limits, options);
  CHECK_EQ(high_level.soft_ms, 547);
  CHECK_EQ(high_level.hard_ms, 685);

  // NaN clamps to 0 in the documented ways; infinite factor saturates at cap.
  options.factor = 1.0;
  options.complexity = std::numeric_limits<double>::quiet_NaN();
  const TimeBudget nan_complexity =
      compute_time_budget(true, limits, options);
  CHECK_EQ(nan_complexity.soft_ms, 38);
  CHECK_EQ(nan_complexity.hard_ms, 49);

  options.factor = std::numeric_limits<double>::quiet_NaN();
  options.complexity = 0.0;
  const TimeBudget nan_factor = compute_time_budget(true, limits, options);
  CHECK_EQ(nan_factor.soft_ms, 1);
  CHECK_EQ(nan_factor.hard_ms, 3);

  options.factor = std::numeric_limits<double>::infinity();
  const TimeBudget inf_factor = compute_time_budget(true, limits, options);
  CHECK_EQ(inf_factor.soft_ms, 7720);  // 80% of spendable 9650
  CHECK_EQ(inf_factor.hard_ms, 7720);
}

TEST(simulated_clock_sequences_stay_safe_and_never_fallback) {
  const double pattern[] = {0.0, 0.25, 0.30, 0.45,
                            0.525, 0.60, 0.675, 0.75};
  struct Scenario {
    long long start_ms;
    long long inc_ms;
    int moves;
    bool spend_hard;
    long long latency_ms;
  };
  const Scenario scenarios[] = {
      {1000, 0, 50, false, 5},      // 1+0, soft targets, 5 ms injected latency
      {3000, 2000, 80, true, 20},   // 3+2, worst-case hard spend, 20 ms latency
      {5000, 3000, 100, true, 20},  // 5+3, worst-case hard spend, 20 ms latency
  };
  for (const Scenario& scenario : scenarios) {
    for (int level = 0; level < kLevelCount; ++level) {
      long long remaining = scenario.start_ms;
      TimeOptions options;
      options.factor = kLevelPresets[level].time_factor;
      for (int move = 0; move < scenario.moves; ++move) {
        TimeLimits limits;
        limits.move_overhead_ms = 30;
        limits.wtime_ms = remaining;
        limits.btime_ms = remaining;
        limits.winc_ms = scenario.inc_ms;
        limits.binc_ms = scenario.inc_ms;
        options.complexity = pattern[move % 8];
        const TimeBudget budget = compute_time_budget(true, limits, options);
        const long long reserve =
            std::max(220LL, std::min(320LL, remaining / 24));
        const long long spendable =
            std::max(0LL, remaining - limits.move_overhead_ms - reserve);
        CHECK(spendable > 0);
        CHECK(budget.soft_ms >= 1);
        CHECK(budget.soft_ms <= budget.hard_ms);
        CHECK(budget.hard_ms <= spendable);
        // Reserve floor covers the 120 ms latency allowance plus the 100 ms
        // own-clock margin gate at every step.
        CHECK(remaining - budget.hard_ms - 120 >= 100);
        const long long spent =
            scenario.spend_hard ? budget.hard_ms : budget.soft_ms;
        remaining =
            remaining - spent - scenario.latency_ms + scenario.inc_ms;
      }
      CHECK(remaining > 220);
    }
  }

  // movestogo ticks down 40..1 in a single sudden-death period.
  long long remaining = 60000;
  const int moves_to_go = 40;
  for (int n = moves_to_go; n >= 1; --n) {
    TimeLimits limits;
    limits.move_overhead_ms = 30;
    limits.wtime_ms = remaining;
    limits.btime_ms = remaining;
    limits.movestogo = n;
    TimeOptions options;
    options.factor = 1.0;
    options.complexity = pattern[(moves_to_go - n) % 8];
    const TimeBudget budget = compute_time_budget(true, limits, options);
    const long long reserve =
        std::max(220LL, std::min(320LL, remaining / 24));
    const long long spendable =
        std::max(0LL, remaining - limits.move_overhead_ms - reserve);
    CHECK(spendable > 0);
    CHECK(budget.soft_ms >= 1);
    CHECK(budget.soft_ms <= budget.hard_ms);
    CHECK(budget.hard_ms <= spendable);
    CHECK(remaining - budget.hard_ms - 120 >= 100);
    remaining = remaining - budget.hard_ms - 20;  // no increment
  }
  CHECK(remaining > 220);

  // Fewer moves to go never shrinks the planned budget for the same clock.
  TimeLimits tick;
  tick.move_overhead_ms = 30;
  tick.wtime_ms = 2000;
  tick.btime_ms = 2000;
  TimeOptions options;
  options.factor = 1.0;
  options.complexity = 0.6;
  long long previous_soft = -1;
  for (int n = 40; n >= 1; --n) {
    tick.movestogo = n;
    const TimeBudget budget = compute_time_budget(true, tick, options);
    CHECK(budget.soft_ms >= previous_soft);
    CHECK(budget.soft_ms <= budget.hard_ms);
    CHECK(budget.hard_ms <= 2000 - 30 - 220);
    previous_soft = budget.soft_ms;
  }
}

TEST(complexity_estimation) {
  Board lone_kings = make_board("4k3/8/8/8/8/8/8/4K3 w - - 0 1");
  CHECK_EQ(estimate_pre_search_complexity(lone_kings), 0.0);

  Board start;
  start.set_startpos();
  const double pre_start = estimate_pre_search_complexity(start);
  CHECK(pre_start > 0.10 && pre_start < 0.20);

  Board tactical = make_board(
      "r1bqkbnr/pppp1ppp/2n5/4p3/2B1P3/5Q2/PPPP1PPP/RNB1K1NR w KQkq - 4 4");
  const double pre_tactical = estimate_pre_search_complexity(tactical);
  CHECK(pre_tactical > pre_start);
  CHECK(pre_tactical <= 1.0);

  Board rook = make_board("4k3/8/8/8/8/8/8/R3K3 w Q - 0 1");
  Move a1a8 = legal_move(rook, "a1a8");
  Move a1a2 = legal_move(rook, "a1a2");

  const std::vector<RootCandidate> close = {
      candidate(a1a8, 50, 50), candidate(a1a2, 45, 45)};
  const std::vector<RootCandidate> wide = {
      candidate(a1a8, 500, 500), candidate(a1a2, 0, 0)};
  const double close_complexity =
      estimate_complexity(rook, close, {50, 50, 50});
  const double wide_complexity =
      estimate_complexity(rook, wide, {50, 50, 50});
  CHECK(close_complexity > wide_complexity);
  CHECK(close_complexity >= 0.0 && close_complexity <= 1.0);

  const double flat_swing = estimate_complexity(rook, close, {50, 50, 50});
  const double big_swing = estimate_complexity(rook, close, {50, 0, 50});
  CHECK(big_swing > flat_swing);
  CHECK(big_swing <= 1.0);
}

TEST(style_bias_is_style_consistent) {
  Board castle = make_board(
      "r3k2r/pppq1ppp/2npbn2/4p3/4P3/2NPBN2/PPPQ1PPP/R3K2R w KQkq - 0 1");
  Move e1g1 = legal_move(castle, "e1g1");
  Move d3d4 = legal_move(castle, "d3d4");
  const std::string castle_fen = castle.fen();
  const uint64_t castle_key = castle.key();

  CHECK_EQ(estimate_style_bias(castle, e1g1, Style::Balanced), 0);
  CHECK_EQ(estimate_style_bias(castle, d3d4, Style::Balanced), 0);
  const int solid_castle = estimate_style_bias(castle, e1g1, Style::Solid);
  CHECK(solid_castle > 0);
  CHECK(solid_castle <= 60);
  CHECK(estimate_style_bias(castle, e1g1, Style::Aggressive) <= 60);
  CHECK(estimate_style_bias(castle, e1g1, Style::Solid) >= -60);
  CHECK_EQ(castle.fen(), castle_fen);
  CHECK_EQ(castle.key(), castle_key);
  CHECK(castle.is_consistent());

  Board capture = make_board("q3k3/8/8/8/8/8/8/R3K3 w Q - 0 1");
  Move rxa8 = legal_move(capture, "a1a8");
  Move a1a2 = legal_move(capture, "a1a2");
  CHECK(estimate_style_bias(capture, rxa8, Style::Solid) > 0);
  CHECK(estimate_style_bias(capture, rxa8, Style::Solid) >
        estimate_style_bias(capture, a1a2, Style::Solid));
  CHECK(estimate_style_bias(capture, rxa8, Style::Aggressive) > 0);
  CHECK(estimate_style_bias(capture, rxa8, Style::Aggressive) >
        estimate_style_bias(capture, a1a2, Style::Aggressive));
  CHECK_EQ(capture.fen(), std::string("q3k3/8/8/8/8/8/8/R3K3 w Q - 0 1"));

  Board pawns = make_board("4k3/8/8/8/8/8/3PPP2/4K3 w - - 0 1");
  Move e2e4 = legal_move(pawns, "e2e4");
  Move e2e3 = legal_move(pawns, "e2e3");
  CHECK(estimate_style_bias(pawns, e2e4, Style::Aggressive) >
        estimate_style_bias(pawns, e2e3, Style::Aggressive));
  CHECK_EQ(estimate_style_bias(pawns, e2e4, Style::Balanced), 0);
  CHECK_EQ(pawns.fen(), std::string("4k3/8/8/8/8/8/3PPP2/4K3 w - - 0 1"));
}

TEST(selection_is_deterministic_and_uses_only_candidates) {
  Board board;
  board.set_startpos();
  Move e4 = legal_move(board, "e2e4");
  Move d4 = legal_move(board, "d2d4");
  Move nf3 = legal_move(board, "g1f3");
  Move a3 = legal_move(board, "a2a3");
  const SearchResult result = result_from(
      {candidate(e4, 120, 110), candidate(d4, 70, 65),
       candidate(nf3, 30, 28), candidate(a3, -400, -400)},
      {120, 116, 120, 118});

  const SelectionContext context = context_for(6, Style::Balanced, 777);
  const SelectionDecision first = select_move(board, result, context);
  const SelectionDecision second = select_move(board, result, context);
  CHECK_EQ(format_decision(first), format_decision(second));
  CHECK(first.move == second.move);
  CHECK_EQ(first.rng_seed, second.rng_seed);
  CHECK_EQ(derive_seed(777, board), first.rng_seed);

  CHECK_EQ(first.candidates.size(), std::size_t{4});
  CHECK_EQ(first.chosen_index >= 0 && first.chosen_index < 4, true);
  CHECK(first.candidates[first.chosen_index].chosen);
  CHECK(first.candidates[first.chosen_index].move == first.move);
  CHECK(std::fabs(probability_sum(first) - 1.0) < 1e-9);
  for (const SelectionCandidate& c : first.candidates) {
    CHECK_EQ(c.perceived, c.deep_score + c.style_bias + c.noise);
    CHECK(c.probability >= 0.0);
    CHECK(c.probability <= 1.0);
  }
  CHECK(first.candidates[first.chosen_index].probability > 0.0);

  bool any_different_seed = false;
  int counts[4] = {0, 0, 0, 0};
  for (long long seed = 1; seed <= 200; ++seed) {
    const SelectionDecision decision =
        select_move(board, result, context_for(6, Style::Balanced, seed));
    CHECK(decision.move == e4 || decision.move == d4 || decision.move == nf3 ||
          decision.move == a3);
    CHECK(std::fabs(probability_sum(decision) - 1.0) < 1e-9);
    CHECK(decision.candidates[decision.chosen_index].chosen);
    CHECK(decision.candidates[decision.chosen_index].move == decision.move);
    CHECK(decision.candidates[decision.chosen_index].probability > 0.0);
    int count_chosen = 0;
    for (const SelectionCandidate& c : decision.candidates) {
      CHECK_EQ(c.perceived, c.deep_score + c.style_bias + c.noise);
      if (c.chosen) ++count_chosen;
    }
    CHECK_EQ(count_chosen, 1);
    const int chosen = index_of_move(decision, decision.move);
    CHECK(chosen >= 0);
    ++counts[chosen];
    if (format_decision(decision) != format_decision(first)) {
      any_different_seed = true;
    }
  }
  CHECK(any_different_seed);
  CHECK_EQ(counts[0] + counts[1] + counts[2] + counts[3], 200);
  CHECK_EQ(counts[3], 0);
  CHECK(counts[0] > counts[1]);
  CHECK(counts[0] > counts[2]);
}

TEST(selection_style_bias_flows_into_perceived_score) {
  Board board = make_board(
      "r3k2r/pppq1ppp/2npbn2/4p3/4P3/2NPBN2/PPPQ1PPP/R3K2R w KQkq - 0 1");
  Move castle = legal_move(board, "e1g1");
  Move push = legal_move(board, "d3d4");
  const SearchResult result =
      result_from({candidate(castle, 30, 28), candidate(push, 25, 24)},
                  {30, 30, 30});
  const SelectionContext balanced = context_for(6, Style::Balanced, 31);
  const SelectionDecision base = select_move(board, result, balanced);
  CHECK_EQ(base.candidates[0].style_bias, 0);
  CHECK_EQ(base.candidates[1].style_bias, 0);

  const SelectionContext solid = context_for(6, Style::Solid, 31);
  const SelectionDecision solid_decision = select_move(board, result, solid);
  CHECK(solid_decision.candidates[0].style_bias > 0);
  Board style_board = board;
  for (const SelectionCandidate& c : solid_decision.candidates) {
    CHECK_EQ(c.perceived, c.deep_score + c.style_bias + c.noise);
    CHECK_EQ(c.style_bias, estimate_style_bias(style_board, c.move, Style::Solid));
  }
  const SelectionContext aggressive = context_for(6, Style::Aggressive, 31);
  const SelectionDecision aggressive_decision =
      select_move(board, result, aggressive);
  bool any_bias = false;
  for (const SelectionCandidate& c : aggressive_decision.candidates) {
    CHECK_EQ(c.perceived, c.deep_score + c.style_bias + c.noise);
    CHECK_EQ(c.style_bias,
             estimate_style_bias(style_board, c.move, Style::Aggressive));
    if (c.style_bias != 0) any_bias = true;
  }
  CHECK(any_bias);
  CHECK_EQ(style_board.fen(), board.fen());
  CHECK(solid_decision.style == Style::Solid);
  CHECK(aggressive_decision.style == Style::Aggressive);
  CHECK(format_decision(solid_decision).find("style=Solid") !=
        std::string::npos);
  CHECK(format_decision(aggressive_decision).find("style=Aggressive") !=
        std::string::npos);
}

TEST(selection_mistake_channel_is_tempting_and_bounded) {
  Board board;
  board.set_startpos();
  Move e4 = legal_move(board, "e2e4");
  Move d4 = legal_move(board, "d2d4");
  Move nf3 = legal_move(board, "g1f3");
  Move a3 = legal_move(board, "a2a3");
  const SearchResult result = result_from(
      {candidate(e4, 100, 100), candidate(d4, 55, 115),
       candidate(nf3, 20, 100), candidate(a3, -600, -600)},
      {100, 85, 100});

  int low_mistakes = 0;
  for (long long seed = 1; seed <= 200; ++seed) {
    const SelectionDecision decision =
        select_move(board, result, context_for(1, Style::Balanced, seed));
    CHECK(!decision.mate_lock);
    CHECK(!decision.fallback);
    CHECK(!decision.candidates[3].tempting);  // outside severity bound
    CHECK(decision.candidates[1].tempting);
    CHECK(decision.candidates[2].tempting);
    CHECK(!decision.candidates[0].tempting);
    CHECK(std::fabs(probability_sum(decision) - 1.0) < 1e-9);
    const SelectionCandidate& chosen =
        decision.candidates[decision.chosen_index];
    CHECK(chosen.move == decision.move);
    CHECK(chosen.chosen);
    CHECK(chosen.probability > 0.0);
    CHECK(chosen.move == e4 || chosen.move == d4 || chosen.move == nf3);
    if (decision.mistake_taken) {
      // A mistake always comes from the temptation pool: never the best
      // move, always a tempting move inside the severity bound.
      CHECK(chosen.move != e4);
      CHECK(chosen.deep_score < 100);
      CHECK(chosen.tempting);
      CHECK(100 - chosen.deep_score <= decision.mistake_severity_cp);
      ++low_mistakes;
    } else {
      CHECK(chosen.shortlisted);
    }
  }
  CHECK(low_mistakes > 0);
  CHECK(low_mistakes < 200);

  int high_mistakes = 0;
  for (long long seed = 1; seed <= 200; ++seed) {
    const SelectionDecision decision =
        select_move(board, result, context_for(8, Style::Balanced, seed));
    if (decision.mistake_taken) {
      const SelectionCandidate& chosen =
          decision.candidates[decision.chosen_index];
      CHECK(chosen.move != e4);
      CHECK(chosen.tempting);
      CHECK(100 - chosen.deep_score <= decision.mistake_severity_cp);
      ++high_mistakes;
    }
  }
  CHECK(high_mistakes < low_mistakes);

  const SelectionDecision calm =
      select_move(board, result, context_for(6, Style::Balanced, 9, 0.0));
  const SelectionDecision pressured =
      select_move(board, result, context_for(6, Style::Balanced, 9, 0.9));
  CHECK_EQ(calm.rng_seed, pressured.rng_seed);
  CHECK(pressured.noise_sd_cp > calm.noise_sd_cp);
  CHECK(pressured.temperature_cp > calm.temperature_cp);
  CHECK(pressured.mistake_prob > calm.mistake_prob);
  CHECK(pressured.time_pressure > calm.time_pressure);

  const SearchResult flat = result_from(result.candidates, {100, 100, 100});
  const SearchResult swinging = result_from(result.candidates, {100, 0, 100});
  const SelectionDecision flat_decision =
      select_move(board, flat, context_for(6, Style::Balanced, 9, 0.0));
  const SelectionDecision swing_decision =
      select_move(board, swinging, context_for(6, Style::Balanced, 9, 0.0));
  CHECK(swing_decision.complexity > flat_decision.complexity);
  CHECK(swing_decision.temperature_cp > flat_decision.temperature_cp);
  CHECK(swing_decision.mistake_prob > flat_decision.mistake_prob);
  CHECK(swing_decision.noise_sd_cp > flat_decision.noise_sd_cp);

  const SelectionDecision easy =
      select_move(board, result, context_for(6, Style::Balanced, 9, 0.0));
  const SelectionDecision hard =
      select_move(board, result, context_for(1, Style::Balanced, 9, 0.0));
  CHECK(hard.temperature_cp > easy.temperature_cp);
  CHECK(hard.mistake_prob > easy.mistake_prob);
  CHECK(hard.noise_sd_cp > easy.noise_sd_cp);
  CHECK(hard.complexity == easy.complexity);
}

TEST(selection_mate_lock_keeps_forced_wins_clean) {
  Board board = make_board("6k1/5ppp/8/8/8/8/5PPP/R5K1 w - - 0 1");
  Move mate = legal_move(board, "a1a8");
  Move a1a2 = legal_move(board, "a1a2");
  Move h2h3 = legal_move(board, "h2h3");
  const SearchResult result = result_from(
      {candidate(mate, kMateScore - 1, kMateScore - 1),
       candidate(a1a2, 50, 50), candidate(h2h3, 40, 40)},
      {0, 60, kMateScore - 1});

  for (long long seed = 1; seed <= 50; ++seed) {
    const SelectionDecision decision =
        select_move(board, result, context_for(1, Style::Aggressive, seed, 0.9));
    CHECK(decision.mate_lock);
    CHECK(decision.move == mate);
    CHECK_EQ(decision.chosen_index, 0);
    CHECK(!decision.mistake_taken);
    CHECK_EQ(decision.noise_sd_cp, 0.0);
    CHECK_EQ(decision.mistake_prob, 0.0);
    for (const SelectionCandidate& c : decision.candidates) {
      CHECK_EQ(c.noise, 0);
    }
    CHECK(decision.candidates[0].shortlisted);
    CHECK_EQ(decision.candidates[0].probability, 1.0);
    CHECK(!decision.candidates[1].shortlisted);
    CHECK_EQ(decision.candidates[1].probability, 0.0);
    CHECK_EQ(decision.candidates[2].probability, 0.0);
  }

  // Being mated is not a forced win: no mate lock.
  const SearchResult losing = result_from(
      {candidate(a1a2, -kMateScore + 3, -kMateScore + 3),
       candidate(h2h3, -kMateScore + 5, -kMateScore + 5)});
  const SelectionDecision lost =
      select_move(board, losing, context_for(1, Style::Balanced, 3));
  CHECK(!lost.mate_lock);
}

TEST(selection_fallback_keeps_legal_search_move) {
  Board board;
  board.set_startpos();
  Move e4 = legal_move(board, "e2e4");
  SearchResult truncated;
  truncated.best_move = e4;
  truncated.depth = 0;
  const SelectionContext context = context_for(6, Style::Balanced, 17);
  const SelectionDecision fallback = select_move(board, truncated, context);
  CHECK(fallback.fallback);
  CHECK(!fallback.mate_lock);
  CHECK(!fallback.mistake_taken);
  CHECK(fallback.move == e4);
  CHECK_EQ(fallback.chosen_index, 0);
  CHECK_EQ(fallback.candidates.size(), std::size_t{1});
  CHECK(fallback.candidates[0].chosen);
  CHECK(fallback.candidates[0].move == e4);
  CHECK_EQ(fallback.candidates[0].deep_score, 0);
  CHECK_EQ(fallback.candidates[0].probability, 1.0);
  CHECK(std::fabs(probability_sum(fallback) - 1.0) < 1e-9);
  CHECK_EQ(fallback.rng_seed, derive_seed(17, board));
  const std::string line = format_decision(fallback);
  CHECK(line.find("fallback=1") != std::string::npos);
  CHECK(line.find("move=e2e4") != std::string::npos);
  CHECK(line.find(",1.000,C]") != std::string::npos);

  const SearchResult empty;
  const SelectionDecision none = select_move(board, empty, context);
  CHECK(none.fallback);
  CHECK(none.move.is_none());
  CHECK_EQ(none.chosen_index, -1);
  CHECK(none.candidates.empty());
  CHECK(format_decision(none).find("move=0000") != std::string::npos);
}

TEST(real_search_feeds_selection_and_truncated_search_falls_back) {
  Board board;
  board.set_startpos();
  Searcher searcher;
  std::atomic<bool> stop{false};
  SearchLimits limits;
  limits.depth = 3;
  const SearchResult result = searcher.search(board, limits, stop);
  CHECK_EQ(result.depth, 3);
  CHECK_EQ(result.candidates.size(), std::size_t{20});
  CHECK_EQ(result.iteration_scores.size(), std::size_t{3});
  CHECK_EQ(result.iteration_scores.back(), result.score);
  CHECK(result.candidates[0].move == result.best_move);
  CHECK_EQ(result.candidates[0].score, result.score);
  for (std::size_t i = 0; i < result.candidates.size(); ++i) {
    const RootCandidate& c = result.candidates[i];
    CHECK_EQ(c.depth, 3);
    CHECK(c.shallow_depth >= 1 && c.shallow_depth <= 2);
    if (i > 0) CHECK(result.candidates[i - 1].score >= c.score);
  }
  CHECK_EQ(board.fen(), std::string(Board::kStartFen));

  const SelectionContext context = context_for(6, Style::Solid, 9);
  const SelectionDecision decision = select_move(board, result, context);
  CHECK(!decision.fallback);
  CHECK(!decision.move.is_none());
  const int index = index_of_move(decision, decision.move);
  CHECK(index >= 0);
  CHECK(decision.candidates[index].chosen);
  CHECK(decision.complexity >= 0.0 && decision.complexity <= 1.0);

  SearchLimits tiny;
  tiny.nodes = 1;
  searcher.clear();
  const SearchResult truncated = searcher.search(board, tiny, stop);
  CHECK(truncated.candidates.empty());
  CHECK(truncated.iteration_scores.empty());
  CHECK(!truncated.best_move.is_none());
  const SelectionDecision fallback = select_move(board, truncated, context);
  CHECK(fallback.fallback);
  CHECK(fallback.move == truncated.best_move);
  MoveList legal;
  generate_legal_moves(board, legal);
  bool legal_move_found = false;
  for (int i = 0; i < legal.count; ++i) {
    if (legal[i] == fallback.move) legal_move_found = true;
  }
  CHECK(legal_move_found);
  CHECK_EQ(board.fen(), std::string(Board::kStartFen));
}

TEST(decision_log_contains_required_fields) {
  Board board;
  board.set_startpos();
  Move e4 = legal_move(board, "e2e4");
  Move d4 = legal_move(board, "d2d4");
  const SearchResult result = result_from(
      {candidate(e4, 60, 55), candidate(d4, 40, 38)}, {60, 58, 60});
  const SelectionDecision decision =
      select_move(board, result, context_for(6, Style::Balanced, 5));
  const std::string line = format_decision(decision);
  CHECK(line.rfind("info string decision ", 0) == 0);
  CHECK(line.find('\n') == std::string::npos);
  CHECK(line.find("move=" + move_to_uci(decision.move) + " best=") !=
        std::string::npos);
  CHECK(line.find("level=6") != std::string::npos);
  CHECK(line.find("style=Balanced") != std::string::npos);
  CHECK(line.find("complexity=") != std::string::npos);
  CHECK(line.find("pressure=") != std::string::npos);
  CHECK(line.find("noise_sd=") != std::string::npos);
  CHECK(line.find("temp=") != std::string::npos);
  CHECK(line.find("mistake_p=") != std::string::npos);
  CHECK(line.find("severity=") != std::string::npos);
  CHECK(line.find("mistake=0") != std::string::npos);
  CHECK(line.find("mate_lock=0") != std::string::npos);
  CHECK(line.find("fallback=0") != std::string::npos);
  CHECK(line.find("book=0") != std::string::npos);
  CHECK(line.find("rng=") != std::string::npos);
  CHECK(line.find("shortlist=") != std::string::npos);
  CHECK(line.find("candidates=[") != std::string::npos);
  CHECK(line.find(move_to_uci(e4) + ":") != std::string::npos);
  CHECK(line.find(",SC") != std::string::npos ||
        line.find(",STC") != std::string::npos);

  SelectionDecision book;
  book.book = true;
  book.move = e4;
  book.level = 4;
  book.style = Style::Solid;
  SelectionCandidate chosen;
  chosen.move = e4;
  chosen.probability = 1.0;
  chosen.chosen = true;
  book.candidates.push_back(chosen);
  book.chosen_index = 0;
  const std::string book_line = format_decision(book);
  CHECK(book_line.find("book=1") != std::string::npos);
  CHECK(book_line.find("move=e2e4") != std::string::npos);
  CHECK(book_line.find("level=4") != std::string::npos);
  CHECK(book_line.find(",1.000,C]") != std::string::npos);
}
