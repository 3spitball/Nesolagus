#include <cstdint>
#include <sstream>

#include "board.hpp"
#include "movegen.hpp"
#include "perft_positions.hpp"
#include "test_framework.hpp"

namespace {
using namespace nesolagus;

struct PerftCase {
  const char* name;
  const char* fen;
  int depth;
  uint64_t nodes;
};

const PerftCase kPerftCases[] = {
    {"startpos depth 1", Board::kStartFen, 1, 20},
    {"startpos depth 2", Board::kStartFen, 2, 400},
    {"startpos depth 3", Board::kStartFen, 3, 8902},
    {"startpos depth 4", Board::kStartFen, 4, 197281},
    {"startpos depth 5", Board::kStartFen, 5, 4865609},

    {"kiwipete depth 1", test::kKiwipeteFen, 1, 48},
    {"kiwipete depth 2", test::kKiwipeteFen, 2, 2039},
    {"kiwipete depth 3", test::kKiwipeteFen, 3, 97862},
    {"kiwipete depth 4", test::kKiwipeteFen, 4, 4085603},

    {"position 3 depth 1", test::kPosition3Fen, 1, 14},
    {"position 3 depth 2", test::kPosition3Fen, 2, 191},
    {"position 3 depth 3", test::kPosition3Fen, 3, 2812},
    {"position 3 depth 4", test::kPosition3Fen, 4, 43238},
    {"position 3 depth 5", test::kPosition3Fen, 5, 674624},

    {"position 4 depth 1", test::kPosition4Fen, 1, 6},
    {"position 4 depth 2", test::kPosition4Fen, 2, 264},
    {"position 4 depth 3", test::kPosition4Fen, 3, 9467},
    {"position 4 depth 4", test::kPosition4Fen, 4, 422333},

    {"position 4 mirrored depth 1", test::kPosition4MirrorFen, 1, 6},
    {"position 4 mirrored depth 2", test::kPosition4MirrorFen, 2, 264},
    {"position 4 mirrored depth 3", test::kPosition4MirrorFen, 3, 9467},
    {"position 4 mirrored depth 4", test::kPosition4MirrorFen, 4, 422333},

    {"position 5 depth 1", test::kPosition5Fen, 1, 44},
    {"position 5 depth 2", test::kPosition5Fen, 2, 1486},
    {"position 5 depth 3", test::kPosition5Fen, 3, 62379},
    {"position 5 depth 4", test::kPosition5Fen, 4, 2103487},

    {"position 6 depth 1", test::kPosition6Fen, 1, 46},
    {"position 6 depth 2", test::kPosition6Fen, 2, 2079},
    {"position 6 depth 3", test::kPosition6Fen, 3, 89890},
    {"position 6 depth 4", test::kPosition6Fen, 4, 3894594},
};

}  // namespace

TEST(perft_suite) {
  using namespace nesolagus;
  for (const PerftCase& tc : kPerftCases) {
    Board board;
    CHECK(board.set_fen(tc.fen));
    const std::string before_fen = board.fen();
    const uint64_t before_key = board.key();

    const uint64_t got = perft(board, tc.depth);
    if (got != tc.nodes) {
      std::ostringstream os;
      os << tc.name << ": expected " << tc.nodes << ", got " << got;
      if (tc.depth > 1) {
        os << "\ndivide:";
        for (const auto& entry : perft_divide(board, tc.depth)) {
          os << "\n  " << entry.first << ": " << entry.second;
        }
      }
      throw test::Failure{os.str()};
    }

    CHECK_EQ(board.fen(), before_fen);
    CHECK_EQ(board.key(), before_key);
    CHECK_EQ(board.ply(), 0);
    CHECK(board.is_consistent());
  }
}
