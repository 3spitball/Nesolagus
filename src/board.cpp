#include "board.hpp"

#include <cassert>
#include <sstream>
#include <utility>

namespace nesolagus {
namespace {

// ---------------------------------------------------------------------------
// Deterministic Zobrist tables (fixed seed; never persisted across builds)
// ---------------------------------------------------------------------------

uint64_t splitmix64(uint64_t& state) {
  uint64_t z = (state += 0x9E3779B97F4A7C15ULL);
  z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
  z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
  return z ^ (z >> 31);
}

struct Zobrist {
  uint64_t psq[12][128];
  uint64_t side;
  uint64_t castling[16];
  uint64_t ep[8];

  Zobrist() {
    uint64_t state = 0x4E45534F4C414755ULL;  // "NESOLAGU"
    for (int p = 0; p < 12; ++p) {
      for (int sq = 0; sq < 128; ++sq) {
        psq[p][sq] = splitmix64(state);
      }
    }
    side = splitmix64(state);
    for (int i = 0; i < 16; ++i) castling[i] = splitmix64(state);
    for (int i = 0; i < 8; ++i) ep[i] = splitmix64(state);
  }
};

const Zobrist& zobrist() {
  static const Zobrist table;
  return table;
}

Piece piece_from_char(char c) {
  switch (c) {
    case 'P': return W_PAWN;
    case 'N': return W_KNIGHT;
    case 'B': return W_BISHOP;
    case 'R': return W_ROOK;
    case 'Q': return W_QUEEN;
    case 'K': return W_KING;
    case 'p': return B_PAWN;
    case 'n': return B_KNIGHT;
    case 'b': return B_BISHOP;
    case 'r': return B_ROOK;
    case 'q': return B_QUEEN;
    case 'k': return B_KING;
    default: return NO_PIECE;
  }
}

char char_from_piece(Piece p) {
  static const char kChars[] = "PNBRQKpnbrqk";
  return kChars[static_cast<int>(p)];
}

// Removes castling rights when a king or rook leaves, or a rook is captured on,
// one of the four corners / king start squares.
uint8_t castling_mask_for(Square sq) {
  switch (sq) {
    case SQ_E1:
      return static_cast<uint8_t>(~(Board::WHITE_OO | Board::WHITE_OOO));
    case SQ_A1:
      return static_cast<uint8_t>(~Board::WHITE_OOO);
    case SQ_H1:
      return static_cast<uint8_t>(~Board::WHITE_OO);
    case SQ_E8:
      return static_cast<uint8_t>(~(Board::BLACK_OO | Board::BLACK_OOO));
    case SQ_A8:
      return static_cast<uint8_t>(~Board::BLACK_OOO);
    case SQ_H8:
      return static_cast<uint8_t>(~Board::BLACK_OO);
    default:
      return 0xFF;
  }
}

bool parse_small_uint(const std::string& text, int max_value, int& out) {
  if (text.empty()) return false;
  long long value = 0;
  for (char c : text) {
    if (c < '0' || c > '9') return false;
    value = value * 10 + (c - '0');
    if (value > max_value) return false;
  }
  out = static_cast<int>(value);
  return true;
}

}  // namespace

// ---------------------------------------------------------------------------
// Construction / FEN
// ---------------------------------------------------------------------------

Board::Board() {
  clear();
  set_startpos();
}

Board::Board(EmptyTag) {
  clear();
}

void Board::clear() {
  for (int i = 0; i < 128; ++i) {
    squares_[i] = NO_PIECE;
    piece_index_[i] = -1;
  }
  for (int p = 0; p < 12; ++p) piece_lists_[p].count = 0;
  side_to_move_ = WHITE;
  castling_rights_ = 0;
  ep_square_ = SQ_NONE;
  halfmove_clock_ = 0;
  fullmove_number_ = 1;
  key_ = 0;
  king_sq_[WHITE] = -1;
  king_sq_[BLACK] = -1;
  undo_stack_.clear();
  position_keys_.clear();
}

void Board::set_startpos() {
  const bool ok = set_fen(kStartFen);
  (void)ok;
  assert(ok);
}

bool Board::set_fen(const std::string& fen) {
  std::vector<std::string> tokens;
  {
    std::istringstream iss(fen);
    std::string token;
    while (iss >> token) tokens.push_back(token);
  }
  if (tokens.size() < 4 || tokens.size() > 6) return false;

  Board tmp(EmptyTag{});

  // Field 1: piece placement (rank 8 down to rank 1).
  int counts[12] = {0};
  int color_counts[2] = {0, 0};
  int rank = 7;
  int file = 0;
  for (char c : tokens[0]) {
    if (c == '/') {
      if (file != 8 || rank == 0) return false;
      --rank;
      file = 0;
    } else if (c >= '1' && c <= '8') {
      file += c - '0';
      if (file > 8) return false;
    } else {
      const Piece piece = piece_from_char(c);
      if (piece == NO_PIECE || file >= 8) return false;
      const PieceType pt = piece_type(piece);
      const Color color = piece_color(piece);
      if (pt == PAWN && (rank == 0 || rank == 7)) return false;
      if (++counts[piece] > 16) return false;
      if (pt == PAWN && counts[piece] > 8) return false;
      if (++color_counts[color] > 16) return false;
      const Square sq = make_square(file, rank);
      tmp.add_piece(sq, piece);
      if (pt == KING) tmp.king_sq_[color] = sq;
      ++file;
    }
  }
  if (file != 8 || rank != 0) return false;
  if (counts[W_KING] != 1 || counts[B_KING] != 1) return false;

  // Field 2: side to move.
  if (tokens[1] == "w") {
    tmp.side_to_move_ = WHITE;
  } else if (tokens[1] == "b") {
    tmp.side_to_move_ = BLACK;
  } else {
    return false;
  }

  // Field 3: castling availability.
  if (tokens[2] != "-") {
    for (char c : tokens[2]) {
      uint8_t right = 0;
      switch (c) {
        case 'K': right = WHITE_OO; break;
        case 'Q': right = WHITE_OOO; break;
        case 'k': right = BLACK_OO; break;
        case 'q': right = BLACK_OOO; break;
        default: return false;
      }
      if (tmp.castling_rights_ & right) return false;
      tmp.castling_rights_ |= right;
    }
  }
  const Piece white_king = make_piece(WHITE, KING);
  const Piece black_king = make_piece(BLACK, KING);
  if ((tmp.castling_rights_ & WHITE_OO) &&
      (tmp.squares_[SQ_E1] != white_king ||
       tmp.squares_[SQ_H1] != make_piece(WHITE, ROOK))) {
    return false;
  }
  if ((tmp.castling_rights_ & WHITE_OOO) &&
      (tmp.squares_[SQ_E1] != white_king ||
       tmp.squares_[SQ_A1] != make_piece(WHITE, ROOK))) {
    return false;
  }
  if ((tmp.castling_rights_ & BLACK_OO) &&
      (tmp.squares_[SQ_E8] != black_king ||
       tmp.squares_[SQ_H8] != make_piece(BLACK, ROOK))) {
    return false;
  }
  if ((tmp.castling_rights_ & BLACK_OOO) &&
      (tmp.squares_[SQ_E8] != black_king ||
       tmp.squares_[SQ_A8] != make_piece(BLACK, ROOK))) {
    return false;
  }

  // Field 4: en passant target square.
  if (tokens[3] == "-") {
    tmp.ep_square_ = SQ_NONE;
  } else {
    const Square ep = parse_square(tokens[3]);
    if (ep == SQ_NONE) return false;
    const int ep_rank = rank_of(ep);
    const bool rank_ok = (tmp.side_to_move_ == WHITE && ep_rank == 5) ||
                         (tmp.side_to_move_ == BLACK && ep_rank == 2);
    if (!rank_ok) return false;
    if (tmp.squares_[ep] != NO_PIECE) return false;
    tmp.ep_square_ = ep;
  }

  // Fields 5-6: halfmove clock and fullmove number (optional in practice).
  int halfmove = 0;
  int fullmove = 1;
  if (tokens.size() >= 5 && !parse_small_uint(tokens[4], 1000000, halfmove)) {
    return false;
  }
  if (tokens.size() >= 6 &&
      (!parse_small_uint(tokens[5], 100000000, fullmove) || fullmove < 1)) {
    return false;
  }
  tmp.halfmove_clock_ = halfmove;
  tmp.fullmove_number_ = fullmove;

  if (tmp.in_check(opposite(tmp.side_to_move()))) return false;

  tmp.key_ = tmp.compute_hash();
  tmp.position_keys_.assign(1, tmp.key_);
  tmp.undo_stack_.clear();
  *this = std::move(tmp);
  return true;
}

std::string Board::fen() const {
  std::string out;
  out.reserve(96);
  for (int rank = 7; rank >= 0; --rank) {
    int empty = 0;
    for (int file = 0; file < 8; ++file) {
      const Piece p = squares_[make_square(file, rank)];
      if (p == NO_PIECE) {
        ++empty;
      } else {
        if (empty > 0) {
          out += static_cast<char>('0' + empty);
          empty = 0;
        }
        out += char_from_piece(p);
      }
    }
    if (empty > 0) out += static_cast<char>('0' + empty);
    if (rank > 0) out += '/';
  }
  out += side_to_move_ == WHITE ? " w " : " b ";

  std::string castling;
  if (castling_rights_ & WHITE_OO) castling += 'K';
  if (castling_rights_ & WHITE_OOO) castling += 'Q';
  if (castling_rights_ & BLACK_OO) castling += 'k';
  if (castling_rights_ & BLACK_OOO) castling += 'q';
  out += castling.empty() ? "-" : castling;
  out += ' ';
  out += ep_square_ == SQ_NONE ? "-" : square_to_string(ep_square_);
  out += ' ';
  out += std::to_string(halfmove_clock_);
  out += ' ';
  out += std::to_string(fullmove_number_);
  return out;
}

// ---------------------------------------------------------------------------
// Piece bookkeeping
// ---------------------------------------------------------------------------

void Board::add_piece(Square sq, Piece p) {
  assert(on_board(sq));
  assert(squares_[sq] == NO_PIECE);
  PieceList& list = piece_lists_[p];
  assert(list.count < 16);
  squares_[sq] = p;
  piece_index_[sq] = list.count;
  list.squares[list.count++] = sq;
  key_ ^= zobrist().psq[p][sq];
}

void Board::remove_piece(Square sq) {
  assert(on_board(sq));
  const Piece p = squares_[sq];
  assert(p != NO_PIECE);
  PieceList& list = piece_lists_[p];
  const int idx = piece_index_[sq];
  const Square last = list.squares[--list.count];
  if (idx < list.count) {
    list.squares[idx] = last;
    piece_index_[last] = idx;
  }
  squares_[sq] = NO_PIECE;
  piece_index_[sq] = -1;
  key_ ^= zobrist().psq[p][sq];
}

// An en passant target only matters for repetition and hashing if the side to
// move can actually capture on it; otherwise it is not a different position.
bool Board::has_legal_ep_capture() const {
  if (ep_square_ == SQ_NONE) return false;
  const Color us = side_to_move_;
  const int push = us == WHITE ? 16 : -16;
  const Square captured = ep_square_ - push;
  if (!on_board(captured) ||
      squares_[captured] != make_piece(opposite(us), PAWN)) {
    return false;
  }
  const Piece pawn = make_piece(us, PAWN);
  const Square candidates[2] = {captured - 1, captured + 1};
  for (Square from : candidates) {
    if (on_board(from) && squares_[from] == pawn &&
        ep_capture_is_legal(from)) {
      return true;
    }
  }
  return false;
}

bool Board::ep_capture_is_legal(Square from) const {
  Board probe(EmptyTag{});
  for (int i = 0; i < 128; ++i) probe.squares_[i] = squares_[i];
  probe.king_sq_[WHITE] = king_sq_[WHITE];
  probe.king_sq_[BLACK] = king_sq_[BLACK];

  const Color us = side_to_move_;
  const Square to = ep_square_;
  const Square captured = us == WHITE ? to - 16 : to + 16;
  const Piece moving = squares_[from];
  probe.squares_[captured] = NO_PIECE;
  probe.squares_[from] = NO_PIECE;
  probe.squares_[to] = moving;
  return !probe.in_check(us);
}

// ---------------------------------------------------------------------------
// Attacks
// ---------------------------------------------------------------------------

bool Board::is_attacked(Square sq, Color by) const {
  if (!on_board(sq)) return false;

  // Pawns.
  if (by == WHITE) {
    const Square s1 = sq - 17;
    const Square s2 = sq - 15;
    if (on_board(s1) && squares_[s1] == W_PAWN) return true;
    if (on_board(s2) && squares_[s2] == W_PAWN) return true;
  } else {
    const Square s1 = sq + 15;
    const Square s2 = sq + 17;
    if (on_board(s1) && squares_[s1] == B_PAWN) return true;
    if (on_board(s2) && squares_[s2] == B_PAWN) return true;
  }

  // Knights.
  static constexpr int kKnightOffsets[8] = {33, 31, 18, 14, -33, -31, -18, -14};
  const Piece knight = make_piece(by, KNIGHT);
  for (int offset : kKnightOffsets) {
    const Square s = sq + offset;
    if (on_board(s) && squares_[s] == knight) return true;
  }

  // King.
  static constexpr int kKingOffsets[8] = {1, -1, 16, -16, 17, 15, -17, -15};
  const Piece king = make_piece(by, KING);
  for (int offset : kKingOffsets) {
    const Square s = sq + offset;
    if (on_board(s) && squares_[s] == king) return true;
  }

  // Diagonal sliders: bishops and queens.
  static constexpr int kBishopOffsets[4] = {17, 15, -17, -15};
  const Piece bishop = make_piece(by, BISHOP);
  const Piece queen = make_piece(by, QUEEN);
  for (int offset : kBishopOffsets) {
    for (Square s = sq + offset; on_board(s); s += offset) {
      const Piece p = squares_[s];
      if (p == NO_PIECE) continue;
      if (p == bishop || p == queen) return true;
      break;
    }
  }

  // Orthogonal sliders: rooks and queens.
  static constexpr int kRookOffsets[4] = {16, 1, -16, -1};
  const Piece rook = make_piece(by, ROOK);
  for (int offset : kRookOffsets) {
    for (Square s = sq + offset; on_board(s); s += offset) {
      const Piece p = squares_[s];
      if (p == NO_PIECE) continue;
      if (p == rook || p == queen) return true;
      break;
    }
  }
  return false;
}

bool Board::in_check(Color c) const {
  const Square king = king_sq_[c];
  if (!on_board(king)) return false;
  return is_attacked(king, opposite(c));
}

// ---------------------------------------------------------------------------
// Make / unmake
// ---------------------------------------------------------------------------

void Board::make_move(Move m) {
  const Zobrist& z = zobrist();
  const Color us = side_to_move_;
  const Color them = opposite(us);
  const Square from = m.from();
  const Square to = m.to();
  const Move::Flag flag = m.flag();
  const Piece moving = squares_[from];

  assert(on_board(from) && on_board(to));
  assert(moving != NO_PIECE && piece_color(moving) == us);
  assert(flag != Move::PROMOTION || piece_type(moving) == PAWN);

  Undo undo;
  undo.castling = castling_rights_;
  undo.ep_square = ep_square_;
  undo.halfmove = halfmove_clock_;
  undo.fullmove = fullmove_number_;
  undo.key = key_;
  undo.captured = NO_PIECE;

  Square captured_sq = to;
  if (flag == Move::EN_PASSANT) {
    captured_sq = us == WHITE ? to - 16 : to + 16;
    undo.captured = squares_[captured_sq];
  } else if (flag != Move::CASTLING) {
    undo.captured = squares_[to];
  }
  assert(undo.captured == NO_PIECE || piece_color(undo.captured) == them);

  // Castling rights and en passant square leave the hash.
  const bool old_ep_hashed =
      ep_square_ != SQ_NONE && has_legal_ep_capture();
  key_ ^= z.castling[castling_rights_];
  if (old_ep_hashed) key_ ^= z.ep[file_of(ep_square_)];
  castling_rights_ = static_cast<uint8_t>(castling_rights_ &
                                          castling_mask_for(from) &
                                          castling_mask_for(to));
  key_ ^= z.castling[castling_rights_];

  if (undo.captured != NO_PIECE) remove_piece(captured_sq);
  remove_piece(from);

  Piece placed = moving;
  if (flag == Move::PROMOTION) {
    placed = make_piece(us, m.promotion());
  }
  add_piece(to, placed);

  if (flag == Move::CASTLING) {
    const bool king_side = to > from;
    const Square rook_from = us == WHITE ? (king_side ? SQ_H1 : SQ_A1)
                                         : (king_side ? SQ_H8 : SQ_A8);
    const Square rook_to = us == WHITE ? (king_side ? SQ_F1 : SQ_D1)
                                       : (king_side ? SQ_F8 : SQ_D8);
    const Piece rook = make_piece(us, ROOK);
    assert(squares_[rook_from] == rook);
    remove_piece(rook_from);
    add_piece(rook_to, rook);
  }

  if (piece_type(moving) == KING) king_sq_[us] = to;

  // New en passant square after a double pawn push.
  ep_square_ = SQ_NONE;
  if (piece_type(moving) == PAWN && (to - from == 32 || from - to == 32)) {
    ep_square_ = us == WHITE ? from + 16 : from - 16;
  }

  if (piece_type(moving) == PAWN || undo.captured != NO_PIECE) {
    halfmove_clock_ = 0;
  } else {
    ++halfmove_clock_;
  }
  if (us == BLACK) ++fullmove_number_;

  side_to_move_ = them;
  key_ ^= z.side;
  if (ep_square_ != SQ_NONE && has_legal_ep_capture()) {
    key_ ^= z.ep[file_of(ep_square_)];
  }

  undo_stack_.push_back(undo);
  position_keys_.push_back(key_);
}

void Board::unmake_move(Move m) {
  assert(!undo_stack_.empty());
  const Undo undo = undo_stack_.back();
  undo_stack_.pop_back();
  position_keys_.pop_back();

  const Color us = opposite(side_to_move_);  // side that made the move
  const Square from = m.from();
  const Square to = m.to();
  const Move::Flag flag = m.flag();

  const Piece placed = squares_[to];
  assert(placed != NO_PIECE);
  const Piece moving = flag == Move::PROMOTION ? make_piece(us, PAWN) : placed;

  remove_piece(to);
  add_piece(from, moving);

  if (undo.captured != NO_PIECE) {
    const Square captured_sq =
        flag == Move::EN_PASSANT ? (us == WHITE ? to - 16 : to + 16) : to;
    add_piece(captured_sq, undo.captured);
  }

  if (flag == Move::CASTLING) {
    const bool king_side = to > from;
    const Square rook_from = us == WHITE ? (king_side ? SQ_H1 : SQ_A1)
                                         : (king_side ? SQ_H8 : SQ_A8);
    const Square rook_to = us == WHITE ? (king_side ? SQ_F1 : SQ_D1)
                                       : (king_side ? SQ_F8 : SQ_D8);
    const Piece rook = make_piece(us, ROOK);
    remove_piece(rook_to);
    add_piece(rook_from, rook);
  }

  if (piece_type(moving) == KING) king_sq_[us] = from;

  side_to_move_ = us;
  castling_rights_ = undo.castling;
  ep_square_ = undo.ep_square;
  halfmove_clock_ = undo.halfmove;
  fullmove_number_ = undo.fullmove;
  key_ = undo.key;
}

// ---------------------------------------------------------------------------
// Hashing, repetition, draws, consistency
// ---------------------------------------------------------------------------

uint64_t Board::compute_hash() const {
  const Zobrist& z = zobrist();
  uint64_t hash = 0;
  for (int rank = 0; rank < 8; ++rank) {
    for (int file = 0; file < 8; ++file) {
      const Square sq = make_square(file, rank);
      const Piece p = squares_[sq];
      if (p != NO_PIECE) hash ^= z.psq[p][sq];
    }
  }
  if (side_to_move_ == BLACK) hash ^= z.side;
  hash ^= z.castling[castling_rights_];
  if (ep_square_ != SQ_NONE && has_legal_ep_capture()) {
    hash ^= z.ep[file_of(ep_square_)];
  }
  return hash;
}

int Board::repetition_count() const {
  const int n = static_cast<int>(position_keys_.size());
  if (n == 0) return 0;
  int back = halfmove_clock_;
  if (back > n - 1) back = n - 1;
  int count = 0;
  // The key includes the side to move, which flips every ply, so only even
  // distances from the current position can repeat.
  for (int i = 0; i <= back; i += 2) {
    if (position_keys_[static_cast<std::size_t>(n - 1 - i)] == key_) ++count;
  }
  return count;
}

bool Board::has_repetition() const {
  const int n = static_cast<int>(position_keys_.size());
  if (n < 2) return false;
  int back = halfmove_clock_;
  if (back > n - 1) back = n - 1;
  for (int i = 2; i <= back; i += 2) {
    if (position_keys_[static_cast<std::size_t>(n - 1 - i)] == key_) return true;
  }
  return false;
}

bool Board::is_insufficient_material() const {
  if (piece_count(W_PAWN) + piece_count(B_PAWN) > 0) return false;
  if (piece_count(W_ROOK) + piece_count(B_ROOK) > 0) return false;
  if (piece_count(W_QUEEN) + piece_count(B_QUEEN) > 0) return false;

  const int knights = piece_count(W_KNIGHT) + piece_count(B_KNIGHT);
  const int bishops = piece_count(W_BISHOP) + piece_count(B_BISHOP);

  if (knights > 0) {
    return knights + bishops <= 1;  // K vs K+minor only
  }
  if (bishops <= 1) return true;  // K vs K, or K+minor vs K

  // With no knights or pawns left, any number of bishops on one square colour
  // cannot deliver mate (this includes K+B+B vs K with same-coloured bishops).
  bool light_bishop = false;
  bool dark_bishop = false;
  for (Color c : {WHITE, BLACK}) {
    const PieceList& list = piece_list(make_piece(c, BISHOP));
    for (int i = 0; i < list.count; ++i) {
      const Square sq = list.squares[i];
      if (((file_of(sq) + rank_of(sq)) & 1) == 0) {
        dark_bishop = true;
      } else {
        light_bishop = true;
      }
    }
  }
  return !(light_bishop && dark_bishop);
}

bool Board::is_draw() const {
  return is_fifty_move_draw() || is_draw_by_repetition() ||
         is_insufficient_material();
}

bool Board::is_consistent() const {
  int listed[128];
  for (int i = 0; i < 128; ++i) listed[i] = 0;

  int total_listed = 0;
  for (int p = 0; p < 12; ++p) {
    const PieceList& list = piece_lists_[p];
    if (list.count < 0 || list.count > 16) return false;
    total_listed += list.count;
    for (int i = 0; i < list.count; ++i) {
      const Square sq = list.squares[i];
      if (!on_board(sq)) return false;
      if (squares_[sq] != static_cast<Piece>(p)) return false;
      if (piece_index_[sq] != i) return false;
      if (++listed[sq] > 1) return false;
    }
  }

  int total_on_board = 0;
  for (int rank = 0; rank < 8; ++rank) {
    for (int file = 0; file < 8; ++file) {
      const Square sq = make_square(file, rank);
      if (squares_[sq] == NO_PIECE) {
        if (piece_index_[sq] != -1) return false;
      } else {
        ++total_on_board;
        if (piece_index_[sq] < 0) return false;
        if (listed[sq] != 1) return false;
      }
    }
  }
  if (total_on_board != total_listed) return false;

  for (Color c : {WHITE, BLACK}) {
    const Square ks = king_sq_[c];
    if (!on_board(ks) || squares_[ks] != make_piece(c, KING)) return false;
  }

  if (key_ != compute_hash()) return false;
  if (position_keys_.empty() || position_keys_.back() != key_) return false;
  return true;
}

}  // namespace nesolagus
