#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <vector>

#include "board.hpp"
#include "book.hpp"
#include "movegen.hpp"
#include "select.hpp"
#include "test_framework.hpp"

namespace {

using namespace nesolagus;

struct RawLine {
  std::vector<std::string> moves;
  int weight = 0;
};

std::string trim_copy(const std::string& text) {
  std::size_t begin = 0;
  std::size_t end = text.size();
  while (begin < end && std::isspace(static_cast<unsigned char>(text[begin]))) {
    ++begin;
  }
  while (end > begin &&
         std::isspace(static_cast<unsigned char>(text[end - 1]))) {
    --end;
  }
  return text.substr(begin, end - begin);
}

std::vector<std::string> words_of(const std::string& text) {
  std::vector<std::string> words;
  std::istringstream is(text);
  std::string word;
  while (is >> word) words.push_back(word);
  return words;
}

// Minimal independent parser for validating the embedded book data.
std::vector<RawLine> parse_raw_book() {
  std::vector<RawLine> lines;
  std::istringstream is(Book::embedded_text());
  std::string raw;
  while (std::getline(is, raw)) {
    if (!raw.empty() && raw.back() == '\r') raw.pop_back();
    const std::string line = trim_copy(raw);
    if (line.empty() || line[0] == '#') continue;
    const std::size_t bar = line.find('|');
    CHECK(bar != std::string::npos);
    CHECK(line.find('|', bar + 1) == std::string::npos);
    RawLine parsed;
    parsed.moves = words_of(line.substr(0, bar));
    const std::string weight_text = trim_copy(line.substr(bar + 1));
    CHECK(!weight_text.empty());
    int weight = 0;
    for (char c : weight_text) {
      CHECK(c >= '0' && c <= '9');
      weight = weight * 10 + (c - '0');
    }
    parsed.weight = weight;
    lines.push_back(parsed);
  }
  return lines;
}

Board board_after(const std::vector<std::string>& moves) {
  Board board;
  board.set_startpos();
  for (const std::string& token : moves) {
    Move move;
    const bool ok = parse_uci_move(board, token, move);
    CHECK(ok);
    board.make_move(move);
  }
  return board;
}

std::map<std::string, int> expected_replies(
    const std::vector<RawLine>& lines,
    const std::vector<std::string>& prefix) {
  std::map<std::string, int> result;
  for (const RawLine& line : lines) {
    if (line.moves.size() <= prefix.size()) continue;
    bool matches = true;
    for (std::size_t i = 0; i < prefix.size(); ++i) {
      if (line.moves[i] != prefix[i]) {
        matches = false;
        break;
      }
    }
    if (!matches) continue;
    result[line.moves[prefix.size()]] += line.weight;
  }
  return result;
}

std::map<std::string, int> book_replies(const Book& book, const Board& board) {
  std::map<std::string, int> result;
  const std::vector<BookMove>* entries = book.find(board);
  if (entries == nullptr) return result;
  for (const BookMove& entry : *entries) {
    result[move_to_uci(entry.move)] = entry.weight;
  }
  return result;
}

void check_replies_match(const Book& book, const std::vector<RawLine>& lines,
                         const std::vector<std::string>& prefix) {
  const Board board = board_after(prefix);
  const std::map<std::string, int> expected = expected_replies(lines, prefix);
  if (expected.empty()) {
    CHECK(book.find(board) == nullptr);
  } else {
    CHECK(book.find(board) != nullptr);
    CHECK(book_replies(book, board) == expected);
  }
}

bool is_legal_move(Board board, Move move) {
  MoveList legal;
  generate_legal_moves(board, legal);
  for (int i = 0; i < legal.count; ++i) {
    if (legal[i] == move) return true;
  }
  return false;
}

}  // namespace

TEST(embedded_book_is_valid_hand_curated_data) {
  const std::string text = Book::embedded_text();
  CHECK(!text.empty());
  Book book;
  CHECK(!book.empty());
  const BookStats& stats = book.stats();
  const std::vector<RawLine> lines = parse_raw_book();
  CHECK_EQ(stats.lines, static_cast<int>(lines.size()));
  CHECK(stats.lines >= 30 && stats.lines <= 80);
  CHECK(stats.min_plies >= 8);
  CHECK(stats.max_plies <= 10);
  CHECK(stats.min_plies <= stats.max_plies);
  CHECK(stats.positions > 250);

  int min_plies = 1000;
  int max_plies = 0;
  std::set<std::vector<std::string>> unique_lines;
  std::map<std::string, int> first_move_weights;
  int total_weight = 0;
  for (const RawLine& line : lines) {
    const int plies = static_cast<int>(line.moves.size());
    CHECK(plies >= 8 && plies <= 10);
    min_plies = std::min(min_plies, plies);
    max_plies = std::max(max_plies, plies);
    CHECK(line.weight >= 1 && line.weight <= 50);
    CHECK(unique_lines.insert(line.moves).second);  // no duplicate lines
    first_move_weights[line.moves[0]] += line.weight;
    total_weight += line.weight;

    Board board;
    board.set_startpos();
    for (const std::string& token : line.moves) {
      Move move;
      CHECK(parse_uci_move(board, token, move));
      board.make_move(move);
      CHECK(board.is_consistent());
    }
  }
  CHECK_EQ(stats.min_plies, min_plies);
  CHECK_EQ(stats.max_plies, max_plies);

  // No line may be a strict prefix of another line.
  for (std::size_t i = 0; i < lines.size(); ++i) {
    for (std::size_t j = 0; j < lines.size(); ++j) {
      if (i == j) continue;
      const std::vector<std::string>& a = lines[i].moves;
      const std::vector<std::string>& b = lines[j].moves;
      if (a.size() >= b.size()) continue;
      bool prefix = true;
      for (std::size_t k = 0; k < a.size(); ++k) {
        if (a[k] != b[k]) {
          prefix = false;
          break;
        }
      }
      CHECK(!prefix);
    }
  }

  // Varied first-move distribution: e4 largest, then d4, Nf3, c4, others.
  CHECK(first_move_weights.count("e2e4") == 1);
  CHECK(first_move_weights.count("d2d4") == 1);
  CHECK(first_move_weights.count("g1f3") == 1);
  CHECK(first_move_weights.count("c2c4") == 1);
  CHECK(first_move_weights["e2e4"] > first_move_weights["d2d4"]);
  CHECK(first_move_weights["d2d4"] > first_move_weights["g1f3"]);
  CHECK(first_move_weights["g1f3"] > first_move_weights["c2c4"]);
  const double e4_share =
      static_cast<double>(first_move_weights["e2e4"]) / total_weight;
  const double d4_share =
      static_cast<double>(first_move_weights["d2d4"]) / total_weight;
  CHECK(e4_share > 0.35 && e4_share < 0.55);
  CHECK(d4_share > 0.20 && d4_share < 0.35);
  CHECK(first_move_weights.size() >= 4);
}

TEST(book_accumulates_branches_transpositions_and_leaves) {
  Book book;
  const std::vector<RawLine> lines = parse_raw_book();
  Board start;
  start.set_startpos();

  check_replies_match(book, lines, {});
  check_replies_match(book, lines, {"e2e4"});
  check_replies_match(book, lines, {"d2d4"});
  check_replies_match(book, lines, {"e2e4", "e7e5", "g1f3", "b8c6"});
  check_replies_match(book, lines, {"e2e4", "e7e5", "g1f3", "b8c6", "f1c4"});
  check_replies_match(book, lines, {"e2e4", "c7c5"});
  check_replies_match(book, lines, {"d2d4", "g8f6", "c2c4", "e7e6"});

  const std::vector<BookMove>* root = book.find(start);
  CHECK(root != nullptr);
  CHECK_EQ(root->size(), std::size_t{8});
  for (const BookMove& entry : *root) {
    CHECK(entry.weight > 0);
    CHECK(is_legal_move(start, entry.move));
  }

  // Every terminal position is out of book (no strict prefixes, no leaves).
  for (const RawLine& line : lines) {
    Board leaf = board_after(line.moves);
    CHECK(book.find(leaf) == nullptr);
    Rng rng(1);
    CHECK(book.choose_move(leaf, rng).is_none());
  }
  Board unrelated;
  unrelated.set_fen("4k3/8/8/8/8/8/4P3/4K3 w - - 0 1");
  CHECK(book.find(unrelated) == nullptr);

  // Find a real transposition (same key via different move orders) and verify
  // that its stored replies aggregate every raw line that visits it.
  struct Visit {
    std::vector<std::string> moves;
    Board board;
  };
  std::map<uint64_t, std::vector<Visit>> prefixes;
  for (const RawLine& line : lines) {
    Board board = start;
    std::vector<std::string> prefix;
    for (std::size_t i = 0; i < line.moves.size(); ++i) {
      Move move;
      CHECK(parse_uci_move(board, line.moves[i], move));
      board.make_move(move);
      prefix.push_back(line.moves[i]);
      if (i + 1 < line.moves.size()) {
        Visit visit;
        visit.moves = prefix;
        visit.board = board;
        prefixes[board.key()].push_back(visit);
      }
    }
  }
  bool found_transposition = false;
  for (const auto& entry : prefixes) {
    const std::vector<Visit>& same = entry.second;
    const Visit* first = nullptr;
    for (const Visit& visit : same) {
      if (first == nullptr) {
        first = &visit;
      } else if (visit.moves != first->moves) {
        // Prefer a transposition with distinct move orders that both have
        // continuations; aggregate across all lines visiting the position.
        found_transposition = true;
        std::map<std::string, int> expected;
        for (const RawLine& line : lines) {
          Board board = start;
          for (std::size_t i = 0; i < line.moves.size(); ++i) {
            Move move;
            CHECK(parse_uci_move(board, line.moves[i], move));
            board.make_move(move);
            if (board.key() != first->board.key()) continue;
            if (i + 1 < line.moves.size()) {
              expected[line.moves[i + 1]] += line.weight;
            }
            break;
          }
        }
        CHECK(!expected.empty());
        CHECK(book_replies(book, first->board) == expected);
        CHECK(book_replies(book, visit.board) == expected);
        break;
      }
    }
    if (found_transposition) break;
  }
  CHECK(found_transposition);
}

TEST(book_weighted_choice_is_reproducible_and_weighted) {
  Book book;
  Board start;
  start.set_startpos();
  const std::vector<BookMove>* entries = book.find(start);
  CHECK(entries != nullptr);
  int total_weight = 0;
  for (const BookMove& entry : *entries) total_weight += entry.weight;
  CHECK(total_weight > 0);

  Rng rng(12345);
  std::map<std::string, int> counts;
  const int draws = 1000;
  for (int i = 0; i < draws; ++i) {
    const Move move = book.choose_move(start, rng);
    CHECK(!move.is_none());
    CHECK(is_legal_move(start, move));
    ++counts[move_to_uci(move)];
  }
  for (const BookMove& entry : *entries) {
    const std::string uci = move_to_uci(entry.move);
    const double expected =
        static_cast<double>(entry.weight) / total_weight;
    const double actual = static_cast<double>(counts[uci]) / draws;
    CHECK(std::fabs(actual - expected) < 0.07);
  }

  Rng a(777), b(777), c(778);
  bool differs = false;
  for (int i = 0; i < 40; ++i) {
    const Move ma = book.choose_move(start, a);
    const Move mb = book.choose_move(start, b);
    const Move mc = book.choose_move(start, c);
    CHECK(ma == mb);
    if (ma != mc) differs = true;
  }
  CHECK(differs);

  // After a book line prefix, choosing follows only the stored continuations.
  Board after_e4 = start;
  Move move;
  CHECK(parse_uci_move(after_e4, "e2e4", move));
  after_e4.make_move(move);
  const std::vector<BookMove>* replies = book.find(after_e4);
  CHECK(replies != nullptr);
  Rng r(99);
  for (int i = 0; i < 100; ++i) {
    const Move reply = book.choose_move(after_e4, r);
    bool listed = false;
    for (const BookMove& entry : *replies) {
      if (entry.move == reply) listed = true;
    }
    CHECK(listed);
    CHECK(is_legal_move(after_e4, reply));
  }
}

TEST(book_parser_handles_comments_and_rejects_malformed_text) {
  Book book;
  std::string error;
  CHECK(book.load_text("", &error));
  CHECK(book.empty());
  CHECK_EQ(book.stats().lines, 0);
  CHECK_EQ(book.stats().min_plies, 0);
  CHECK_EQ(book.stats().max_plies, 0);

  CHECK(book.load_text("# comment\n\n   # indented comment\r\n", &error));
  CHECK(book.empty());

  CHECK(book.load_text("# header\r\ne2e4 e7e5 | 5\r\ne2e4 c7c5 | 3\r\n",
                       &error));
  CHECK(book.stats().lines == 2);
  CHECK_EQ(book.stats().min_plies, 2);
  CHECK_EQ(book.stats().max_plies, 2);
  CHECK_EQ(book.stats().positions, 2);  // startpos and after e2e4

  Board start;
  start.set_startpos();
  CHECK(book_replies(book, start) ==
        (std::map<std::string, int>{{"e2e4", 8}}));
  Board after_e4 = start;
  Move move;
  CHECK(parse_uci_move(after_e4, "e2e4", move));
  after_e4.make_move(move);
  CHECK(book_replies(book, after_e4) ==
        (std::map<std::string, int>{{"e7e5", 5}, {"c7c5", 3}}));
  Board after_e5 = after_e4;
  CHECK(parse_uci_move(after_e5, "e7e5", move));
  after_e5.make_move(move);
  CHECK(book.find(after_e5) == nullptr);

  const BookStats before = book.stats();
  const std::string malformed[] = {
      "e2e4 e7e5 5\n",       // missing |
      "e2e4 e7e5 | \n",      // missing weight
      "e2e4 e7e5 | 0\n",     // weight too small
      "e2e4 e7e5 | 51\n",    // weight too large
      "e2e4 e7e5 | five\n",  // non-numeric weight
      "e2e4 e7e5 | 5 | 6\n", // two separators
      "e2e4 e7e5 e7e5 | 5\n",// illegal move
      "e2e5 | 5\n",          // illegal move
      "| 5\n",               // no moves
      "e2e4 e7e5 | -1\n",    // negative weight
  };
  for (const std::string& text : malformed) {
    error.clear();
    CHECK(!book.load_text(text, &error));
    CHECK(!error.empty());
    CHECK_EQ(book.stats().lines, before.lines);
    CHECK_EQ(book.stats().positions, before.positions);
    CHECK(book_replies(book, start) ==
          (std::map<std::string, int>{{"e2e4", 8}}));
  }

  CHECK(book.load_text("d2d4 | 4\n", &error));
  CHECK_EQ(book.stats().lines, 1);
  CHECK_EQ(book.stats().min_plies, 1);
  CHECK_EQ(book.stats().max_plies, 1);
  CHECK_EQ(book.stats().positions, 1);  // one-ply line: only startpos has a reply
  CHECK(book_replies(book, start) ==
        (std::map<std::string, int>{{"d2d4", 4}}));

  Rng rng(7);
  Move book_move;
  CHECK(parse_uci_move(start, "d2d4", book_move));
  CHECK(book.choose_move(start, rng) == book_move);
  CHECK(book.choose_move(after_e5, rng).is_none());

  Book constructed(std::string("e2e4 | 2\n"));
  CHECK_EQ(constructed.stats().lines, 1);
  CHECK_EQ(constructed.stats().positions, 1);
}
