#pragma once

#include <cstdint>
#include <string>

namespace nesolagus {

// ---------------------------------------------------------------------------
// Colors, pieces and squares (0x88 mailbox)
// ---------------------------------------------------------------------------

enum Color : int { WHITE = 0, BLACK = 1 };

inline constexpr Color opposite(Color c) { return static_cast<Color>(c ^ 1); }

enum PieceType : int {
  PAWN = 0,
  KNIGHT = 1,
  BISHOP = 2,
  ROOK = 3,
  QUEEN = 4,
  KING = 5,
  NO_PIECE_TYPE = 6
};

// A piece encodes both color and type: white = 0..5, black = 6..11.
enum Piece : int {
  W_PAWN = 0,
  W_KNIGHT = 1,
  W_BISHOP = 2,
  W_ROOK = 3,
  W_QUEEN = 4,
  W_KING = 5,
  B_PAWN = 6,
  B_KNIGHT = 7,
  B_BISHOP = 8,
  B_ROOK = 9,
  B_QUEEN = 10,
  B_KING = 11,
  NO_PIECE = 12
};

inline constexpr Piece make_piece(Color c, PieceType pt) {
  return static_cast<Piece>(static_cast<int>(c) * 6 + static_cast<int>(pt));
}

inline constexpr PieceType piece_type(Piece p) {
  return p == NO_PIECE ? NO_PIECE_TYPE : static_cast<PieceType>(static_cast<int>(p) % 6);
}

inline constexpr Color piece_color(Piece p) {
  return static_cast<Color>(static_cast<int>(p) / 6);
}

// A square is rank * 16 + file, with a1 = 0 and h8 = 119.
// Anything with bit 3 or bit 7 of the low byte set is off the board.
using Square = int;

constexpr int SQ_NONE = 127;

inline constexpr Square make_square(int file, int rank) { return rank * 16 + file; }
inline constexpr int file_of(Square sq) { return sq & 7; }
inline constexpr int rank_of(Square sq) { return sq >> 4; }
inline constexpr bool on_board(Square sq) {
  return sq >= 0 && sq < 128 && (sq & 0x88) == 0;
}

inline constexpr Square SQ_A1 = 0;
inline constexpr Square SQ_B1 = 1;
inline constexpr Square SQ_C1 = 2;
inline constexpr Square SQ_D1 = 3;
inline constexpr Square SQ_E1 = 4;
inline constexpr Square SQ_F1 = 5;
inline constexpr Square SQ_G1 = 6;
inline constexpr Square SQ_H1 = 7;
inline constexpr Square SQ_A8 = 112;
inline constexpr Square SQ_D8 = 115;
inline constexpr Square SQ_E8 = 116;
inline constexpr Square SQ_F8 = 117;
inline constexpr Square SQ_H8 = 119;

inline std::string square_to_string(Square sq) {
  if (!on_board(sq)) return "-";
  std::string s;
  s += static_cast<char>('a' + file_of(sq));
  s += static_cast<char>('1' + rank_of(sq));
  return s;
}

// Parses lowercase square text like "e4". Returns SQ_NONE on failure.
inline Square parse_square(const std::string& text) {
  if (text.size() != 2) return SQ_NONE;
  const int file = text[0] - 'a';
  const int rank = text[1] - '1';
  if (file < 0 || file > 7 || rank < 0 || rank > 7) return SQ_NONE;
  return make_square(file, rank);
}

// ---------------------------------------------------------------------------
// Move: 16-bit encoding
//   bits  0..5  destination square (0..63 = rank * 8 + file)
//   bits  6..11 origin square      (0..63)
//   bits 12..13 promotion piece    (0=N, 1=B, 2=R, 3=Q)
//   bits 14..15 flag               (normal, promotion, en passant, castling)
// Capture status is derived from the board when the move is made.
// ---------------------------------------------------------------------------

class Move {
 public:
  enum Flag : uint16_t {
    NORMAL = 0,
    PROMOTION = 1,
    EN_PASSANT = 2,
    CASTLING = 3
  };

  constexpr Move() noexcept : data_(0) {}
  constexpr explicit Move(uint16_t data) noexcept : data_(data) {}

  static constexpr Move create(Square from, Square to, Flag flag = NORMAL,
                               PieceType promotion_piece = NO_PIECE_TYPE) noexcept {
    uint16_t promo_bits = 0;
    if (flag == PROMOTION) {
      promo_bits = static_cast<uint16_t>(promotion_piece - KNIGHT);
    }
    const uint16_t data = static_cast<uint16_t>(
        to64(to) | (to64(from) << 6) | (promo_bits << 12) |
        (static_cast<uint16_t>(flag) << 14));
    return Move(data);
  }

  constexpr Square from() const { return from64((data_ >> 6) & 0x3F); }
  constexpr Square to() const { return from64(data_ & 0x3F); }
  constexpr Flag flag() const { return static_cast<Flag>((data_ >> 14) & 3); }
  constexpr PieceType promotion() const {
    return flag() == PROMOTION
               ? static_cast<PieceType>(KNIGHT + ((data_ >> 12) & 3))
               : NO_PIECE_TYPE;
  }
  constexpr uint16_t raw() const { return data_; }
  constexpr bool is_none() const { return data_ == 0; }

  static constexpr Move none() { return Move(0); }

  constexpr bool operator==(const Move& other) const { return data_ == other.data_; }
  constexpr bool operator!=(const Move& other) const { return data_ != other.data_; }

 private:
  static constexpr int to64(Square sq) { return ((sq >> 4) << 3) | (sq & 7); }
  static constexpr Square from64(int sq64) { return ((sq64 >> 3) << 4) | (sq64 & 7); }

  uint16_t data_;
};

// Fixed-capacity move list. The theoretical maximum of legal chess moves is
// 218; 512 leaves ample room for pseudo-legal lists too.
struct MoveList {
  static constexpr int kMaxMoves = 512;

  Move moves[kMaxMoves];
  int count = 0;

  void add(Move m) {
    if (count < kMaxMoves) moves[count++] = m;
  }
  bool empty() const { return count == 0; }
  Move* begin() { return moves; }
  Move* end() { return moves + count; }
  const Move* begin() const { return moves; }
  const Move* end() const { return moves + count; }
  Move& operator[](int i) { return moves[i]; }
  const Move& operator[](int i) const { return moves[i]; }
};

}  // namespace nesolagus
