#pragma once

#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

#include "board.hpp"
#include "types.hpp"

namespace nesolagus {

class Rng;

struct BookMove {
  Move move = Move::none();
  int weight = 0;
};

struct BookStats {
  int lines = 0;
  int min_plies = 0;
  int max_plies = 0;
  int positions = 0;
};

// Hand-curated weighted opening book. Lines are sequences of UCI moves from
// the start position with a positive integer weight, e.g.:
//   e2e4 e7e5 g1f3 b8c6 f1c4 | 10
// Comment lines start with '#' and blank lines are ignored. Line weights are
// accumulated per position/move along shared prefixes; positions are keyed by
// the board's canonical Zobrist key (normalized FEN identity).
class Book {
 public:
  Book();
  explicit Book(const std::string& text);

  // Parses book text. On malformed input returns false, sets `error` when
  // provided, and leaves the previously loaded book unchanged.
  bool load_text(const std::string& text, std::string* error = nullptr);

  bool empty() const { return positions_.empty(); }
  std::size_t position_count() const { return positions_.size(); }
  const BookStats& stats() const { return stats_; }

  // Outgoing weighted book moves for the position, or nullptr if not in book.
  const std::vector<BookMove>* find(const Board& board) const;

  // Picks a legal stored book move for `board` weighted by accumulated
  // weights. Entries are validated by load_text(); returns Move::none() when
  // the position is out of book.
  Move choose_move(const Board& board, Rng& rng) const;

  // Book text embedded into the binary at build time (data/book.txt).
  static const char* embedded_text();

 private:
  std::unordered_map<uint64_t, std::vector<BookMove>> positions_;
  BookStats stats_;
};

}  // namespace nesolagus
