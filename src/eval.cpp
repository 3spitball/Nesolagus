#include "eval.hpp"

#include <algorithm>
#include <cstdlib>
#include <sstream>

namespace nesolagus {
namespace {

constexpr int kPhaseMax = 24;
constexpr int kTempo = 10;

constexpr int kPieceValueMg[6] = {100, 320, 330, 500, 900, 0};
constexpr int kPieceValueEg[6] = {120, 320, 340, 520, 940, 0};

// Piece-square tables are written from White's viewpoint with rank 8 first.
// For White, square index (rank1 = 0) is XORed with 56; for Black it is used
// directly, which mirrors the board vertically.
constexpr int kPstMg[6][64] = {
    // Pawn
    {
         0,   0,   0,   0,   0,   0,   0,   0,
        50,  50,  50,  50,  50,  50,  50,  50,
        10,  10,  20,  30,  30,  20,  10,  10,
         5,   5,  10,  25,  25,  10,   5,   5,
         0,   0,   0,  20,  20,   0,   0,   0,
         5,  -5, -10,   0,   0, -10,  -5,   5,
         5,  10,  10, -20, -20,  10,  10,   5,
         0,   0,   0,   0,   0,   0,   0,   0,
    },
    // Knight
    {
       -50, -40, -30, -30, -30, -30, -40, -50,
       -40, -20,   0,   0,   0,   0, -20, -40,
       -30,   0,  10,  15,  15,  10,   0, -30,
       -30,   5,  15,  20,  20,  15,   5, -30,
       -30,   0,  15,  20,  20,  15,   0, -30,
       -30,   5,  10,  15,  15,  10,   5, -30,
       -40, -20,   0,   5,   5,   0, -20, -40,
       -50, -40, -30, -30, -30, -30, -40, -50,
    },
    // Bishop
    {
       -20, -10, -10, -10, -10, -10, -10, -20,
       -10,   0,   0,   0,   0,   0,   0, -10,
       -10,   0,   5,  10,  10,   5,   0, -10,
       -10,   5,   5,  10,  10,   5,   5, -10,
       -10,   0,  10,  10,  10,  10,   0, -10,
       -10,  10,  10,  10,  10,  10,  10, -10,
       -10,   5,   0,   0,   0,   0,   5, -10,
       -20, -10, -10, -10, -10, -10, -10, -20,
    },
    // Rook
    {
         0,   0,   0,   0,   0,   0,   0,   0,
         5,  10,  10,  10,  10,  10,  10,   5,
        -5,   0,   0,   0,   0,   0,   0,  -5,
        -5,   0,   0,   0,   0,   0,   0,  -5,
        -5,   0,   0,   0,   0,   0,   0,  -5,
        -5,   0,   0,   0,   0,   0,   0,  -5,
        -5,   0,   0,   0,   0,   0,   0,  -5,
         0,   0,   0,   5,   5,   0,   0,   0,
    },
    // Queen
    {
       -20, -10, -10,  -5,  -5, -10, -10, -20,
       -10,   0,   0,   0,   0,   0,   0, -10,
       -10,   0,   5,   5,   5,   5,   0, -10,
        -5,   0,   5,   5,   5,   5,   0,  -5,
         0,   0,   5,   5,   5,   5,   0,  -5,
       -10,   5,   5,   5,   5,   5,   0, -10,
       -10,   0,   5,   0,   0,   0,   0, -10,
       -20, -10, -10,  -5,  -5, -10, -10, -20,
    },
    // King
    {
       -30, -40, -40, -50, -50, -40, -40, -30,
       -30, -40, -40, -50, -50, -40, -40, -30,
       -30, -40, -40, -50, -50, -40, -40, -30,
       -30, -40, -40, -50, -50, -40, -40, -30,
       -20, -30, -30, -40, -40, -30, -30, -20,
       -10, -20, -20, -20, -20, -20, -20, -10,
        20,  20,   0,   0,   0,   0,  20,  20,
        20,  30,  10,   0,   0,  10,  30,  20,
    },
};

constexpr int kPstEg[6][64] = {
    // Pawn
    {
         0,   0,   0,   0,   0,   0,   0,   0,
       100, 100, 100, 100, 100, 100, 100, 100,
        60,  60,  60,  60,  60,  60,  60,  60,
        35,  35,  35,  35,  35,  35,  35,  35,
        20,  20,  20,  20,  20,  20,  20,  20,
        10,  10,  10,  10,  10,  10,  10,  10,
         5,   5,   5,   5,   5,   5,   5,   5,
         0,   0,   0,   0,   0,   0,   0,   0,
    },
    // Knight (same shape as middlegame)
    {
       -50, -40, -30, -30, -30, -30, -40, -50,
       -40, -20,   0,   0,   0,   0, -20, -40,
       -30,   0,  10,  15,  15,  10,   0, -30,
       -30,   5,  15,  20,  20,  15,   5, -30,
       -30,   0,  15,  20,  20,  15,   0, -30,
       -30,   5,  10,  15,  15,  10,   5, -30,
       -40, -20,   0,   5,   5,   0, -20, -40,
       -50, -40, -30, -30, -30, -30, -40, -50,
    },
    // Bishop (same shape as middlegame)
    {
       -20, -10, -10, -10, -10, -10, -10, -20,
       -10,   0,   0,   0,   0,   0,   0, -10,
       -10,   0,   5,  10,  10,   5,   0, -10,
       -10,   5,   5,  10,  10,   5,   5, -10,
       -10,   0,  10,  10,  10,  10,   0, -10,
       -10,  10,  10,  10,  10,  10,  10, -10,
       -10,   5,   0,   0,   0,   0,   5, -10,
       -20, -10, -10, -10, -10, -10, -10, -20,
    },
    // Rook
    {
         0,   0,   0,   0,   0,   0,   0,   0,
        10,  10,  10,  10,  10,  10,  10,  10,
         0,   0,   0,   0,   0,   0,   0,   0,
         0,   0,   0,   0,   0,   0,   0,   0,
         0,   0,   0,   0,   0,   0,   0,   0,
         0,   0,   0,   0,   0,   0,   0,   0,
         0,   0,   0,   0,   0,   0,   0,   0,
         0,   0,   0,   0,   0,   0,   0,   0,
    },
    // Queen (same shape as middlegame)
    {
       -20, -10, -10,  -5,  -5, -10, -10, -20,
       -10,   0,   0,   0,   0,   0,   0, -10,
       -10,   0,   5,   5,   5,   5,   0, -10,
        -5,   0,   5,   5,   5,   5,   0,  -5,
         0,   0,   5,   5,   5,   5,   0,  -5,
       -10,   5,   5,   5,   5,   5,   0, -10,
       -10,   0,   5,   0,   0,   0,   0, -10,
       -20, -10, -10,  -5,  -5, -10, -10, -20,
    },
    // King
    {
       -50, -40, -30, -20, -20, -30, -40, -50,
       -30, -20, -10,   0,   0, -10, -20, -30,
       -30, -10,  20,  30,  30,  20, -10, -30,
       -30, -10,  30,  40,  40,  30, -10, -30,
       -30, -10,  30,  40,  40,  30, -10, -30,
       -30, -10,  20,  30,  30,  20, -10, -30,
       -30, -30,   0,   0,   0,   0, -30, -30,
       -50, -30, -30, -30, -30, -30, -30, -50,
    },
};

constexpr int kPassedMg[8] = {0, 5, 10, 20, 35, 60, 100, 0};
constexpr int kPassedEg[8] = {0, 10, 20, 35, 60, 100, 160, 0};

constexpr int kKnightOffsets[8] = {33, 31, 18, 14, -33, -31, -18, -14};
constexpr int kBishopOffsets[4] = {17, 15, -17, -15};
constexpr int kRookOffsets[4] = {16, 1, -16, -1};

int sq64(Square sq) { return rank_of(sq) * 8 + file_of(sq); }

int pst_index(Color c, Square sq) {
  const int idx = sq64(sq);
  return c == WHITE ? (idx ^ 56) : idx;
}

struct Mobility {
  int mg = 0;
  int eg = 0;
};

int ray_moves(const Board& board, Square sq, const int* offsets, int count,
              Color them) {
  int moves = 0;
  for (int i = 0; i < count; ++i) {
    const int offset = offsets[i];
    for (Square to = sq + offset; on_board(to); to += offset) {
      const Piece p = board.piece_at(to);
      if (p == NO_PIECE) {
        ++moves;
        continue;
      }
      if (piece_color(p) == them) ++moves;
      break;
    }
  }
  return moves;
}

Mobility side_mobility(const Board& board, Color us) {
  const Color them = opposite(us);
  Mobility result;

  const Board::PieceList& knights =
      board.piece_list(make_piece(us, KNIGHT));
  for (int i = 0; i < knights.count; ++i) {
    const Square sq = knights.squares[i];
    int moves = 0;
    for (int offset : kKnightOffsets) {
      const Square to = sq + offset;
      if (!on_board(to)) continue;
      const Piece p = board.piece_at(to);
      if (p == NO_PIECE || piece_color(p) == them) ++moves;
    }
    result.mg += moves * 4;
    result.eg += moves * 3;
  }

  const Board::PieceList& bishops = board.piece_list(make_piece(us, BISHOP));
  for (int i = 0; i < bishops.count; ++i) {
    const int moves = ray_moves(board, bishops.squares[i], kBishopOffsets, 4, them);
    result.mg += moves * 3;
    result.eg += moves * 4;
  }

  const Board::PieceList& rooks = board.piece_list(make_piece(us, ROOK));
  for (int i = 0; i < rooks.count; ++i) {
    const int moves = ray_moves(board, rooks.squares[i], kRookOffsets, 4, them);
    result.mg += moves * 2;
    result.eg += moves * 3;
  }

  const Board::PieceList& queens = board.piece_list(make_piece(us, QUEEN));
  for (int i = 0; i < queens.count; ++i) {
    int moves = ray_moves(board, queens.squares[i], kBishopOffsets, 4, them);
    moves += ray_moves(board, queens.squares[i], kRookOffsets, 4, them);
    result.mg += moves;
    result.eg += moves;
  }

  return result;
}

int king_shield(const Board& board, Color us) {
  const Square king = board.king_square(us);
  const int dir = us == WHITE ? 16 : -16;
  const Piece own_pawn = make_piece(us, PAWN);
  int score = 0;
  for (int df = -1; df <= 1; ++df) {
    const int file = file_of(king) + df;
    if (file < 0 || file > 7) continue;
    const Square s1 = king + df + dir;
    const Square s2 = s1 + dir;
    if (on_board(s1) && board.piece_at(s1) == own_pawn) {
      score += 12;
    } else if (on_board(s2) && board.piece_at(s2) == own_pawn) {
      score += 6;
    } else {
      score -= 8;
    }
  }
  return score;
}

void rook_files(const Board& board, Color us, int& mg, int& eg) {
  int own_pawns[8] = {};
  int enemy_pawns[8] = {};
  const Board::PieceList& own = board.piece_list(make_piece(us, PAWN));
  for (int i = 0; i < own.count; ++i) ++own_pawns[file_of(own.squares[i])];
  const Board::PieceList& enemy =
      board.piece_list(make_piece(opposite(us), PAWN));
  for (int i = 0; i < enemy.count; ++i) ++enemy_pawns[file_of(enemy.squares[i])];

  const Board::PieceList& rooks = board.piece_list(make_piece(us, ROOK));
  for (int i = 0; i < rooks.count; ++i) {
    const int file = file_of(rooks.squares[i]);
    if (own_pawns[file] != 0) continue;
    if (enemy_pawns[file] == 0) {
      mg += 15;
      eg += 10;
    } else {
      mg += 8;
      eg += 5;
    }
  }
}

void pawn_structure(const Board& board, Color us, int& mg, int& eg) {
  const Color them = opposite(us);
  int files[8] = {};
  const Board::PieceList& pawns = board.piece_list(make_piece(us, PAWN));
  for (int i = 0; i < pawns.count; ++i) ++files[file_of(pawns.squares[i])];

  for (int f = 0; f < 8; ++f) {
    if (files[f] > 1) {
      const int extra = files[f] - 1;
      mg -= 12 * extra;
      eg -= 20 * extra;
    }
    if (files[f] > 0) {
      const bool has_left = f > 0 && files[f - 1] > 0;
      const bool has_right = f < 7 && files[f + 1] > 0;
      if (!has_left && !has_right) {
        mg -= 15 * files[f];
        eg -= 20 * files[f];
      }
    }
  }

  const Board::PieceList& enemy =
      board.piece_list(make_piece(them, PAWN));
  for (int i = 0; i < pawns.count; ++i) {
    const Square sq = pawns.squares[i];
    const int file = file_of(sq);
    const int rank = rank_of(sq);
    bool passed = true;
    for (int j = 0; j < enemy.count; ++j) {
      const Square enemy_sq = enemy.squares[j];
      if (std::abs(file_of(enemy_sq) - file) > 1) continue;
      const int enemy_rank = rank_of(enemy_sq);
      if (us == WHITE ? enemy_rank > rank : enemy_rank < rank) {
        passed = false;
        break;
      }
    }
    if (passed) {
      const int relative_rank = us == WHITE ? rank : 7 - rank;
      mg += kPassedMg[relative_rank];
      eg += kPassedEg[relative_rank];
    }
  }
}

}  // namespace

int evaluate(const Board& board, EvalBreakdown* breakdown) {
  EvalBreakdown bd;
  int phase = 0;

  for (Color c : {WHITE, BLACK}) {
    const int sign = c == WHITE ? 1 : -1;
    for (int pt = PAWN; pt <= KING; ++pt) {
      const PieceType type = static_cast<PieceType>(pt);
      const Board::PieceList& list = board.piece_list(make_piece(c, type));
      for (int i = 0; i < list.count; ++i) {
        const Square sq = list.squares[i];
        const int idx = pst_index(c, sq);
        bd.material.mg += sign * kPieceValueMg[pt];
        bd.material.eg += sign * kPieceValueEg[pt];
        bd.psqt.mg += sign * kPstMg[pt][idx];
        bd.psqt.eg += sign * kPstEg[pt][idx];
      }
      if (type == KNIGHT || type == BISHOP) {
        phase += list.count;
      } else if (type == ROOK) {
        phase += 2 * list.count;
      } else if (type == QUEEN) {
        phase += 4 * list.count;
      }
    }
  }
  phase = std::min(phase, kPhaseMax);
  bd.phase = phase;

  for (Color c : {WHITE, BLACK}) {
    const int sign = c == WHITE ? 1 : -1;
    const Mobility mob = side_mobility(board, c);
    bd.mobility.mg += sign * mob.mg;
    bd.mobility.eg += sign * mob.eg;

    if (board.piece_count(make_piece(c, BISHOP)) >= 2) {
      bd.bishop_pair.mg += sign * 30;
      bd.bishop_pair.eg += sign * 45;
    }

    int rf_mg = 0;
    int rf_eg = 0;
    rook_files(board, c, rf_mg, rf_eg);
    bd.rook_files.mg += sign * rf_mg;
    bd.rook_files.eg += sign * rf_eg;

    bd.king_safety.mg += sign * king_shield(board, c);

    int pawn_mg = 0;
    int pawn_eg = 0;
    pawn_structure(board, c, pawn_mg, pawn_eg);
    bd.pawns.mg += sign * pawn_mg;
    bd.pawns.eg += sign * pawn_eg;
  }

  bd.mg_score = bd.material.mg + bd.psqt.mg + bd.mobility.mg +
                bd.bishop_pair.mg + bd.rook_files.mg + bd.king_safety.mg +
                bd.pawns.mg;
  bd.eg_score = bd.material.eg + bd.psqt.eg + bd.mobility.eg +
                bd.bishop_pair.eg + bd.rook_files.eg + bd.king_safety.eg +
                bd.pawns.eg;
  bd.tapered =
      (bd.mg_score * phase + bd.eg_score * (kPhaseMax - phase)) / kPhaseMax;
  bd.tempo = board.side_to_move() == WHITE ? kTempo : -kTempo;
  bd.total_white = bd.tapered + bd.tempo;
  bd.score = board.side_to_move() == WHITE ? bd.total_white : -bd.total_white;

  if (breakdown != nullptr) *breakdown = bd;
  return bd.score;
}

std::string format_eval_breakdown(const Board& board) {
  EvalBreakdown b;
  evaluate(board, &b);
  std::ostringstream os;
  os << "eval score=" << b.score << " (stm) white=" << b.total_white
     << " tapered=" << b.tapered << " phase=" << b.phase << '\n'
     << "  material=" << b.material.mg << "/" << b.material.eg
     << " psqt=" << b.psqt.mg << "/" << b.psqt.eg
     << " mobility=" << b.mobility.mg << "/" << b.mobility.eg
     << " bishop_pair=" << b.bishop_pair.mg << "/" << b.bishop_pair.eg
     << " rook_files=" << b.rook_files.mg << "/" << b.rook_files.eg
     << " king_safety=" << b.king_safety.mg << "/" << b.king_safety.eg
     << " pawns=" << b.pawns.mg << "/" << b.pawns.eg << " tempo=" << b.tempo
     << " mg=" << b.mg_score << " eg=" << b.eg_score;
  return os.str();
}

}  // namespace nesolagus
