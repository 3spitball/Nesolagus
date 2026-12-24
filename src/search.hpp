#pragma once

#include <atomic>
#include <chrono>
#include <cstdint>
#include <functional>
#include <vector>

#include "board.hpp"
#include "presets.hpp"
#include "types.hpp"

namespace nesolagus {

// Score convention: centipawns from the side to move's perspective. Mates are
// encoded as +/- (kMateScore - ply_to_mate), so a larger positive score is a
// faster mate and a more negative score is a slower loss.
inline constexpr int kMateScore = 30000;
inline constexpr int kMateThreshold = kMateScore - 256;

inline bool is_mate_score(int score) {
  return score > kMateThreshold || score < -kMateThreshold;
}

// Positive N if the side to move mates in N moves, negative N if it is mated
// in N moves, and 0 for non-mate scores.
int mate_distance_moves(int score);

// Limits parsed from a UCI `go` command. Zero/-1 means "not set".
struct SearchLimits {
  int depth = 0;                // explicit depth limit, 0 = none
  uint64_t nodes = 0;           // node limit, 0 = none
  long long soft_time_ms = -1;  // stop starting new iterations; -1 = none
  long long hard_time_ms = -1;  // hard deadline; -1 = none
  bool keep_partial_first = false; // keep completed depth-1 roots on a time cutoff
  bool infinite = false;        // no time limits; search until stop
  std::vector<Move> search_moves;  // non-empty = restrict to these root moves
};

struct SearchInfo {
  int depth = 0;
  int seldepth = 0;
  int score = 0;
  uint64_t nodes = 0;
  long long time_ms = 0;
  std::vector<Move> pv;
};

// One legal root move with its score from the last completed iteration and
// its shallow diagnostic score (depth 1..2). Selection uses the deep/shallow
// pair to spot tempting moves that looked better before deeper search.
struct RootCandidate {
  Move move = Move::none();
  int score = 0;          // deep score at the last completed iteration
  int shallow_score = 0;  // score at `shallow_depth`
  int shallow_depth = 0;  // 0 if the move was never searched shallowly
  int depth = 0;          // completed iteration depth for `score`
};

struct SearchResult {
  Move best_move = Move::none();
  int score = 0;
  int depth = 0;
  int seldepth = 0;
  uint64_t nodes = 0;
  long long time_ms = 0;
  std::vector<Move> pv;
  bool stopped = false;
  // All legal root moves (after `searchmoves` filtering), sorted by deep
  // score descending from the last completed iteration. In clock mode an
  // interrupted depth-1 iteration keeps the root moves it completed. Empty if
  // the search stopped before any root move was scored.
  std::vector<RootCandidate> candidates;
  // Best root score of each completed iteration (depth 1, 2, ...).
  std::vector<int> iteration_scores;
};

// Single-threaded iterative-deepening searcher with PVS, quiescence search and
// a Zobrist-keyed transposition table. Each call to search() is self-contained
// and uses the current Board; cancellation is cooperative via the atomic flag.
class Searcher {
 public:
  Searcher();
  Searcher(const Searcher&) = delete;
  Searcher& operator=(const Searcher&) = delete;

  // Reallocates and clears the transposition table (4..64 MB, clamped).
  void set_hash_mb(int mb);
  int hash_mb() const { return hash_mb_; }
  std::size_t tt_entries() const { return tt_.size(); }

  // Clears the transposition table and search heuristics (for ucinewgame).
  void clear();

  SearchResult search(
      Board& board, const SearchLimits& limits, const std::atomic<bool>& stop,
      const std::function<void(const SearchInfo&)>& on_info = {});

 private:
  struct TTEntry {
    uint64_t key = 0;
    int16_t score = 0;
    int16_t depth = 0;
    uint8_t bound = 0;
    uint8_t generation = 0;
    Move move;
  };

  enum Bound : uint8_t {
    BOUND_NONE = 0,
    BOUND_UPPER = 1,
    BOUND_LOWER = 2,
    BOUND_EXACT = 3
  };

  struct RootMove {
    Move move;
    int score = 0;
    int shallow_score = 0;
    int shallow_depth = 0;
  };

  static constexpr int kMaxPly = 64;

  bool check_stop();
  bool tt_probe(uint64_t key, int depth, int ply, int alpha, int beta,
                Move& move, int& score);
  void tt_store(uint64_t key, int depth, int ply, int score, Bound bound,
                Move move);
  int score_move(const Board& board, Move move, Move tt_move, int ply) const;
  void record_killer(Move move, int ply);
  void update_history(Color color, Move move, int bonus, bool quiet);
  int negamax(Board& board, int depth, int alpha, int beta, int ply);
  int qsearch(Board& board, int alpha, int beta, int ply);

  friend struct SearcherTestAccess;

  std::vector<TTEntry> tt_;
  std::size_t tt_mask_ = 0;
  int hash_mb_ = kDefaultHashMb;
  uint8_t generation_ = 0;

  std::vector<int> history_;

  Move killers_[kMaxPly + 1][2];
  Move pv_table_[kMaxPly + 1][kMaxPly + 1];
  int pv_len_[kMaxPly + 1] = {};

  const std::atomic<bool>* stop_flag_ = nullptr;
  std::chrono::steady_clock::time_point start_;
  std::chrono::steady_clock::time_point deadline_;
  bool has_deadline_ = false;
  bool deadline_stop_ = false;
  uint64_t node_limit_ = 0;
  uint64_t nodes_ = 0;
  int seldepth_ = 0;
  bool stopped_ = false;
  bool infinite_ = false;
};

}  // namespace nesolagus
