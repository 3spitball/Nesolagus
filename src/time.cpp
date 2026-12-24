#include "time.hpp"

#include <algorithm>
#include <limits>

namespace nesolagus {
namespace {

constexpr double kPressureHorizonMs = 2000.0;
constexpr double kMovetimeComplexityBonus = 0.30;
// Clock-mode pre-search complexity reallocates time from quiet positions
// (short depth-1 work) to tactical/high-branching positions. The multiplier is
// 0.25 * factor at complexity 0, 0.62 at 0.60, 0.67 at 0.675, and 2.915 at
// 0.75, where the steep high tier reserves extra time for the most tactical
// positions. Fixed-movetime mapping stays on kMovetimeComplexityBonus.
constexpr double kComplexityBaseScale = 0.25;
constexpr double kComplexitySlope = 0.62;
constexpr double kComplexityBoostHeight = 2.20;
constexpr double kComplexityBoostStart = 0.69;
constexpr double kComplexityBoostEnd = 0.75;
// Worst-case non-search response latency measured on the local 4-game
// concurrent 1+0 matrix was ~112 ms (a 178 ms log latency around a 66 ms
// search). Reserve 120 ms for that scheduling/pipe latency plus the 100 ms
// minimum own-clock margin required by the Phase 2 gate. This is a floor:
// reserve grows gently for clocks above ~5 s (remaining / 24) and saturates
// at 320 ms.
constexpr long long kResponseLatencyAllowanceMs = 120;
constexpr long long kRequiredClockMarginMs = 100;
constexpr long long kReserveFloorMs =
    kResponseLatencyAllowanceMs + kRequiredClockMarginMs;
constexpr long long kReserveCapMs = 320;
constexpr long long kReserveHorizonDivisor = 24;
// Sudden death has to survive a typical 50-60 move game without sliding into
// the emergency floor. With increment, the increment term supplies most of the
// budget so a shorter remaining-clock horizon is appropriate.
constexpr long long kSuddenDeathHorizon = 64;
constexpr long long kIncrementHorizon = 40;

// Fraction of spendable time that may be committed to one move rises smoothly
// from 50% (tiny clocks) to 80% (>= 800 ms spendable), removing the old 400 ms
// cliff.
constexpr double kCapLowFraction = 0.50;
constexpr double kCapHighFraction = 0.80;
constexpr double kCapRampStartMs = 150.0;
constexpr double kCapRampEndMs = 800.0;
// A completed iteration may overshoot the soft target slightly; keep that
// overshoot proportional to the planned move and bounded by a small absolute
// minimum so late low-clock budgets shrink instead of pinning at a flat value.
constexpr long long kIterationSlackMinMs = 2;
constexpr long long kIterationSlackDivisor = 4;

double clamp01(double value) {
  if (!(value > 0.0)) return 0.0;  // also maps NaN to 0
  return value > 1.0 ? 1.0 : value;
}

double smooth_step01(double value) {
  const double t = clamp01(value);
  return t * t * (3.0 - 2.0 * t);
}

// Floor(value * num / den) for nonnegative values and num <= den without
// overflowing the intermediate product.
long long mul_div_floor(long long value, long long num, long long den) {
  return (value / den) * num + ((value % den) * num) / den;
}

long long sat_add(long long a, long long b) {
  const long long max = std::numeric_limits<long long>::max();
  if (a > max - b) return max;
  return a + b;
}

long long usable_time_ms(bool white_to_move, const TimeLimits& limits,
                         bool& clock_known) {
  const long long overhead = std::max(0, limits.move_overhead_ms);
  if (limits.movetime_ms >= 0) {
    clock_known = true;
    return std::max<long long>(0, limits.movetime_ms - overhead);
  }
  const long long remaining = white_to_move ? limits.wtime_ms : limits.btime_ms;
  if (remaining < 0) {
    clock_known = false;
    return 0;
  }
  clock_known = true;
  return std::max<long long>(0, remaining - overhead);
}

long long scale_ms(long long value, double scale, long long cap) {
  if (value <= 0 || cap <= 0 || !(scale > 0.0)) return 0;
  const double scaled = static_cast<double>(value) * scale;
  if (!(scaled > 0.0)) return 0;  // NaN or underflow
  const double cap_d = static_cast<double>(cap);
  if (scaled >= cap_d) return cap;
  const double rounded = scaled + 0.5;
  // Guard before the cast: doubles at or above double(cap) (including
  // LLONG_MAX rounding up to 2^63) would be out of range for long long.
  if (!(rounded < cap_d)) return cap;
  const long long result = static_cast<long long>(rounded);
  return std::max(0LL, std::min(result, cap));
}

long long clock_reserve_ms(long long remaining) {
  if (remaining <= 0) return kReserveFloorMs;
  const long long horizon = remaining / kReserveHorizonDivisor;
  return std::max(kReserveFloorMs, std::min(kReserveCapMs, horizon));
}

long long smooth_cap_ms(long long spendable) {
  if (spendable <= 0) return 0;
  if (spendable < 2) return 1;
  const double s = static_cast<double>(spendable);
  const double t =
      clamp01((s - kCapRampStartMs) / (kCapRampEndMs - kCapRampStartMs));
  const double eased = t * t * (3.0 - 2.0 * t);
  const double fraction =
      kCapLowFraction + (kCapHighFraction - kCapLowFraction) * eased;
  const long long cap = scale_ms(spendable, fraction, spendable);
  return std::max<long long>(1, std::min(spendable, cap));
}

}  // namespace

TimeBudget compute_time_budget(bool white_to_move, const TimeLimits& limits,
                               const TimeOptions& options) {
  const double factor = options.factor > 0.0 ? options.factor : 0.0;
  const double complexity = clamp01(options.complexity);
  const long long overhead = std::max(0, limits.move_overhead_ms);

  if (limits.movetime_ms >= 0) {
    const long long usable = std::max<long long>(0, limits.movetime_ms - overhead);
    const double movetime_scale =
        factor * (1.0 + kMovetimeComplexityBonus * complexity);
    const long long budget = scale_ms(usable, movetime_scale, usable);
    return {budget, budget};
  }

  const double high_tier = smooth_step01(
      (complexity - kComplexityBoostStart) /
      (kComplexityBoostEnd - kComplexityBoostStart));
  const double scale =
      factor * (kComplexityBaseScale + kComplexitySlope * complexity +
                kComplexityBoostHeight * high_tier);

  const long long remaining = white_to_move ? limits.wtime_ms : limits.btime_ms;
  if (remaining < 0) return {-1, -1};  // no clock information at all

  const long long increment = std::max<long long>(
      0, white_to_move ? limits.winc_ms : limits.binc_ms);
  const long long usable = std::max<long long>(0, remaining - overhead);
  const long long reserve = clock_reserve_ms(remaining);
  // Never plan to spend the latency/margin reserve. Remaining at or below the
  // protected floor is a genuinely impossible clock: UCI takes the synchronous
  // zero-budget emergency path.
  const long long spendable = std::max<long long>(0, usable - reserve);
  if (spendable == 0) return {0, 0};

  const long long moves_left =
      limits.movestogo > 0
          ? static_cast<long long>(limits.movestogo)
          : (increment > 0 ? kIncrementHorizon : kSuddenDeathHorizon);
  const long long base = sat_add(spendable / std::max(1LL, moves_left),
                                 mul_div_floor(increment, 3, 4));
  const long long cap = smooth_cap_ms(spendable);
  const long long soft =
      std::max(1LL, std::min(scale_ms(base, scale, cap), cap));
  const long long slack = sat_add(kIterationSlackMinMs,
                                  soft / kIterationSlackDivisor);
  const long long hard = std::max(soft, std::min(cap, sat_add(soft, slack)));
  return {soft, hard};
}

double compute_time_pressure(bool white_to_move, const TimeLimits& limits) {
  bool clock_known = false;
  const long long usable = usable_time_ms(white_to_move, limits, clock_known);
  if (!clock_known) return 0.0;
  const double pressure = 1.0 - static_cast<double>(usable) / kPressureHorizonMs;
  return clamp01(pressure);
}

}  // namespace nesolagus
