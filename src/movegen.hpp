#pragma once

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "board.hpp"
#include "types.hpp"

namespace nesolagus {

enum class GenType {
  All,       // every pseudo-legal move
  Captures,  // captures, en passant, and promotions
  Quiets     // non-captures excluding promotions
};

void generate_pseudo_legal(const Board& board, MoveList& out,
                           GenType type = GenType::All);

// Returns true as soon as one legal move is found; stops move generation
// early instead of building the full list.
bool has_any_legal_move(Board& board);

// Visits each legal move once with the move still applied to the board, then
// unmakes it. Callbacks must leave the board as they found it (apart from
// nested calls that unmake their own moves). Search should use this instead
// of generate_legal_moves() to avoid a second make/unmake per candidate.
template <typename Visit>
void for_each_legal_move(Board& board, Visit&& visit) {
  MoveList pseudo;
  generate_pseudo_legal(board, pseudo, GenType::All);
  const Color us = board.side_to_move();
  for (const Move& m : pseudo) {
    board.make_move(m);
    if (!board.in_check(us)) std::forward<Visit>(visit)(m);
    board.unmake_move(m);
  }
}

// Generates fully legal moves (make, test own king, unmake). Prefer
// for_each_legal_move() in search hot paths; this list form is for cold
// callers such as UCI parsing and debugging.
void generate_legal_moves(Board& board, MoveList& out);

// Parses a lowercase/uppercase UCI move (e.g. "e2e4", "e7e8q", "e1g1") and
// matches it against the legal moves of the given position.
bool parse_uci_move(Board& board, const std::string& text, Move& out);
std::string move_to_uci(Move m);

// Reference node counter (leaves only). Used by tests and benchmarks.
uint64_t perft(Board& board, int depth);
std::vector<std::pair<std::string, uint64_t>> perft_divide(Board& board, int depth);

}  // namespace nesolagus
