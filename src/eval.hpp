#pragma once

#include <string>

#include "board.hpp"

namespace nesolagus {

// One tapered evaluation term in centipawns, from White's perspective.
struct EvalTerm {
  int mg = 0;
  int eg = 0;
};

// Full evaluation breakdown for debugging and tests. All fields are from
// White's perspective except `score`, which matches evaluate().
struct EvalBreakdown {
  EvalTerm material;
  EvalTerm psqt;
  EvalTerm mobility;
  EvalTerm bishop_pair;
  EvalTerm rook_files;
  EvalTerm king_safety;  // middlegame only (eg stays 0)
  EvalTerm pawns;
  int tempo = 0;
  int phase = 0;       // 0 = endgame, 24 = full middlegame material
  int mg_score = 0;    // White perspective before tempo
  int eg_score = 0;    // White perspective before tempo
  int tapered = 0;     // White perspective before tempo
  int total_white = 0; // White perspective including tempo
  int score = 0;       // side-to-move perspective (what evaluate() returns)
};

// Tapered handcrafted evaluation in centipawns, from the side to move's
// perspective. When `breakdown` is non-null, fills it for debugging.
int evaluate(const Board& board, EvalBreakdown* breakdown = nullptr);

// Single-line printable evaluation breakdown for debugging.
std::string format_eval_breakdown(const Board& board);

}  // namespace nesolagus
