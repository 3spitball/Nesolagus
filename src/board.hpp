#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "types.hpp"

namespace nesolagus {

// 0x88 mailbox board with incremental Zobrist hashing, piece lists and an
// undo stack. make_move() accepts pseudo-legal moves; callers use
// generate_legal_moves() (or the perft-style make/check/unmake pattern) to
// obtain legal play.
class Board {
 public:
  static constexpr uint8_t WHITE_OO = 1;
  static constexpr uint8_t WHITE_OOO = 2;
  static constexpr uint8_t BLACK_OO = 4;
  static constexpr uint8_t BLACK_OOO = 8;

  static constexpr const char* kStartFen =
      "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1";

  struct PieceList {
    int count = 0;
    Square squares[16];
  };

  Board();

  // Resets to an empty, side-to-move-white board. No valid FEN yet.
  void clear();

  // Parses a FEN string (4..6 fields). On failure returns false and leaves the
  // board unchanged. Validates structure, piece counts, kings and ep square.
  bool set_fen(const std::string& fen);
  void set_startpos();
  std::string fen() const;

  // --- Accessors -----------------------------------------------------------
  Piece piece_at(Square sq) const { return squares_[sq]; }
  Color side_to_move() const { return side_to_move_; }
  uint8_t castling_rights() const { return castling_rights_; }
  Square ep_square() const { return ep_square_; }
  int halfmove_clock() const { return halfmove_clock_; }
  int fullmove_number() const { return fullmove_number_; }
  uint64_t key() const { return key_; }
  Square king_square(Color c) const { return king_sq_[c]; }
  const PieceList& piece_list(Piece p) const { return piece_lists_[p]; }
  int piece_count(Piece p) const { return piece_lists_[p].count; }
  int ply() const { return static_cast<int>(undo_stack_.size()); }

  // --- Rules / state queries ----------------------------------------------
  bool is_attacked(Square sq, Color by) const;
  bool in_check(Color c) const;
  bool in_check() const { return in_check(side_to_move_); }

  void make_move(Move m);
  void unmake_move(Move m);

  // Recomputes the Zobrist key from scratch (used by tests and FEN loading).
  uint64_t compute_hash() const;

  // Occurrences of the current position in the game history (1 = first time),
  // scanning back at most halfmove_clock_ plies. Only even offsets can match
  // because the key includes the side to move.
  int repetition_count() const;
  // True when the current position also occurred earlier in the same search
  // window (equivalent to repetition_count() >= 2, with early exit).
  bool has_repetition() const;
  bool is_fifty_move_draw() const { return halfmove_clock_ >= 100; }
  bool is_draw_by_repetition() const { return repetition_count() >= 3; }
  bool is_insufficient_material() const;
  // Fifty-move, threefold repetition or insufficient material. Stalemate and
  // checkmate are determined by legal move availability.
  bool is_draw() const;

  // Verifies piece lists, king squares, key and history against the board.
  bool is_consistent() const;

 private:
  struct EmptyTag {};
  explicit Board(EmptyTag);

  struct Undo {
    uint8_t castling;
    int ep_square;
    int halfmove;
    int fullmove;
    uint64_t key;
    Piece captured;
  };

  bool has_legal_ep_capture() const;
  bool ep_capture_is_legal(Square from) const;
  void add_piece(Square sq, Piece p);
  void remove_piece(Square sq);

  Piece squares_[128];
  PieceList piece_lists_[12];
  int piece_index_[128];

  Color side_to_move_;
  uint8_t castling_rights_;
  Square ep_square_;
  int halfmove_clock_;
  int fullmove_number_;
  uint64_t key_;
  Square king_sq_[2];

  std::vector<Undo> undo_stack_;
  std::vector<uint64_t> position_keys_;
};

}  // namespace nesolagus
