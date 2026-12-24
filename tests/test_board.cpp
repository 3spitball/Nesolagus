#include <algorithm>
#include <cstdint>
#include <random>
#include <string>
#include <vector>

#include "board.hpp"
#include "movegen.hpp"
#include "perft_positions.hpp"
#include "test_framework.hpp"

namespace {

using namespace nesolagus;

bool has_legal_move(Board& board, const std::string& uci) {
  MoveList legal;
  generate_legal_moves(board, legal);
  for (const Move& m : legal) {
    if (move_to_uci(m) == uci) return true;
  }
  return false;
}

bool has_pseudo_move(Board& board, const std::string& uci) {
  MoveList pseudo;
  generate_pseudo_legal(board, pseudo, GenType::All);
  for (const Move& m : pseudo) {
    if (move_to_uci(m) == uci) return true;
  }
  return false;
}

bool has_move_in(const MoveList& moves, const std::string& uci) {
  for (const Move& m : moves) {
    if (move_to_uci(m) == uci) return true;
  }
  return false;
}

std::vector<uint16_t> move_keys(const MoveList& moves) {
  std::vector<uint16_t> keys;
  keys.reserve(static_cast<std::size_t>(moves.count));
  for (const Move& m : moves) keys.push_back(m.raw());
  return keys;
}

void play_uci(Board& board, const std::string& uci) {
  Move move;
  const bool ok = parse_uci_move(board, uci, move);
  CHECK(ok);
  board.make_move(move);
}

int legal_move_count(Board& board) {
  MoveList legal;
  generate_legal_moves(board, legal);
  return legal.count;
}

}  // namespace

TEST(square_and_move_encoding) {
  using namespace nesolagus;

  CHECK(on_board(SQ_A1));
  CHECK(on_board(SQ_H8));
  CHECK(on_board(make_square(4, 3)));
  CHECK(!on_board(8));
  CHECK(!on_board(15));
  CHECK(!on_board(128));
  CHECK(!on_board(-1));
  CHECK(!on_board(SQ_NONE));

  for (int rank = 0; rank < 8; ++rank) {
    for (int file = 0; file < 8; ++file) {
      const Square sq = make_square(file, rank);
      CHECK_EQ(file_of(sq), file);
      CHECK_EQ(rank_of(sq), rank);
      CHECK_EQ(parse_square(square_to_string(sq)), sq);
    }
  }
  CHECK_EQ(square_to_string(make_square(4, 3)), std::string("e4"));
  CHECK_EQ(square_to_string(SQ_NONE), std::string("-"));
  CHECK_EQ(parse_square("e4"), make_square(4, 3));
  CHECK_EQ(parse_square("a1"), SQ_A1);
  CHECK_EQ(parse_square("h8"), SQ_H8);
  CHECK_EQ(parse_square("e9"), SQ_NONE);
  CHECK_EQ(parse_square("i1"), SQ_NONE);
  CHECK_EQ(parse_square("e"), SQ_NONE);
  CHECK_EQ(parse_square(""), SQ_NONE);

  const Square e2 = make_square(4, 1);
  const Square e4 = make_square(4, 3);
  const Move quiet = Move::create(e2, e4);
  CHECK_EQ(quiet.from(), e2);
  CHECK_EQ(quiet.to(), e4);
  CHECK(quiet.flag() == Move::NORMAL);
  CHECK(quiet.promotion() == NO_PIECE_TYPE);
  CHECK(!quiet.is_none());
  CHECK(Move::none().is_none());
  CHECK(quiet != Move::none());

  const Move ep = Move::create(make_square(4, 4), make_square(3, 5), Move::EN_PASSANT);
  CHECK(ep.flag() == Move::EN_PASSANT);
  CHECK_EQ(ep.promotion(), NO_PIECE_TYPE);

  const Move castle = Move::create(SQ_E1, SQ_G1, Move::CASTLING);
  CHECK(castle.flag() == Move::CASTLING);
  CHECK_EQ(castle.from(), SQ_E1);
  CHECK_EQ(castle.to(), SQ_G1);

  for (int pt = KNIGHT; pt <= QUEEN; ++pt) {
    const Move promo = Move::create(make_square(0, 6), make_square(0, 7),
                                    Move::PROMOTION, static_cast<PieceType>(pt));
    CHECK(promo.flag() == Move::PROMOTION);
    CHECK_EQ(promo.promotion(), pt);
    CHECK_EQ(promo.from(), make_square(0, 6));
    CHECK_EQ(promo.to(), make_square(0, 7));
  }
}

TEST(startpos_fen_hash_and_pieces) {
  using namespace nesolagus;

  Board board;
  CHECK_EQ(board.fen(), std::string(Board::kStartFen));
  CHECK(board.is_consistent());
  CHECK_EQ(board.key(), board.compute_hash());
  CHECK(board.key() != 0);
  CHECK_EQ(board.ply(), 0);
  CHECK(board.side_to_move() == WHITE);
  CHECK_EQ(static_cast<int>(board.castling_rights()), 15);
  CHECK_EQ(board.ep_square(), SQ_NONE);
  CHECK_EQ(board.halfmove_clock(), 0);
  CHECK_EQ(board.fullmove_number(), 1);
  CHECK(board.king_square(WHITE) == SQ_E1);
  CHECK(board.king_square(BLACK) == SQ_E8);

  const int expected_counts[] = {8, 2, 2, 2, 1, 1};
  for (int pt = PAWN; pt <= KING; ++pt) {
    CHECK_EQ(board.piece_count(make_piece(WHITE, static_cast<PieceType>(pt))),
             expected_counts[pt]);
    CHECK_EQ(board.piece_count(make_piece(BLACK, static_cast<PieceType>(pt))),
             expected_counts[pt]);
  }
  CHECK_EQ(board.piece_count(W_PAWN), 8);
  CHECK_EQ(board.piece_count(B_PAWN), 8);
  CHECK(board.piece_at(SQ_A1) == W_ROOK);
  CHECK(board.piece_at(SQ_E8) == B_KING);
  CHECK(board.piece_at(make_square(4, 3)) == NO_PIECE);

  Board short_fen;
  CHECK(short_fen.set_fen("4k3/8/8/8/8/8/8/4K3 w - -"));
  CHECK_EQ(short_fen.fen(), std::string("4k3/8/8/8/8/8/8/4K3 w - - 0 1"));
  CHECK(short_fen.is_consistent());
}

TEST(fen_roundtrip) {
  using namespace nesolagus;

  const char* fens[] = {
      Board::kStartFen,
      test::kKiwipeteFen,
      test::kPosition3Fen,
      test::kPosition4Fen,
      test::kPosition4MirrorFen,
      test::kPosition5Fen,
      test::kPosition6Fen,
      "4k3/8/8/8/8/8/8/4K3 w - - 0 1",
      "4k3/8/8/8/8/8/8/4K2R w K - 0 1",
      "4k3/8/8/8/8/8/8/R3K3 w Q - 0 1",
      "4k3/8/8/8/8/8/8/R3K2R w KQ - 0 1",
      "4k2r/8/8/8/8/8/8/4K3 b k - 0 1",
      "r3k3/8/8/8/8/8/8/4K3 b q - 0 1",
      "r3k2r/8/8/8/8/8/8/R3K2R b KQkq - 12 34",
      "4kb2/8/8/8/8/8/8/2B1K3 w - - 0 1",
      "4k3/P7/8/8/8/8/8/4K3 w - - 0 1",
      "1n2k3/P7/8/8/8/8/8/4K3 w - - 0 1",
      "rnbqkbnr/ppp1p1pp/8/3pP3/8/8/PPPP1PPP/RNBQKBNR w KQkq d6 0 3",
      "8/8/8/K2pP2r/8/8/8/7k w - d6 0 1",
      "7k/5Q2/6K1/8/8/8/8/8 b - - 0 1",
  };

  for (const char* fen_text : fens) {
    Board board;
    CHECK(board.set_fen(fen_text));
    CHECK_EQ(board.fen(), std::string(fen_text));
    CHECK(board.is_consistent());
    CHECK_EQ(board.key(), board.compute_hash());

    // Re-parsing our own output must produce the same key as incremental setup.
    Board reparsed;
    CHECK(reparsed.set_fen(board.fen()));
    CHECK_EQ(reparsed.key(), board.key());
  }
}

TEST(invalid_fen_rejected_without_side_effects) {
  using namespace nesolagus;

  Board board;
  const std::string original_fen = board.fen();
  const uint64_t original_key = board.key();

  const char* invalid_fens[] = {
      "",
      "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq",
      "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1 extra",
      "8/8/8/8/8/8/8/8 w - - 0 1",
      "4k3/8/8/8/8/8/8/3KK3 w - - 0 1",
      "8/8/8/8/8/8/8/4K3 w - - 0 1",
      "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBN w KQkq - 0 1",
      "rnbqkbnr/pppppppp/8/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1",
      "4k3/8/8/8/8/8/8/4K3 x - - 0 1",
      "4k3/8/8/8/8/8/8/4K3 w KX - 0 1",
      // Duplicate castling letters and rights unsupported by the pieces.
      "r3k2r/8/8/8/8/8/8/R3K2R w KK - 0 1",
      "r3k2r/8/8/8/8/8/8/R3K2R w KQkqq - 0 1",
      "r3k2r/8/8/8/8/8/8/R3K2R w KQkqQ - 0 1",
      "4k3/8/8/8/8/8/8/R3K3 w K - 0 1",
      "4k3/8/8/8/8/8/8/4K2R w Q - 0 1",
      "4k3/8/8/8/8/8/8/R2K3R w KQ - 0 1",
      "r3k3/8/8/8/8/8/8/4K3 b k - 0 1",
      "4k2r/8/8/8/8/8/8/4K3 b q - 0 1",
      "r2k3r/8/8/8/8/8/8/4K3 b kq - 0 1",
      "4k3/8/8/8/8/8/8/r3K3 w Q - 0 1",
      "4k3/8/8/8/8/8/8/4K3 w - e3 0 1",
      "4k3/8/8/8/8/8/8/4K3 b - e6 0 1",
      "4k3/8/8/8/8/8/8/4K3 w - e9 0 1",
      "4k3/8/8/8/8/8/8/4K3 w - zz 0 1",
      "4k3/8/8/8/8/8/8/4K3 w - - -1 1",
      "4k3/8/8/8/8/8/8/4K3 w - - abc 1",
      "4k3/8/8/8/8/8/8/4K3 w - - 0 0",
      "P3k3/8/8/8/8/8/8/4K3 w - - 0 1",
      "4k3/8/8/8/8/P7/PPPPPPPP/4K3 w - - 0 1",
      "4k3/8/8/8/8/8/8/4K4 w - - 0 1",
      "4k3/8/8/8/8/8/8/4K3 w - - 0 1 x",
      // The side not to move may not be in check.
      "4k3/4R3/8/8/8/8/8/4K3 w - - 0 1",
      "4k3/4r3/8/8/8/8/8/4K3 b - - 0 1",
      "8/8/8/8/8/8/4k3/4K3 w - - 0 1",
  };

  for (const char* fen_text : invalid_fens) {
    const bool accepted = board.set_fen(fen_text);
    CHECK(!accepted);
    CHECK_EQ(board.fen(), original_fen);
    CHECK_EQ(board.key(), original_key);
    CHECK(board.is_consistent());
  }
}

TEST(attack_and_check_detection) {
  using namespace nesolagus;

  Board rook_board;
  CHECK(rook_board.set_fen("4k3/8/8/8/8/8/4r3/4K3 w - - 0 1"));
  CHECK(rook_board.in_check(WHITE));
  CHECK(!rook_board.in_check(BLACK));
  CHECK(rook_board.is_attacked(make_square(4, 0), BLACK));
  CHECK(!rook_board.is_attacked(make_square(0, 0), BLACK));
  CHECK(rook_board.is_attacked(make_square(4, 5), BLACK));

  Board bishop_board;
  CHECK(bishop_board.set_fen("4k3/8/8/8/8/8/2b5/4K3 w - - 0 1"));
  CHECK(bishop_board.is_attacked(make_square(3, 0), BLACK));
  CHECK(bishop_board.is_attacked(make_square(4, 3), BLACK));
  CHECK(bishop_board.is_attacked(make_square(0, 3), BLACK));
  CHECK(!bishop_board.is_attacked(make_square(2, 0), BLACK));
  CHECK(!bishop_board.is_attacked(make_square(3, 1), BLACK));

  Board queen_board;
  CHECK(queen_board.set_fen("4k3/8/8/8/3q4/8/8/4K3 w - - 0 1"));
  CHECK(queen_board.is_attacked(make_square(3, 0), BLACK));
  CHECK(queen_board.is_attacked(make_square(6, 0), BLACK));
  CHECK(!queen_board.is_attacked(make_square(4, 0), BLACK));
  CHECK(!queen_board.in_check(WHITE));

  Board knight_board;
  CHECK(knight_board.set_fen("4k3/8/8/8/8/8/8/N3K3 w - - 0 1"));
  CHECK(knight_board.is_attacked(make_square(1, 2), WHITE));
  CHECK(knight_board.is_attacked(make_square(2, 1), WHITE));
  CHECK(!knight_board.is_attacked(make_square(1, 1), WHITE));
  CHECK(!knight_board.is_attacked(make_square(0, 2), WHITE));

  Board white_pawn_board;
  CHECK(white_pawn_board.set_fen("4k3/8/8/8/8/8/4P3/4K3 w - - 0 1"));
  CHECK(white_pawn_board.is_attacked(make_square(3, 2), WHITE));
  CHECK(white_pawn_board.is_attacked(make_square(5, 2), WHITE));
  CHECK(!white_pawn_board.is_attacked(make_square(4, 2), WHITE));

  Board black_pawn_board;
  CHECK(black_pawn_board.set_fen("4k3/4p3/8/8/8/8/8/4K3 w - - 0 1"));
  CHECK(black_pawn_board.is_attacked(make_square(3, 5), BLACK));
  CHECK(black_pawn_board.is_attacked(make_square(5, 5), BLACK));
  CHECK(!black_pawn_board.is_attacked(make_square(4, 5), BLACK));

  Board king_board;
  CHECK(king_board.set_fen("4k3/8/8/8/8/8/8/4K3 w - - 0 1"));
  CHECK(king_board.is_attacked(make_square(3, 0), WHITE));
  CHECK(king_board.is_attacked(make_square(4, 1), WHITE));
  CHECK(king_board.is_attacked(make_square(3, 1), WHITE));
  CHECK(king_board.is_attacked(make_square(5, 1), WHITE));
  CHECK(!king_board.is_attacked(make_square(2, 0), WHITE));
}

TEST(legal_move_filtering_pins_and_checks) {
  using namespace nesolagus;

  // Knight on e2 is pinned against the king on e1 by the rook on e4.
  Board pinned;
  CHECK(pinned.set_fen("4k3/8/8/8/4r3/8/4N3/4K3 w - - 0 1"));
  {
    MoveList legal;
    generate_legal_moves(pinned, legal);
    for (const Move& m : legal) {
      CHECK(m.from() != make_square(4, 1));
    }
    CHECK_EQ(legal.count, 4);
  }

  // King in check must leave check; moving to e2 stays on the rook's file.
  Board checked;
  CHECK(checked.set_fen("4k3/8/8/8/4r3/8/8/4K3 w - - 0 1"));
  CHECK(checked.in_check(WHITE));
  CHECK(!has_legal_move(checked, "e1e2"));
  CHECK(has_legal_move(checked, "e1d1"));
  CHECK(has_legal_move(checked, "e1f1"));
  CHECK(has_legal_move(checked, "e1d2"));
  CHECK(has_legal_move(checked, "e1f2"));
  CHECK_EQ(legal_move_count(checked), 4);

  // Start position sanity.
  Board start;
  CHECK(!start.in_check(WHITE));
  CHECK_EQ(legal_move_count(start), 20);
  CHECK(has_legal_move(start, "e2e4"));
  CHECK(has_legal_move(start, "g1f3"));
  CHECK(!has_legal_move(start, "e2e5"));
}

TEST(en_passant_mechanics) {
  using namespace nesolagus;

  Board board;
  CHECK(board.set_fen(
      "rnbqkbnr/ppp1p1pp/8/3pP3/8/8/PPPP1PPP/RNBQKBNR w KQkq d6 0 3"));
  CHECK(has_legal_move(board, "e5d6"));

  Move ep_move;
  CHECK(parse_uci_move(board, "e5d6", ep_move));
  CHECK(ep_move.flag() == Move::EN_PASSANT);

  const std::string before_fen = board.fen();
  const uint64_t before_key = board.key();
  const int before_black_pawns = board.piece_count(B_PAWN);

  board.make_move(ep_move);
  CHECK(board.piece_at(make_square(3, 5)) == W_PAWN);
  CHECK(board.piece_at(make_square(3, 4)) == NO_PIECE);
  CHECK(board.piece_at(make_square(4, 4)) == NO_PIECE);
  CHECK_EQ(board.piece_count(B_PAWN), before_black_pawns - 1);
  CHECK_EQ(board.halfmove_clock(), 0);
  CHECK_EQ(board.ep_square(), SQ_NONE);
  CHECK(board.is_consistent());
  CHECK_EQ(board.key(), board.compute_hash());

  board.unmake_move(ep_move);
  CHECK_EQ(board.fen(), before_fen);
  CHECK_EQ(board.key(), before_key);
  CHECK(board.is_consistent());

  // En passant would expose the white king along the fifth rank, so the
  // pseudo-legal move must be filtered out by legality checking.
  Board pinned_ep;
  CHECK(pinned_ep.set_fen("8/8/8/K2pP2r/8/8/8/7k w - d6 0 1"));
  CHECK(has_pseudo_move(pinned_ep, "e5d6"));
  CHECK(!has_legal_move(pinned_ep, "e5d6"));
}

TEST(castling_mechanics) {
  using namespace nesolagus;

  Board board;
  CHECK(board.set_fen("r3k2r/8/8/8/8/8/8/R3K2R w KQkq - 0 1"));
  CHECK(has_legal_move(board, "e1g1"));
  CHECK(has_legal_move(board, "e1c1"));

  Move castle;
  CHECK(parse_uci_move(board, "e1g1", castle));
  CHECK(castle.flag() == Move::CASTLING);
  CHECK_EQ(move_to_uci(castle), std::string("e1g1"));

  const std::string before_fen = board.fen();
  const uint64_t before_key = board.key();
  board.make_move(castle);
  CHECK(board.piece_at(SQ_G1) == W_KING);
  CHECK(board.piece_at(SQ_F1) == W_ROOK);
  CHECK(board.piece_at(SQ_E1) == NO_PIECE);
  CHECK(board.piece_at(SQ_H1) == NO_PIECE);
  CHECK_EQ(board.king_square(WHITE), SQ_G1);
  CHECK_EQ(static_cast<int>(board.castling_rights()),
           static_cast<int>(Board::BLACK_OO | Board::BLACK_OOO));
  CHECK_EQ(board.halfmove_clock(), 1);
  CHECK_EQ(board.fullmove_number(), 1);
  CHECK(board.is_consistent());
  CHECK_EQ(board.key(), board.compute_hash());
  board.unmake_move(castle);
  CHECK_EQ(board.fen(), before_fen);
  CHECK_EQ(board.key(), before_key);
  CHECK_EQ(board.king_square(WHITE), SQ_E1);
  CHECK(board.is_consistent());

  Move queenside;
  CHECK(parse_uci_move(board, "e1c1", queenside));
  board.make_move(queenside);
  CHECK(board.piece_at(SQ_C1) == W_KING);
  CHECK(board.piece_at(SQ_D1) == W_ROOK);
  CHECK(board.piece_at(SQ_A1) == NO_PIECE);
  CHECK(board.piece_at(SQ_B1) == NO_PIECE);
  CHECK(board.is_consistent());
  board.unmake_move(queenside);
  CHECK_EQ(board.fen(), before_fen);

  // Passing through an attacked square disallows kingside castling.
  Board through_check;
  CHECK(through_check.set_fen("r4rk1/8/8/8/8/8/8/R3K2R w KQ - 0 1"));
  CHECK(!has_legal_move(through_check, "e1g1"));
  CHECK(has_legal_move(through_check, "e1c1"));

  // Castling is not allowed while in check.
  Board in_check;
  CHECK(in_check.set_fen("4k3/8/8/8/8/8/4r3/R3K2R w KQ - 0 1"));
  CHECK(in_check.in_check(WHITE));
  CHECK(!has_legal_move(in_check, "e1g1"));
  CHECK(!has_legal_move(in_check, "e1c1"));
}

TEST(castling_rights_updates) {
  using namespace nesolagus;

  // Capturing a rook on a8 and moving the a1 rook removes both queenside rights.
  Board board;
  CHECK(board.set_fen("r3k2r/8/8/8/8/8/8/R3K2R w KQkq - 0 1"));
  const std::string before = board.fen();
  const uint64_t key_before = board.key();

  play_uci(board, "a1a8");
  CHECK_EQ(static_cast<int>(board.castling_rights()),
           static_cast<int>(Board::WHITE_OO | Board::BLACK_OO));
  CHECK(board.is_consistent());
  CHECK_EQ(board.key(), board.compute_hash());
  board.unmake_move(Move::create(SQ_A1, SQ_A8));
  CHECK_EQ(board.fen(), before);
  CHECK_EQ(board.key(), key_before);

  // Moving a rook from h1 removes only white kingside castling.
  Board rook_move;
  CHECK(rook_move.set_fen("r3k2r/8/8/8/8/8/8/R3K2R w KQkq - 0 1"));
  play_uci(rook_move, "h1h2");
  CHECK_EQ(static_cast<int>(rook_move.castling_rights()),
           static_cast<int>(Board::WHITE_OOO | Board::BLACK_OO | Board::BLACK_OOO));

  // Moving the king removes both white rights.
  Board king_move;
  CHECK(king_move.set_fen("r3k2r/8/8/8/8/8/8/R3K2R w KQkq - 0 1"));
  play_uci(king_move, "e1e2");
  CHECK_EQ(static_cast<int>(king_move.castling_rights()),
           static_cast<int>(Board::BLACK_OO | Board::BLACK_OOO));
}

TEST(promotions) {
  using namespace nesolagus;

  Board board;
  CHECK(board.set_fen("4k3/P7/8/8/8/8/8/4K3 w - - 0 1"));
  for (const char* move : {"a7a8q", "a7a8r", "a7a8b", "a7a8n"}) {
    CHECK(has_legal_move(board, move));
  }

  Move underpromotion;
  CHECK(parse_uci_move(board, "a7a8n", underpromotion));
  CHECK(underpromotion.flag() == Move::PROMOTION);
  CHECK(underpromotion.promotion() == KNIGHT);
  CHECK_EQ(move_to_uci(underpromotion), std::string("a7a8n"));

  const std::string before_fen = board.fen();
  const uint64_t before_key = board.key();
  board.make_move(underpromotion);
  CHECK(board.piece_at(make_square(0, 7)) == W_KNIGHT);
  CHECK_EQ(board.piece_count(W_KNIGHT), 1);
  CHECK_EQ(board.piece_count(W_PAWN), 0);
  CHECK_EQ(board.fen(), std::string("N3k3/8/8/8/8/8/8/4K3 b - - 0 1"));
  CHECK(board.is_consistent());
  CHECK_EQ(board.key(), board.compute_hash());
  board.unmake_move(underpromotion);
  CHECK_EQ(board.fen(), before_fen);
  CHECK_EQ(board.key(), before_key);
  CHECK_EQ(board.piece_count(W_PAWN), 1);
  CHECK_EQ(board.piece_count(W_KNIGHT), 0);

  // Capture promotions.
  Board capture;
  CHECK(capture.set_fen("1n2k3/P7/8/8/8/8/8/4K3 w - - 0 1"));
  for (const char* move : {"a7b8q", "a7b8r", "a7b8b", "a7b8n"}) {
    CHECK(has_legal_move(capture, move));
  }
  Move capture_promo;
  CHECK(parse_uci_move(capture, "a7b8n", capture_promo));
  const std::string capture_before = capture.fen();
  capture.make_move(capture_promo);
  CHECK(capture.piece_at(make_square(1, 7)) == W_KNIGHT);
  CHECK_EQ(capture.piece_count(W_KNIGHT), 1);
  CHECK_EQ(capture.piece_count(B_KNIGHT), 0);
  CHECK_EQ(capture.piece_count(W_PAWN), 0);
  CHECK(capture.is_consistent());
  CHECK_EQ(capture.key(), capture.compute_hash());
  capture.unmake_move(capture_promo);
  CHECK_EQ(capture.fen(), capture_before);
  CHECK_EQ(capture.piece_count(B_KNIGHT), 1);
}

TEST(uci_move_parsing) {
  using namespace nesolagus;

  Board start;
  Move move;
  CHECK(parse_uci_move(start, "e2e4", move));
  CHECK_EQ(move_to_uci(move), std::string("e2e4"));
  CHECK(move.flag() == Move::NORMAL);

  CHECK(parse_uci_move(start, "E2E4", move));
  CHECK_EQ(move_to_uci(move), std::string("e2e4"));
  CHECK(parse_uci_move(start, "  g1f3  ", move));
  CHECK_EQ(move_to_uci(move), std::string("g1f3"));

  CHECK(!parse_uci_move(start, "e2e5", move));
  CHECK(!parse_uci_move(start, "e2e4q", move));
  CHECK(!parse_uci_move(start, "e2e2", move));
  CHECK(!parse_uci_move(start, "e2", move));
  CHECK(!parse_uci_move(start, "e2e4x", move));
  CHECK(!parse_uci_move(start, "zzzz", move));
  CHECK(!parse_uci_move(start, "", move));
  CHECK(!parse_uci_move(start, "e7e5", move));

  play_uci(start, "e2e4");
  CHECK(parse_uci_move(start, "e7e5", move));
  CHECK_EQ(move_to_uci(move), std::string("e7e5"));
  CHECK(parse_uci_move(start, "E7E5", move));
}

TEST(threefold_repetition_and_fifty_move_rule) {
  using namespace nesolagus;

  // 1.Nf3 Nf6 2.Ng1 Ng8 repeated twice returns to the start position 3 times.
  Board board;
  CHECK_EQ(board.repetition_count(), 1);
  CHECK(!board.has_repetition());
  const auto check_repetition = [](const Board& b) {
    CHECK_EQ(b.has_repetition(), b.repetition_count() >= 2);
  };
  const uint64_t start_key = board.key();
  for (int cycle = 0; cycle < 2; ++cycle) {
    play_uci(board, "g1f3");
    check_repetition(board);
    CHECK(board.is_consistent());
    play_uci(board, "g8f6");
    check_repetition(board);
    play_uci(board, "f3g1");
    check_repetition(board);
    play_uci(board, "f6g8");
    check_repetition(board);
    CHECK(board.is_consistent());
    CHECK_EQ(board.key(), start_key);
    CHECK_EQ(board.repetition_count(), cycle + 2);
    CHECK(board.has_repetition());
    CHECK(board.is_consistent());
  }
  CHECK_EQ(board.repetition_count(), 3);
  CHECK(board.is_draw_by_repetition());
  CHECK(board.is_draw());
  CHECK_EQ(board.halfmove_clock(), 8);

  // Halfmove clock reaching 100 plies is a fifty-move draw. A rook is kept on
  // the board so the position is not also a draw by insufficient material.
  Board fifty;
  CHECK(fifty.set_fen("4k3/8/8/8/8/8/8/4K2R w - - 99 60"));
  CHECK(!fifty.is_fifty_move_draw());
  CHECK(!fifty.is_draw());
  Move king_move;
  CHECK(parse_uci_move(fifty, "e1e2", king_move));
  fifty.make_move(king_move);
  CHECK_EQ(fifty.halfmove_clock(), 100);
  CHECK(fifty.is_fifty_move_draw());
  CHECK(fifty.is_draw());
  fifty.unmake_move(king_move);
  CHECK_EQ(fifty.halfmove_clock(), 99);
  CHECK(!fifty.is_fifty_move_draw());

  // A pawn move resets the halfmove clock.
  Board pawn_reset;
  CHECK(pawn_reset.set_fen("4k3/8/8/8/8/8/4P3/4K3 w - - 99 60"));
  Move pawn_move;
  CHECK(parse_uci_move(pawn_reset, "e2e4", pawn_move));
  pawn_reset.make_move(pawn_move);
  CHECK_EQ(pawn_reset.halfmove_clock(), 0);
  CHECK(!pawn_reset.is_fifty_move_draw());
}

TEST(repetition_ignores_uncapturable_en_passant) {
  using namespace nesolagus;

  Board board;
  const char* moves[] = {
      "g1f3", "g8f6", "e2e4", "f6g8", "f3g1", "g8f6",
      "g1f3", "f6g8", "f3g1", "g8f6", "g1f3",
  };
  for (const char* move : moves) play_uci(board, move);
  CHECK_EQ(board.repetition_count(), 3);
  CHECK(board.is_draw_by_repetition());
  CHECK(board.is_draw());

  // The en passant target stays in the FEN, but does not change the key when
  // no opposing pawn can capture on it.
  Board after_e4;
  CHECK(after_e4.set_fen(
      "rnbqkbnr/pppppppp/8/8/4P3/8/PPPP1PPP/RNBQKBNR b KQkq e3 0 1"));
  CHECK(after_e4.ep_square() == make_square(4, 2));
  Board no_ep;
  CHECK(no_ep.set_fen(
      "rnbqkbnr/pppppppp/8/8/4P3/8/PPPP1PPP/RNBQKBNR b KQkq - 0 1"));
  CHECK_EQ(after_e4.key(), no_ep.key());

  // An en passant capture that would expose the king is illegal, so it also
  // must not change the key.
  Board pinned;
  CHECK(pinned.set_fen("8/8/8/K2pP2r/8/8/8/7k w - d6 0 1"));
  Board pinned_no_ep;
  CHECK(pinned_no_ep.set_fen("8/8/8/K2pP2r/8/8/8/7k w - - 0 1"));
  CHECK_EQ(pinned.key(), pinned_no_ep.key());
  CHECK(pinned.is_consistent());
}

TEST(pseudo_legal_generation_modes) {
  using namespace nesolagus;

  const char* fens[] = {
      Board::kStartFen,
      test::kKiwipeteFen,
      "r3k2r/8/8/8/8/8/8/R3K2R w KQkq - 0 1",
      "rnbqkbnr/ppp1p1pp/8/3pP3/8/8/PPPP1PPP/RNBQKBNR w KQkq d6 0 3",
      "4k3/P7/8/8/8/8/8/4K3 w - - 0 1",
      "1n2k3/P7/8/8/8/8/8/4K3 w - - 0 1",
  };
  for (const char* fen : fens) {
    Board board;
    CHECK(board.set_fen(fen));
    MoveList all;
    MoveList captures;
    MoveList quiets;
    generate_pseudo_legal(board, all, GenType::All);
    generate_pseudo_legal(board, captures, GenType::Captures);
    generate_pseudo_legal(board, quiets, GenType::Quiets);

    std::vector<uint16_t> all_keys = move_keys(all);
    std::vector<uint16_t> split_keys = move_keys(captures);
    const std::vector<uint16_t> quiet_keys = move_keys(quiets);
    split_keys.insert(split_keys.end(), quiet_keys.begin(), quiet_keys.end());
    std::sort(all_keys.begin(), all_keys.end());
    std::sort(split_keys.begin(), split_keys.end());
    CHECK_EQ(all_keys.size(), split_keys.size());
    CHECK(all_keys == split_keys);
  }

  Board start;
  MoveList captures;
  MoveList quiets;
  generate_pseudo_legal(start, captures, GenType::Captures);
  generate_pseudo_legal(start, quiets, GenType::Quiets);
  CHECK_EQ(captures.count, 0);
  CHECK(has_move_in(quiets, "e2e4"));

  Board castle;
  CHECK(castle.set_fen("r3k2r/8/8/8/8/8/8/R3K2R w KQkq - 0 1"));
  generate_pseudo_legal(castle, captures, GenType::Captures);
  generate_pseudo_legal(castle, quiets, GenType::Quiets);
  CHECK(has_move_in(quiets, "e1g1"));
  CHECK(has_move_in(quiets, "e1c1"));
  CHECK(!has_move_in(captures, "e1g1"));
  CHECK(!has_move_in(captures, "e1c1"));

  Board ep;
  CHECK(ep.set_fen(
      "rnbqkbnr/ppp1p1pp/8/3pP3/8/8/PPPP1PPP/RNBQKBNR w KQkq d6 0 3"));
  generate_pseudo_legal(ep, captures, GenType::Captures);
  generate_pseudo_legal(ep, quiets, GenType::Quiets);
  CHECK(has_move_in(captures, "e5d6"));
  CHECK(!has_move_in(quiets, "e5d6"));

  Board promo;
  CHECK(promo.set_fen("4k3/P7/8/8/8/8/8/4K3 w - - 0 1"));
  generate_pseudo_legal(promo, captures, GenType::Captures);
  generate_pseudo_legal(promo, quiets, GenType::Quiets);
  for (const char* move : {"a7a8q", "a7a8r", "a7a8b", "a7a8n"}) {
    CHECK(has_move_in(captures, move));
    CHECK(!has_move_in(quiets, move));
  }

  Board capture_promo;
  CHECK(capture_promo.set_fen("1n2k3/P7/8/8/8/8/8/4K3 w - - 0 1"));
  generate_pseudo_legal(capture_promo, captures, GenType::Captures);
  generate_pseudo_legal(capture_promo, quiets, GenType::Quiets);
  for (const char* move : {"a7b8q", "a7b8r", "a7b8b", "a7b8n"}) {
    CHECK(has_move_in(captures, move));
    CHECK(!has_move_in(quiets, move));
  }
}

TEST(insufficient_material) {
  using namespace nesolagus;

  struct Case {
    const char* fen;
    bool insufficient;
  };
  const Case cases[] = {
      {"4k3/8/8/8/8/8/8/4K3 w - - 0 1", true},                 // K vs K
      {"4k3/8/8/8/8/8/8/N3K3 w - - 0 1", true},                 // K+N vs K
      {"4k3/8/8/8/8/8/8/2B1K3 w - - 0 1", true},                // K+B vs K
      {"4k3/8/8/8/8/8/8/3B1B1K w - - 0 1", true},               // two same-colour bishops
      {"4k3/8/8/8/8/8/8/2B1KB2 w - - 0 1", false},              // opposite-colour bishops
      {"4kb2/8/8/8/8/8/8/2B1K3 w - - 0 1", true},               // same-color bishops
      {"4k1b1/8/8/8/8/8/8/2B1K3 w - - 0 1", false},             // opposite bishops
      {"4k1n1/8/8/8/8/8/8/N3K3 w - - 0 1", false},              // K+N vs K+N
      {"4k3/8/8/8/8/8/8/Q3K3 w - - 0 1", false},                // queen
      {"4k3/8/8/8/8/8/4P3/4K3 w - - 0 1", false},               // pawn
      {"4k3/8/8/8/8/8/8/NN2K3 w - - 0 1", false},               // two knights
      {"4k3/8/8/8/8/8/8/R3K3 w - - 0 1", false},                // rook
  };
  for (const Case& c : cases) {
    Board board;
    CHECK(board.set_fen(c.fen));
    CHECK_EQ(board.is_insufficient_material(), c.insufficient);
    CHECK_EQ(board.is_draw(), c.insufficient);
  }
}

TEST(checkmate_and_stalemate_positions) {
  using namespace nesolagus;

  Board stalemate;
  CHECK(stalemate.set_fen("7k/5Q2/6K1/8/8/8/8/8 b - - 0 1"));
  CHECK(!stalemate.in_check(BLACK));
  CHECK_EQ(legal_move_count(stalemate), 0);
  CHECK(!has_any_legal_move(stalemate));

  Board checkmate;
  CHECK(checkmate.set_fen("7k/6Q1/6K1/8/8/8/8/8 b - - 0 1"));
  CHECK(checkmate.in_check(BLACK));
  CHECK_EQ(legal_move_count(checkmate), 0);
  CHECK(!has_any_legal_move(checkmate));

  // Not in check, but all king moves are covered: also stalemate.
  Board king_stalemate;
  CHECK(king_stalemate.set_fen("7k/8/6QK/8/8/8/8/8 b - - 0 1"));
  CHECK(!king_stalemate.in_check(BLACK));
  CHECK_EQ(legal_move_count(king_stalemate), 0);
  CHECK(!has_any_legal_move(king_stalemate));

  Board start;
  start.set_startpos();
  CHECK(has_any_legal_move(start));
}

TEST(random_playouts_make_unmake_and_hash) {
  using namespace nesolagus;

  const char* fens[] = {
      Board::kStartFen,
      test::kKiwipeteFen,
      test::kPosition3Fen,
      test::kPosition4Fen,
      test::kPosition4MirrorFen,
      test::kPosition5Fen,
      test::kPosition6Fen,
      "r3k2r/8/8/8/8/8/8/R3K2R w KQkq - 0 1",
      "rnbqkbnr/ppp1p1pp/8/3pP3/8/8/PPPP1PPP/RNBQKBNR w KQkq d6 0 3",
      "8/8/8/K2pP2r/8/8/8/7k w - d6 0 1",
      "4k3/P7/8/8/8/8/8/4K3 w - - 0 1",
      "1n2k3/P7/8/8/8/8/8/4K3 w - - 0 1",
      "4k3/8/8/8/8/8/8/4K2R w K - 0 1",
      "8/2p5/3p4/KP5r/1R3p1k/8/4P1P1/8 w - - 0 1",
  };

  struct Step {
    Move move;
    std::string fen_before;
    uint64_t key_before;
  };

  std::mt19937 rng(0xC0FFEEu);
  constexpr int kGames = 70;
  const int fen_count = static_cast<int>(sizeof(fens) / sizeof(fens[0]));

  for (int game = 0; game < kGames; ++game) {
    Board board;
    CHECK(board.set_fen(fens[game % fen_count]));
    const std::string initial_fen = board.fen();
    const uint64_t initial_key = board.key();
    CHECK(board.is_consistent());

    std::vector<Step> steps;
    const int max_plies = 18 + (game % 47);
    for (int ply = 0; ply < max_plies; ++ply) {
      MoveList legal;
      generate_legal_moves(board, legal);
      if (legal.empty()) break;
      const Move move = legal.moves[rng() % static_cast<uint32_t>(legal.count)];

      steps.push_back({move, board.fen(), board.key()});
      board.make_move(move);

      CHECK(board.is_consistent());
      CHECK_EQ(board.key(), board.compute_hash());
      CHECK_EQ(board.ply(), static_cast<int>(steps.size()));
    }

    while (!steps.empty()) {
      const Step step = steps.back();
      steps.pop_back();
      board.unmake_move(step.move);
      CHECK_EQ(board.fen(), step.fen_before);
      CHECK_EQ(board.key(), step.key_before);
      CHECK(board.is_consistent());
    }
    CHECK_EQ(board.fen(), initial_fen);
    CHECK_EQ(board.key(), initial_key);
    CHECK_EQ(board.ply(), 0);
  }
}

TEST(zobrist_sensitivity) {
  using namespace nesolagus;

  Board a;
  Board b;
  CHECK_EQ(a.key(), b.key());

  play_uci(b, "e2e4");
  CHECK(a.key() != b.key());
  CHECK_EQ(b.key(), b.compute_hash());

  Board c;
  play_uci(c, "e2e4");
  CHECK_EQ(b.key(), c.key());

  // Side to move affects the hash even with identical piece placement.
  Board white_side;
  Board black_side;
  CHECK(white_side.set_fen("4k3/8/8/8/8/8/8/4K3 w - - 0 1"));
  CHECK(black_side.set_fen("4k3/8/8/8/8/8/8/4K3 b - - 0 1"));
  CHECK(white_side.key() != black_side.key());

  // Castling rights and en passant square affect the hash.
  Board rights_a;
  Board rights_b;
  CHECK(rights_a.set_fen("r3k2r/8/8/8/8/8/8/R3K2R w KQkq - 0 1"));
  CHECK(rights_b.set_fen("r3k2r/8/8/8/8/8/8/R3K2R w KQ - 0 1"));
  CHECK(rights_a.key() != rights_b.key());

  Board ep_a;
  Board ep_b;
  CHECK(ep_a.set_fen("4k3/8/8/3pP3/8/8/8/4K3 w - d6 0 1"));
  CHECK(ep_b.set_fen("4k3/8/8/3pP3/8/8/8/4K3 w - - 0 1"));
  CHECK(ep_a.key() != ep_b.key());
}
