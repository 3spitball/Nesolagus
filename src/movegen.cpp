#include "movegen.hpp"

#include "text.hpp"

namespace nesolagus {
namespace {

constexpr int kKnightOffsets[8] = {33, 31, 18, 14, -33, -31, -18, -14};
constexpr int kBishopOffsets[4] = {17, 15, -17, -15};
constexpr int kRookOffsets[4] = {16, 1, -16, -1};
constexpr int kKingOffsets[8] = {1, -1, 16, -16, 17, 15, -17, -15};

template <typename Emit>
bool emit_promotions(Emit& emit, Square from, Square to) {
  return emit(Move::create(from, to, Move::PROMOTION, QUEEN)) &&
         emit(Move::create(from, to, Move::PROMOTION, ROOK)) &&
         emit(Move::create(from, to, Move::PROMOTION, BISHOP)) &&
         emit(Move::create(from, to, Move::PROMOTION, KNIGHT));
}

template <typename Emit>
bool generate_castling(const Board& pos, Emit& emit, Color us) {
  const Color them = opposite(us);
  const uint8_t rights = pos.castling_rights();
  const Square base = us == WHITE ? 0 : 112;
  const Square sq_a = base + 0;
  const Square sq_b = base + 1;
  const Square sq_c = base + 2;
  const Square sq_d = base + 3;
  const Square sq_e = base + 4;
  const Square sq_f = base + 5;
  const Square sq_g = base + 6;
  const Square sq_h = base + 7;
  const uint8_t oo = us == WHITE ? Board::WHITE_OO : Board::BLACK_OO;
  const uint8_t ooo = us == WHITE ? Board::WHITE_OOO : Board::BLACK_OOO;
  const Piece king = make_piece(us, KING);
  const Piece rook = make_piece(us, ROOK);

  if ((rights & oo) && pos.piece_at(sq_e) == king && pos.piece_at(sq_h) == rook &&
      pos.piece_at(sq_f) == NO_PIECE && pos.piece_at(sq_g) == NO_PIECE &&
      !pos.is_attacked(sq_e, them) && !pos.is_attacked(sq_f, them) &&
      !pos.is_attacked(sq_g, them)) {
    if (!emit(Move::create(sq_e, sq_g, Move::CASTLING))) return false;
  }

  if ((rights & ooo) && pos.piece_at(sq_e) == king && pos.piece_at(sq_a) == rook &&
      pos.piece_at(sq_b) == NO_PIECE && pos.piece_at(sq_c) == NO_PIECE &&
      pos.piece_at(sq_d) == NO_PIECE &&
      !pos.is_attacked(sq_e, them) && !pos.is_attacked(sq_d, them) &&
      !pos.is_attacked(sq_c, them)) {
    if (!emit(Move::create(sq_e, sq_c, Move::CASTLING))) return false;
  }
  return true;
}

// Emits moves in the fixed order; emit returns false to stop early.
template <typename Emit>
bool generate_pseudo_legal_impl(const Board& pos, GenType type, Emit&& emit) {
  const Color us = pos.side_to_move();
  const Color them = opposite(us);
  const int push = us == WHITE ? 16 : -16;
  const int start_rank = us == WHITE ? 1 : 6;
  const int promo_rank = us == WHITE ? 7 : 0;
  const Piece enemy_pawn = make_piece(them, PAWN);

  for (int type_index = PAWN; type_index <= KING; ++type_index) {
    const PieceType pt = static_cast<PieceType>(type_index);
    // Copy the list: early-exit legality probes make and unmake moves while
    // generation is suspended, which can reorder the live piece list.
    const Board::PieceList pieces = pos.piece_list(make_piece(us, pt));
    for (int index = 0; index < pieces.count; ++index) {
      const Square sq = pieces.squares[index];
      switch (pt) {
        case PAWN: {
          // Single and double pushes.
          const Square one = sq + push;
          if (on_board(one) && pos.piece_at(one) == NO_PIECE) {
            if (rank_of(one) == promo_rank) {
              if (type != GenType::Quiets &&
                  !emit_promotions(emit, sq, one)) {
                return false;
              }
            } else if (type != GenType::Captures) {
              if (!emit(Move::create(sq, one))) return false;
              if (rank_of(sq) == start_rank) {
                const Square two = sq + 2 * push;
                if (pos.piece_at(two) == NO_PIECE &&
                    !emit(Move::create(sq, two))) {
                  return false;
                }
              }
            }
          }

          // Captures and en passant.
          for (int df = -1; df <= 1; df += 2) {
            const Square to = sq + push + df;
            if (!on_board(to)) continue;
            const Piece target = pos.piece_at(to);
            if (target != NO_PIECE && piece_color(target) == them) {
              if (type != GenType::Quiets) {
                if (rank_of(to) == promo_rank) {
                  if (!emit_promotions(emit, sq, to)) return false;
                } else if (!emit(Move::create(sq, to))) {
                  return false;
                }
              }
            } else if (target == NO_PIECE && to == pos.ep_square()) {
              const Square captured = to - push;
              if (pos.piece_at(captured) == enemy_pawn &&
                  type != GenType::Quiets &&
                  !emit(Move::create(sq, to, Move::EN_PASSANT))) {
                return false;
              }
            }
          }
          break;
        }

        case KNIGHT: {
          for (int offset : kKnightOffsets) {
            const Square to = sq + offset;
            if (!on_board(to)) continue;
            const Piece target = pos.piece_at(to);
            if (target == NO_PIECE) {
              if (type != GenType::Captures && !emit(Move::create(sq, to))) {
                return false;
              }
            } else if (piece_color(target) == them) {
              if (type != GenType::Quiets && !emit(Move::create(sq, to))) {
                return false;
              }
            }
          }
          break;
        }

        case BISHOP:
        case ROOK:
        case QUEEN: {
          auto slide = [&](const int* offsets, int count) {
            for (int i = 0; i < count; ++i) {
              const int offset = offsets[i];
              for (Square to = sq + offset; on_board(to); to += offset) {
                const Piece target = pos.piece_at(to);
                if (target == NO_PIECE) {
                  if (type != GenType::Captures &&
                      !emit(Move::create(sq, to))) {
                    return false;
                  }
                  continue;
                }
                if (piece_color(target) == them && type != GenType::Quiets &&
                    !emit(Move::create(sq, to))) {
                  return false;
                }
                break;
              }
            }
            return true;
          };
          if (pt == BISHOP) {
            if (!slide(kBishopOffsets, 4)) return false;
          } else if (pt == ROOK) {
            if (!slide(kRookOffsets, 4)) return false;
          } else {
            if (!slide(kBishopOffsets, 4)) return false;
            if (!slide(kRookOffsets, 4)) return false;
          }
          break;
        }

        case KING: {
          for (int offset : kKingOffsets) {
            const Square to = sq + offset;
            if (!on_board(to)) continue;
            const Piece target = pos.piece_at(to);
            if (target == NO_PIECE) {
              if (type != GenType::Captures && !emit(Move::create(sq, to))) {
                return false;
              }
            } else if (piece_color(target) == them) {
              if (type != GenType::Quiets && !emit(Move::create(sq, to))) {
                return false;
              }
            }
          }
          if (type != GenType::Captures &&
              !generate_castling(pos, emit, us)) {
            return false;
          }
          break;
        }

        default:
          break;
      }
    }
  }
  return true;
}

}  // namespace

void generate_pseudo_legal(const Board& pos, MoveList& out, GenType type) {
  out.count = 0;
  generate_pseudo_legal_impl(pos, type, [&](Move move) {
    out.add(move);
    return true;
  });
}

bool has_any_legal_move(Board& board) {
  const Color us = board.side_to_move();
  return !generate_pseudo_legal_impl(board, GenType::All, [&](Move move) {
    board.make_move(move);
    const bool legal = !board.in_check(us);
    board.unmake_move(move);
    return !legal;
  });
}

void generate_legal_moves(Board& board, MoveList& out) {
  out.count = 0;
  for_each_legal_move(board, [&](const Move& m) { out.add(m); });
}

bool parse_uci_move(Board& board, const std::string& text, Move& out) {
  const std::string move_text = trim_ascii(lower_ascii(text));
  if (move_text.size() != 4 && move_text.size() != 5) return false;

  const Square from = parse_square(move_text.substr(0, 2));
  const Square to = parse_square(move_text.substr(2, 2));
  if (from == SQ_NONE || to == SQ_NONE || from == to) return false;

  PieceType promo = NO_PIECE_TYPE;
  if (move_text.size() == 5) {
    switch (move_text[4]) {
      case 'n': promo = KNIGHT; break;
      case 'b': promo = BISHOP; break;
      case 'r': promo = ROOK; break;
      case 'q': promo = QUEEN; break;
      default: return false;
    }
  }

  MoveList pseudo;
  generate_pseudo_legal(board, pseudo, GenType::All);
  const Color us = board.side_to_move();
  for (const Move& m : pseudo) {
    if (m.from() != from || m.to() != to) continue;
    const bool promotion_matches =
        m.flag() == Move::PROMOTION
            ? (promo != NO_PIECE_TYPE && m.promotion() == promo)
            : (promo == NO_PIECE_TYPE);
    if (!promotion_matches) continue;
    board.make_move(m);
    const bool legal = !board.in_check(us);
    board.unmake_move(m);
    if (legal) {
      out = m;
      return true;
    }
  }
  return false;
}

std::string move_to_uci(Move m) {
  std::string text = square_to_string(m.from()) + square_to_string(m.to());
  if (m.flag() == Move::PROMOTION) {
    static constexpr char kPromotionChars[] = {'n', 'b', 'r', 'q'};
    text += kPromotionChars[m.promotion() - KNIGHT];
  }
  return text;
}

uint64_t perft(Board& board, int depth) {
  if (depth <= 0) return 1;
  uint64_t nodes = 0;
  for_each_legal_move(board, [&](const Move&) {
    if (depth == 1) {
      ++nodes;
    } else {
      nodes += perft(board, depth - 1);
    }
  });
  return nodes;
}

std::vector<std::pair<std::string, uint64_t>> perft_divide(Board& board, int depth) {
  std::vector<std::pair<std::string, uint64_t>> result;
  if (depth <= 0) return result;
  for_each_legal_move(board, [&](const Move& m) {
    const uint64_t nodes = depth <= 1 ? 1 : perft(board, depth - 1);
    result.emplace_back(move_to_uci(m), nodes);
  });
  return result;
}

}  // namespace nesolagus
