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
//
// `movetime_ms` overrides the clock fields and keeps its fixed-limit mapping:
// soft = hard = round(usable * factor * (1 + 0.30 * complexity)), where
// usable = max(0, movetime - MoveOverhead), capped at usable.
//
// In clock mode the budget:
// - leaves an adaptive reserve on top of MoveOverhead: 220 ms floor (120 ms
//   response-latency allowance + 100 ms required own-clock margin), growing as
//   remaining/24 up to 320 ms for long clocks; remaining at or below the floor
//   yields {0, 0} for the synchronous emergency path;
// - splits spendable = remaining - MoveOverhead - reserve across a horizon
//   (movestogo, else 64 in sudden death or 40 with increment) plus 3/4 of the
//   increment;
// - scales by factor * (0.25 + 0.62*complexity + steep high-complexity boost
//   over 0.69..0.75);
// - caps a single move with a smooth 50%..80% fraction of spendable over
//   150..800 ms, and sets hard = min(cap, soft + max(2, soft/4)).
//
// Clock-mode searches may keep completed depth-1 root scores when the hard
// deadline interrupts the first iteration (see SearchLimits).
TimeBudget compute_time_budget(bool white_to_move, const TimeLimits& limits,
                               const TimeOptions& options = {});

// Low-time pressure in [0, 1]: 0 when the usable clock/movetime is >= 2 s,
// rising linearly to 1 when no usable time remains. Returns 0 without a clock.
double compute_time_pressure(bool white_to_move, const TimeLimits& limits);

}  // namespace nesolagus
