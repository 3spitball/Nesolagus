#include "book.hpp"

#include <algorithm>
#include <cctype>
#include <limits>
#include <sstream>
#include <utility>

#include "book_data.hpp"
#include "movegen.hpp"
#include "select.hpp"

namespace nesolagus {
namespace {

constexpr int kMinLineWeight = 1;
constexpr int kMaxLineWeight = 50;
constexpr int kMaxBookPlies = 64;

bool parse_weight(const std::string& text, int& weight) {
  if (text.empty()) return false;
  long long value = 0;
  for (char c : text) {
    if (c < '0' || c > '9') return false;
    value = value * 10 + (c - '0');
    if (value > kMaxLineWeight) return false;
  }
  if (value < kMinLineWeight || value > kMaxLineWeight) return false;
  weight = static_cast<int>(value);
  return true;
}

std::string trimmed(const std::string& text) {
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

std::vector<std::string> split_words(const std::string& text) {
  std::vector<std::string> words;
  std::istringstream is(text);
  std::string word;
  while (is >> word) words.push_back(word);
  return words;
}

void add_weight(std::unordered_map<uint64_t, std::vector<BookMove>>& positions,
                uint64_t key, Move move, int weight) {
  std::vector<BookMove>& moves = positions[key];
  for (BookMove& entry : moves) {
    if (entry.move == move) {
      entry.weight += weight;
      return;
    }
  }
  BookMove entry;
  entry.move = move;
  entry.weight = weight;
  moves.push_back(entry);
}

}  // namespace

Book::Book() { load_text(embedded_text()); }

Book::Book(const std::string& text) { load_text(text); }

bool Book::load_text(const std::string& text, std::string* error) {
  std::unordered_map<uint64_t, std::vector<BookMove>> parsed;
  BookStats stats;
  std::istringstream lines(text);
  std::string raw_line;
  int line_number = 0;
  const auto fail = [&](const std::string& message) {
    if (error != nullptr) {
      *error = "line " + std::to_string(line_number) + ": " + message;
    }
    return false;
  };

  while (std::getline(lines, raw_line)) {
    ++line_number;
    if (!raw_line.empty() && raw_line.back() == '\r') raw_line.pop_back();
    const std::string line = trimmed(raw_line);
    if (line.empty() || line[0] == '#') continue;

    const std::size_t bar = line.find('|');
    if (bar == std::string::npos) return fail("missing '|' weight separator");
    if (line.find('|', bar + 1) != std::string::npos) {
      return fail("multiple '|' separators");
    }

    const std::string moves_text = trimmed(line.substr(0, bar));
    const std::string weight_text = trimmed(line.substr(bar + 1));
    int weight = 0;
    if (!parse_weight(weight_text, weight)) {
      return fail("weight must be an integer in 1..50");
    }
    const std::vector<std::string> moves = split_words(moves_text);
    if (moves.empty()) return fail("line has no moves");
    if (moves.size() > static_cast<std::size_t>(kMaxBookPlies)) {
      return fail("line exceeds 64 plies");
    }

    Board board;
    board.set_startpos();
    for (const std::string& token : moves) {
      Move move;
      if (!parse_uci_move(board, token, move) || move.is_none()) {
        return fail("illegal or malformed move '" + token + "'");
      }
      add_weight(parsed, board.key(), move, weight);
      board.make_move(move);
    }

    ++stats.lines;
    const int plies = static_cast<int>(moves.size());
    if (stats.min_plies == 0 || plies < stats.min_plies) {
      stats.min_plies = plies;
    }
    stats.max_plies = std::max(stats.max_plies, plies);
  }

  stats.positions = static_cast<int>(parsed.size());
  positions_.swap(parsed);
  stats_ = stats;
  return true;
}

const std::vector<BookMove>* Book::find(const Board& board) const {
  const auto it = positions_.find(board.key());
  return it == positions_.end() ? nullptr : &it->second;
}

Move Book::choose_move(const Board& board, Rng& rng) const {
  const std::vector<BookMove>* entries = find(board);
  if (entries == nullptr || entries->empty()) return Move::none();

  // load_text() validated every stored move as legal from its keyed position
  // and positions_ is immutable afterwards, so no revalidation is needed.
  long long total_weight = 0;
  for (const BookMove& entry : *entries) total_weight += entry.weight;
  if (total_weight <= 0) return Move::none();

  const double pick = rng.uniform01() * static_cast<double>(total_weight);
  long long cumulative = 0;
  for (const BookMove& entry : *entries) {
    cumulative += entry.weight;
    if (pick < static_cast<double>(cumulative)) return entry.move;
  }
  return entries->back().move;
}

const char* Book::embedded_text() { return kBookText; }

}  // namespace nesolagus
