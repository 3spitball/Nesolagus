#include "time.hpp"

#include <algorithm>
#include <limits>

namespace nesolagus {
namespace {

constexpr double kPressureHorizonMs = 2000.0;
constexpr double kComplexityTimeBonus = 0.30;
// Unspent safety margin kept on top of MoveOverhead in clock mode. This keeps
// the engine away from the clock edge when 1+0 games drain or the machine is
// oversubscribed; observed pipe/thread latency spikes were ~100 ms.
constexpr long long kClockSafetyMarginMs = 200;

double clamp01(double value) {
  if (!(value > 0.0)) return 0.0;  // also maps NaN to 0
  return value > 1.0 ? 1.0 : value;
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

long long sat_mul(long long a, long long b) {
  const long long max = std::numeric_limits<long long>::max();
  if (a == 0 || b == 0) return 0;
  if (a > max / b) return max;
  return a * b;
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

}  // namespace

TimeBudget compute_time_budget(bool white_to_move, const TimeLimits& limits,
                               const TimeOptions& options) {
  const double factor = options.factor > 0.0 ? options.factor : 0.0;
  const double complexity = clamp01(options.complexity);
  const double scale = factor * (1.0 + kComplexityTimeBonus * complexity);
  const long long overhead = std::max(0, limits.move_overhead_ms);

  if (limits.movetime_ms >= 0) {
    const long long usable = std::max<long long>(0, limits.movetime_ms - overhead);
    const long long budget = scale_ms(usable, scale, usable);
    return {budget, budget};
  }

  const long long remaining = white_to_move ? limits.wtime_ms : limits.btime_ms;
  if (remaining < 0) return {-1, -1};  // no clock information at all

  const long long increment = std::max<long long>(
      0, white_to_move ? limits.winc_ms : limits.binc_ms);
  const long long usable = std::max<long long>(0, remaining - overhead);
  // Never plan to spend the overhead or the fixed safety margin. Once only
  // those remain the budget is zero and UCI answers without a worker thread.
  const long long spendable =
      std::max<long long>(0, usable - kClockSafetyMarginMs);
  if (spendable == 0) return {0, 0};

  const int moves_left = limits.movestogo > 0 ? limits.movestogo : 30;
  const long long base = sat_add(spendable / moves_left,
                                 mul_div_floor(increment, 3, 4));
  // Never commit more than 80% of the spendable clock to one move. When the
  // spendable clock is already low (<= 400 ms), keep half of it in reserve so
  // a single long iteration or OS scheduling jitter cannot flag.
  const long long cap =
      spendable <= 400 ? std::max<long long>(1, spendable / 2)
                       : std::max<long long>(1, mul_div_floor(spendable, 4, 5));
  long long soft = std::max(1LL, std::min(scale_ms(base, scale, cap), cap));
  // The hard deadline may run into the next iteration, but stays well inside
  // the spendable clock (always leaving the overhead and safety margin).
  long long hard =
      std::min(cap, std::max(sat_mul(soft, 2), sat_add(soft, 20)));
  hard = std::max(soft, hard);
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
