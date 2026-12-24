#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "board.hpp"
#include "presets.hpp"
#include "search.hpp"

namespace nesolagus {

// Deterministic SplitMix64 generator used by book lookup and move selection.
// Each decision owns its RNG; there is no shared mutable random state.
class Rng {
 public:
  explicit Rng(uint64_t seed) : state_(seed) {}

  uint64_t next_u64();
  double uniform01();  // [0, 1)
  double gaussian();   // standard normal (Box-Muller)

 private:
  uint64_t state_;
  bool has_spare_ = false;
  double spare_ = 0.0;
};

// Mixes two 64-bit values into a well-distributed seed.
uint64_t mix_seed(uint64_t seed, uint64_t value);

// Seed for one decision: a nonzero UCI Seed gives a deterministic function of
// (Seed, position key); Seed 0 yields fresh entropy per call.
uint64_t derive_seed(long long seed_option, const Board& board);

struct SelectionContext {
  int level = kDefaultLevel;
  Style style = Style::Balanced;
  long long seed = 0;         // UCI Seed (0 = varied, nonzero = deterministic)
  double time_pressure = 0.0; // 0..1 from compute_time_pressure()
};

struct SelectionCandidate {
  Move move = Move::none();
  int deep_score = 0;
  int shallow_score = 0;
  int style_bias = 0;
  int noise = 0;
  int perceived = 0;
  double probability = 0.0;
  bool shortlisted = false;
  bool tempting = false;
  bool chosen = false;
};

struct SelectionDecision {
  Move move = Move::none();
  std::vector<SelectionCandidate> candidates;  // root candidates, search order
  int chosen_index = -1;
  int level = kDefaultLevel;
  Style style = Style::Balanced;
  double complexity = 0.0;
  double time_pressure = 0.0;
  double noise_sd_cp = 0.0;
  double temperature_cp = 0.0;
  double mistake_prob = 0.0;
  int mistake_severity_cp = 0;
  bool mistake_taken = false;
  bool mate_lock = false;
  bool fallback = false;  // search completed no iteration; legal root fallback
  bool book = false;      // set by UCI for an opening-book reply
  uint64_t rng_seed = 0;
};

// Cheap pre-search complexity (0..1) from legal move count, captures/checks
// and whether the side to move is in check. Used for the time-budget bonus.
double estimate_pre_search_complexity(const Board& board);

// Post-search complexity (0..1): blends legal move count, captures/checks,
// gap between best and second-best deep score, and iteration score swing.
double estimate_complexity(const Board& board,
                           const std::vector<RootCandidate>& candidates,
                           const std::vector<int>& iteration_scores);

// Style preference for `move` on `board` in centipawns (always 0 for
// Balanced). `move` must be legal in `board`; the board is left unchanged.
int estimate_style_bias(Board& board, Move move, Style style);

// Runs the human move-selection layer over the root candidates in `result`.
// `board` must be the searched position. Every returned move is one of the
// root candidates (or the searcher's legal root fallback if none completed).
SelectionDecision select_move(const Board& board, const SearchResult& result,
                              const SelectionContext& context);

// Single-line UCI debug record: `info string decision ...` with perceived
// scores, shortlist/temptation flags, probabilities and sampled move.
std::string format_decision(const SelectionDecision& decision);

}  // namespace nesolagus
