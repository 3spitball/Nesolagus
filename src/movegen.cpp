#include "movegen.hpp"

namespace nesolagus {
namespace {

constexpr int kKnightOffsets[8] = {33, 31, 18, 14, -33, -31, -18, -14};
constexpr int kBishopOffsets[4] = {17, 15, -17, -15};
constexpr int kRookOffsets[4] = {16, 1, -16, -1};
constexpr int kKingOffsets[8] = {1, -1, 16, -16, 17, 15, -17, -15};

void add_promotions(MoveList& out, Square from, Square to) {
  out.add(Move::create(from, to, Move::PROMOTION, QUEEN));
  out.add(Move::create(from, to, Move::PROMOTION, ROOK));
  out.add(Move::create(from, to, Move::PROMOTION, BISHOP));
  out.add(Move::create(from, to, Move::PROMOTION, KNIGHT));
}

void generate_castling(const Board& pos, MoveList& out, Color us) {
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
    out.add(Move::create(sq_e, sq_g, Move::CASTLING));
  }

  if ((rights & ooo) && pos.piece_at(sq_e) == king && pos.piece_at(sq_a) == rook &&
      pos.piece_at(sq_b) == NO_PIECE && pos.piece_at(sq_c) == NO_PIECE &&
      pos.piece_at(sq_d) == NO_PIECE &&
      !pos.is_attacked(sq_e, them) && !pos.is_attacked(sq_d, them) &&
      !pos.is_attacked(sq_c, them)) {
    out.add(Move::create(sq_e, sq_c, Move::CASTLING));
  }
}

std::string lowercase_ascii(std::string text) {
  for (char& c : text) {
    if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
  }
  return text;
}

void trim_whitespace(std::string& text) {
  std::size_t begin = 0;
  while (begin < text.size() &&
         (text[begin] == ' ' || text[begin] == '\t' || text[begin] == '\r' ||
          text[begin] == '\n' || text[begin] == '\v' || text[begin] == '\f')) {
    ++begin;
  }
  std::size_t end = text.size();
  while (end > begin &&
         (text[end - 1] == ' ' || text[end - 1] == '\t' || text[end - 1] == '\r' ||
          text[end - 1] == '\n' || text[end - 1] == '\v' || text[end - 1] == '\f')) {
    --end;
  }
  text = text.substr(begin, end - begin);
}

}  // namespace

void generate_pseudo_legal(const Board& pos, MoveList& out, GenType type) {
  out.count = 0;
  const Color us = pos.side_to_move();
  const Color them = opposite(us);
  const int push = us == WHITE ? 16 : -16;
  const int start_rank = us == WHITE ? 1 : 6;
  const int promo_rank = us == WHITE ? 7 : 0;
  const Piece enemy_pawn = make_piece(them, PAWN);

  for (int type_index = PAWN; type_index <= KING; ++type_index) {
    const PieceType pt = static_cast<PieceType>(type_index);
    const Board::PieceList& pieces = pos.piece_list(make_piece(us, pt));
    for (int index = 0; index < pieces.count; ++index) {
      const Square sq = pieces.squares[index];
      switch (pt) {
        case PAWN: {
          // Single and double pushes.
          const Square one = sq + push;
          if (on_board(one) && pos.piece_at(one) == NO_PIECE) {
            if (rank_of(one) == promo_rank) {
              if (type != GenType::Quiets) add_promotions(out, sq, one);
            } else {
              if (type != GenType::Captures) {
                out.add(Move::create(sq, one));
                if (rank_of(sq) == start_rank) {
                  const Square two = sq + 2 * push;
                  if (pos.piece_at(two) == NO_PIECE) {
                    out.add(Move::create(sq, two));
                  }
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
                  add_promotions(out, sq, to);
                } else {
                  out.add(Move::create(sq, to));
                }
              }
            } else if (target == NO_PIECE && to == pos.ep_square()) {
              const Square captured = to - push;
              if (pos.piece_at(captured) == enemy_pawn &&
                  type != GenType::Quiets) {
                out.add(Move::create(sq, to, Move::EN_PASSANT));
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
              if (type != GenType::Captures) out.add(Move::create(sq, to));
            } else if (piece_color(target) == them) {
              if (type != GenType::Quiets) out.add(Move::create(sq, to));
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
                  if (type != GenType::Captures) {
                    out.add(Move::create(sq, to));
                  }
                  continue;
                }
                if (piece_color(target) == them && type != GenType::Quiets) {
                  out.add(Move::create(sq, to));
                }
                break;
              }
            }
          };
          if (pt == BISHOP) {
            slide(kBishopOffsets, 4);
          } else if (pt == ROOK) {
            slide(kRookOffsets, 4);
          } else {
            slide(kBishopOffsets, 4);
            slide(kRookOffsets, 4);
          }
          break;
        }

        case KING: {
          for (int offset : kKingOffsets) {
            const Square to = sq + offset;
            if (!on_board(to)) continue;
            const Piece target = pos.piece_at(to);
            if (target == NO_PIECE) {
              if (type != GenType::Captures) out.add(Move::create(sq, to));
            } else if (piece_color(target) == them) {
              if (type != GenType::Quiets) out.add(Move::create(sq, to));
            }
          }
          if (type != GenType::Captures) generate_castling(pos, out, us);
          break;
        }

        default:
          break;
      }
    }
  }
}

void generate_legal_moves(Board& board, MoveList& out) {
  out.count = 0;
  for_each_legal_move(board, [&](const Move& m) { out.add(m); });
}

bool parse_uci_move(Board& board, const std::string& text, Move& out) {
  std::string move_text = lowercase_ascii(text);
  trim_whitespace(move_text);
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
