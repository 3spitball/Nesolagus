// Development-only helper used by tools/differential.py and for manual
// debugging. Reads FEN strings (one per line) from stdin.
//   nesolagus_dump moves          -> sorted legal UCI moves (or ERROR)
//   nesolagus_dump perft <depth>  -> perft node count (or ERROR)

#include <algorithm>
#include <charconv>
#include <iostream>
#include <string>
#include <vector>

#include "board.hpp"
#include "movegen.hpp"

int main(int argc, char** argv) {
  using namespace nesolagus;
  std::ios::sync_with_stdio(false);

  if (argc < 2) {
    std::cerr << "usage: nesolagus_dump moves | perft <depth>\n";
    return 2;
  }
  const std::string mode = argv[1];

  if (mode == "moves") {
    std::string line;
    while (std::getline(std::cin, line)) {
      Board board;
      if (!board.set_fen(line)) {
        std::cout << "ERROR\n";
        std::cout.flush();
        continue;
      }
      MoveList legal;
      generate_legal_moves(board, legal);
      std::vector<std::string> moves;
      moves.reserve(static_cast<std::size_t>(legal.count));
      for (const Move& m : legal) moves.push_back(move_to_uci(m));
      std::sort(moves.begin(), moves.end());
      for (std::size_t i = 0; i < moves.size(); ++i) {
        if (i > 0) std::cout << ' ';
        std::cout << moves[i];
      }
      std::cout << '\n';
      std::cout.flush();
    }
    return 0;
  }

  if (mode == "perft") {
    if (argc != 3) {
      std::cerr << "usage: nesolagus_dump perft <depth>\n";
      return 2;
    }
    const std::string depth_text = argv[2];
    int depth = 0;
    const char* const begin = depth_text.data();
    const char* const end = begin + depth_text.size();
    const auto parsed = std::from_chars(begin, end, depth);
    if (parsed.ec != std::errc() || parsed.ptr != end || depth < 0 ||
        depth > 8) {
      std::cerr << "invalid depth\n";
      return 2;
    }
    std::string line;
    while (std::getline(std::cin, line)) {
      Board board;
      if (!board.set_fen(line)) {
        std::cout << "ERROR\n";
        std::cout.flush();
        continue;
      }
      std::cout << perft(board, depth) << '\n';
      std::cout.flush();
    }
    return 0;
  }

  std::cerr << "usage: nesolagus_dump moves | perft <depth>\n";
  return 2;
}
