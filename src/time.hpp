#pragma once

namespace nesolagus {

// Time-related fields from a UCI `go` command. Negative values mean "not
// provided" for the clock/movetime fields. All values are already validated
// by the UCI parser.
struct TimeLimits {
  long long wtime_ms = -1;
  long long btime_ms = -1;
  long long winc_ms = 0;
  long long binc_ms = 0;
  int movestogo = 0;
  long long movetime_ms = -1;
  int move_overhead_ms = 30;
};

struct TimeBudget {
  long long soft_ms = -1;  // stop starting new iterations after this; -1 = none
  long long hard_ms = -1;  // abort the running search at this deadline; -1 = none
};

// Optional pre-search scaling. Defaults reproduce the Phase 2 allocation.
struct TimeOptions {
  double factor = 1.0;      // level `time_factor`
  double complexity = 0.0;  // 0..1 pre-search complexity bonus
};

// Computes safe soft/hard millisecond budgets for the side to move.
// `movetime_ms` overrides the clock fields. `options.factor` and the
// complexity bonus scale the planned budget, while the hard budget never
// exceeds 80% of the spendable clock (50% when spendable <= 400 ms). In clock
// mode the spendable clock is the remaining time minus MoveOverhead and a
// fixed 200 ms safety margin; when nothing is spendable both budgets are 0.
TimeBudget compute_time_budget(bool white_to_move, const TimeLimits& limits,
                               const TimeOptions& options = {});

// Low-time pressure in [0, 1]: 0 when the usable clock/movetime is >= 2 s,
// rising linearly to 1 when no usable time remains. Returns 0 without a clock.
double compute_time_pressure(bool white_to_move, const TimeLimits& limits);

}  // namespace nesolagus
