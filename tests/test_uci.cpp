#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <mutex>
#include <set>
#include <sstream>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "movegen.hpp"
#include "test_framework.hpp"
#include "uci.hpp"
#include "version.hpp"

namespace {

using namespace nesolagus;

struct Session {
  std::istringstream in;
  std::ostringstream out;
  Uci uci;

  Session() : uci(in, out) {}

  std::string send(const std::string& line) {
    out.str("");
    out.clear();
    uci.handle_line(line);
    return out.str();
  }

  std::string output() const { return out.str(); }
};

std::string bestmove_from(const std::string& text) {
  std::istringstream iss(text);
  std::string line;
  std::string result;
  while (std::getline(iss, line)) {
    if (!line.empty() && line.back() == '\r') line.pop_back();
    if (line.rfind("bestmove ", 0) == 0) result = line.substr(9);
  }
  return result;
}

int count_line(const std::string& text, const std::string& wanted) {
  std::istringstream iss(text);
  std::string line;
  int count = 0;
  while (std::getline(iss, line)) {
    if (!line.empty() && line.back() == '\r') line.pop_back();
    if (line == wanted) ++count;
  }
  return count;
}

int count_bestmoves(const std::string& text) {
  std::istringstream iss(text);
  std::string line;
  int count = 0;
  while (std::getline(iss, line)) {
    if (line.rfind("bestmove ", 0) == 0) ++count;
  }
  return count;
}

bool search_has_legal_bestmove(Session& session, Board& board) {
  const std::string move_text = bestmove_from(session.output());
  if (move_text.empty() || move_text == "0000") return false;
  Move move;
  return parse_uci_move(board, move_text, move);
}

std::string find_line(const std::string& text, const std::string& prefix) {
  std::istringstream iss(text);
  std::string line;
  while (std::getline(iss, line)) {
    if (!line.empty() && line.back() == '\r') line.pop_back();
    if (line.rfind(prefix, 0) == 0) return line;
  }
  return "";
}

std::string field_after(const std::string& line, const std::string& key) {
  const std::string needle = key + "=";
  const std::size_t pos = line.find(needle);
  if (pos == std::string::npos) return "";
  const std::size_t begin = pos + needle.size();
  std::size_t end = begin;
  while (end < line.size() &&
         !std::isspace(static_cast<unsigned char>(line[end])) &&
         line[end] != ']') {
    ++end;
  }
  return line.substr(begin, end - begin);
}

bool is_startpos_book_move(const std::string& move) {
  return move == "e2e4" || move == "d2d4" || move == "g1f3" ||
         move == "c2c4" || move == "g2g3" || move == "b1c3" ||
         move == "b2b3" || move == "f2f4";
}

bool legal_bestmove_for(const std::string& output, Board board) {
  Move move;
  const std::string text = bestmove_from(output);
  return !text.empty() && text != "0000" &&
         parse_uci_move(board, text, move);
}

bool legal_bestmove_after(const std::string& output,
                          const std::vector<std::string>& moves) {
  Board board;
  board.set_startpos();
  for (const std::string& text : moves) {
    Move move;
    if (!parse_uci_move(board, text, move)) return false;
    board.make_move(move);
  }
  return legal_bestmove_for(output, board);
}

std::string run_go(Session& session, const std::string& go_line) {
  session.uci.handle_line(go_line);
  session.uci.wait_for_search();
  return session.output();
}

int max_info_depth(const std::string& text) {
  std::istringstream iss(text);
  std::string line;
  int best = 0;
  while (std::getline(iss, line)) {
    if (line.rfind("info depth ", 0) != 0) continue;
    std::istringstream fields(line);
    std::string info;
    std::string depth_word;
    int depth = 0;
    fields >> info >> depth_word >> depth;
    best = std::max(best, depth);
  }
  return best;
}

struct LoggedCandidate {
  std::string move;
  std::string flags;
  double probability = 0.0;
};

std::vector<LoggedCandidate> parse_candidates(const std::string& decision) {
  std::vector<LoggedCandidate> result;
  const std::string marker = "candidates=[";
  const std::size_t begin = decision.find(marker);
  if (begin == std::string::npos) return result;
  const std::size_t content_begin = begin + marker.size();
  const std::size_t end = decision.find(']', content_begin);
  if (end == std::string::npos) return result;
  const std::string body =
      decision.substr(content_begin, end - content_begin);
  std::size_t pos = 0;
  while (pos <= body.size()) {
    const std::size_t semi = body.find(';', pos);
    const std::string item = body.substr(
        pos, semi == std::string::npos ? std::string::npos : semi - pos);
    const std::size_t colon = item.find(':');
    if (colon != std::string::npos) {
      LoggedCandidate candidate;
      candidate.move = item.substr(0, colon);
      std::vector<std::string> fields;
      std::size_t field_start = colon + 1;
      while (field_start <= item.size()) {
        const std::size_t comma = item.find(',', field_start);
        fields.push_back(item.substr(
            field_start,
            comma == std::string::npos ? std::string::npos
                                       : comma - field_start));
        if (comma == std::string::npos) break;
        field_start = comma + 1;
      }
      if (fields.size() >= 7) {
        candidate.probability = std::stod(fields[5]);
        candidate.flags = fields[6];
      }
      result.push_back(candidate);
    }
    if (semi == std::string::npos) break;
    pos = semi + 1;
  }
  return result;
}

// Output buffer that blocks the worker inside a matching flush until released,
// making "go immediately after bestmove" and pipelined stop/go races
// deterministic.
class BlockingBestmoveBuf : public std::stringbuf {
 public:
  explicit BlockingBestmoveBuf(std::string needle = "bestmove ")
      : needle_(std::move(needle)) {}

  int sync() override {
    std::unique_lock<std::mutex> lock(mutex_);
    if (!released_ && str().find(needle_) != std::string::npos) {
      blocked_ = true;
      cv_.notify_all();
      cv_.wait(lock, [this] { return released_; });
    }
    return std::stringbuf::sync();
  }

  void wait_until_blocked() {
    std::unique_lock<std::mutex> lock(mutex_);
    cv_.wait(lock, [this] { return blocked_; });
  }

  void release() {
    {
      std::lock_guard<std::mutex> lock(mutex_);
      released_ = true;
    }
    cv_.notify_all();
  }

 private:
  std::string needle_;
  std::mutex mutex_;
  std::condition_variable cv_;
  bool blocked_ = false;
  bool released_ = false;
};

}  // namespace

TEST(uci_handshake_lists_identity_and_options) {
  Session session;
  const std::string text = session.send("uci");
  CHECK_EQ(text.find(std::string("id name ") + kEngineName + " " +
                     kEngineVersion + "\n"),
           0u);
  CHECK(text.find("id author ") != std::string::npos);
  CHECK(text.find("option name Level type spin default 6 min 1 max 8\n") !=
        std::string::npos);
  CHECK(text.find("option name Style type combo default Balanced var Balanced "
                  "var Solid var Aggressive\n") != std::string::npos);
  CHECK(text.find("option name Hash type spin default 16 min 4 max 64\n") !=
        std::string::npos);
  CHECK(text.find("option name MoveOverhead type spin default 30 min 0 max "
                  "5000\n") != std::string::npos);
  CHECK(text.find("option name OwnBook type check default true\n") !=
        std::string::npos);
  CHECK(text.find("option name Seed type spin default 0 min 0 max 2147483647\n") !=
        std::string::npos);
  CHECK_EQ(count_line(text, "uciok"), 1);

  CHECK_EQ(session.send("isready"), std::string("readyok\n"));
  CHECK_EQ(session.send("ISREADY"), std::string("readyok\n"));
  CHECK_EQ(session.send("  isready  "), std::string("readyok\n"));
  CHECK_EQ(count_line(session.send("uci"), "uciok"), 1);
}

TEST(setoption_validates_ranges_and_ignores_garbage) {
  Session session;
  const Options& options = session.uci.options();

  CHECK_EQ(options.level, 6);
  CHECK(options.style == Style::Balanced);
  CHECK_EQ(options.hash_mb, 16);
  CHECK_EQ(options.move_overhead_ms, 30);
  CHECK(options.own_book);
  CHECK_EQ(options.seed, 0);

  CHECK_EQ(session.send("setoption name Level value 3"), std::string(""));
  CHECK_EQ(options.level, 3);
  session.send("SETOPTION NAME LEVEL VALUE 8");
  CHECK_EQ(options.level, 8);
  session.send("setoption name Level value 9");
  CHECK_EQ(options.level, 8);
  session.send("setoption name Level value 0");
  CHECK_EQ(options.level, 8);
  session.send("setoption name Level value abc");
  CHECK_EQ(options.level, 8);

  session.send("setoption name Style value solid");
  CHECK(options.style == Style::Solid);
  session.send("setoption name Style value Aggressive");
  CHECK(options.style == Style::Aggressive);
  session.send("setoption name Style value random");
  CHECK(options.style == Style::Aggressive);
  session.send("setoption name Style value Balanced");
  CHECK(options.style == Style::Balanced);

  session.send("setoption name Hash value 64");
  CHECK_EQ(options.hash_mb, 64);
  session.send("setoption name Hash value 65");
  CHECK_EQ(options.hash_mb, 64);
  session.send("setoption name Hash value 3");
  CHECK_EQ(options.hash_mb, 64);
  session.send("setoption name Hash value 32");
  CHECK_EQ(options.hash_mb, 32);

  session.send("setoption name MoveOverhead value 120");
  CHECK_EQ(options.move_overhead_ms, 120);
  session.send("setoption name MoveOverhead value -5");
  CHECK_EQ(options.move_overhead_ms, 120);
  session.send("setoption name MoveOverhead value 0");
  CHECK_EQ(options.move_overhead_ms, 0);
  session.send("setoption name MoveOverhead value 5001");
  CHECK_EQ(options.move_overhead_ms, 0);

  session.send("setoption name OwnBook value false");
  CHECK(!options.own_book);
  session.send("setoption name OwnBook value true");
  CHECK(options.own_book);
  session.send("setoption name OwnBook value maybe");
  CHECK(options.own_book);

  session.send("setoption name Seed value 12345");
  CHECK_EQ(options.seed, 12345);
  session.send("setoption name Seed value 2147483648");
  CHECK_EQ(options.seed, 12345);
  session.send("setoption name Seed value 2147483647");
  CHECK_EQ(options.seed, 2147483647LL);
  session.send("setoption name Seed value 0");
  CHECK_EQ(options.seed, 0);

  // Unknown options, missing fields and huge numbers are ignored defensively.
  session.send("setoption");
  session.send("setoption name");
  session.send("setoption value 5");
  session.send("setoption name Unknown value 5");
  session.send("setoption name Level value 999999999999999999999999");
  CHECK_EQ(options.level, 8);
  CHECK_EQ(session.send("isready"), std::string("readyok\n"));
}

TEST(position_command_handles_startpos_fen_and_moves) {
  Session session;
  session.send("position startpos moves e2e4 e7e5 g1f3");
  CHECK_EQ(session.uci.board().fen(),
           std::string("rnbqkbnr/pppp1ppp/8/4p3/4P3/5N2/PPPP1PPP/RNBQKB1R "
                       "b KQkq - 1 2"));
  CHECK(session.uci.board().is_consistent());

  session.send(
      "position fen r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/"
      "R3K2R w KQkq - 0 1 moves e1g1");
  CHECK_EQ(session.uci.board().fen(),
           std::string("r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/"
                       "R4RK1 b kq - 1 1"));
  CHECK(session.uci.board().piece_at(SQ_G1) == W_KING);
  CHECK(session.uci.board().piece_at(SQ_F1) == W_ROOK);

  session.send("position fen 4k3/8/8/8/8/8/8/4K3 w - -");
  CHECK_EQ(session.uci.board().fen(),
           std::string("4k3/8/8/8/8/8/8/4K3 w - - 0 1"));

  session.send("position fen 4k3/8/8/8/8/8/8/4K3 w - - 0 1 moves e1e2");
  CHECK_EQ(session.uci.board().fen(),
           std::string("4k3/8/8/8/8/8/4K3/8 b - - 1 1"));

  // Apply the legal prefix only, stopping at the first illegal move.
  session.send("position startpos moves e2e4 e2e4 e7e5");
  CHECK_EQ(session.uci.board().fen(),
           std::string("rnbqkbnr/pppppppp/8/8/4P3/8/PPPP1PPP/RNBQKBNR b KQkq "
                       "e3 0 1"));

  // Malformed position commands leave the current position untouched.
  const std::string current = session.uci.board().fen();
  session.send("position");
  session.send("position fen");
  session.send("position fen garbage");
  session.send("position fen 4k3/8/8/8/8/8/8/4K3 w - e3 0 1");
  session.send("position unknown foo");
  CHECK_EQ(session.uci.board().fen(), current);

  session.send("position startpos");
  CHECK_EQ(session.uci.board().fen(), std::string(Board::kStartFen));
  session.send("position startpos moves");
  CHECK_EQ(session.uci.board().fen(), std::string(Board::kStartFen));
}

TEST(ucinewgame_resets_board_and_go_returns_legal_move) {
  Session session;
  session.send("position startpos moves e2e4 e7e5 g1f3");
  session.send("setoption name Level value 4");
  session.send("ucinewgame");
  CHECK_EQ(session.uci.board().fen(), std::string(Board::kStartFen));
  CHECK_EQ(session.uci.options().level, 4);

  session.send("go depth 3 wtime 1000 btime 1000");
  session.uci.wait_for_search();
  const std::string out = session.output();
  CHECK(out.find("info depth ") != std::string::npos);
  std::string move_text = bestmove_from(out);
  CHECK(!move_text.empty());
  Board check_board;
  Move move;
  CHECK(parse_uci_move(check_board, move_text, move));

  // Checkmate position has no legal move.
  session.send("position fen 7k/6Q1/6K1/8/8/8/8/8 b - - 0 1");
  CHECK_EQ(session.send("go"), std::string("bestmove 0000\n"));
}

TEST(run_loop_handles_quit_eof_and_unknown_commands) {
  {
    std::istringstream in("uci\nisready\nquit\nisready\n");
    std::ostringstream out;
    Uci uci(in, out);
    uci.run();
    const std::string text = out.str();
    CHECK_EQ(count_line(text, "uciok"), 1);
    CHECK_EQ(count_line(text, "readyok"), 1);
    CHECK(uci.quit_requested());
  }
  {
    std::istringstream in("isready\n");
    std::ostringstream out;
    Uci uci(in, out);
    uci.run();
    CHECK_EQ(out.str(), std::string("readyok\n"));
    CHECK(!uci.quit_requested());
  }
  {
    Session session;
    CHECK_EQ(session.send(""), std::string(""));
    CHECK_EQ(session.send("   \t "), std::string(""));
    CHECK_EQ(session.send("stop"), std::string(""));
    CHECK_EQ(session.send("ponderhit"), std::string(""));
    CHECK_EQ(session.send("debug on"), std::string(""));
    CHECK_EQ(session.send("an unknown command"), std::string(""));
    CHECK_EQ(session.send("setoption name Level value -"), std::string(""));
    session.send("go wtime notanumber btime");
    session.uci.wait_for_search();
    const std::string move_text = bestmove_from(session.output());
    CHECK(!move_text.empty());
    Board check_board;
    Move move;
    CHECK(parse_uci_move(check_board, move_text, move));
    CHECK_EQ(session.send("isready"), std::string("readyok\n"));
    CHECK_EQ(session.uci.options().level, 6);
  }
}

TEST(infinite_search_answers_isready_and_stops_with_one_bestmove) {
  Session session;
  session.send("position startpos");
  session.uci.handle_line("go infinite");
  std::this_thread::sleep_for(std::chrono::milliseconds(30));
  session.uci.handle_line("isready");
  session.uci.handle_line("stop");
  session.uci.wait_for_search();

  const std::string out = session.output();
  CHECK_EQ(count_line(out, "readyok"), 1);
  CHECK_EQ(count_bestmoves(out), 1);
  Board board;
  board.set_startpos();
  CHECK(search_has_legal_bestmove(session, board));
  CHECK(out.find("info depth ") != std::string::npos);
  CHECK(out.find("readyok") < out.find("bestmove "));
}

TEST(quit_during_search_stops_cleanly) {
  Session session;
  session.send("position startpos");
  session.uci.handle_line("go infinite");
  std::this_thread::sleep_for(std::chrono::milliseconds(30));
  session.uci.handle_line("quit");
  session.uci.wait_for_search();
  CHECK(session.uci.quit_requested());
  CHECK_EQ(count_bestmoves(session.output()), 1);
  Board board;
  board.set_startpos();
  CHECK(search_has_legal_bestmove(session, board));
}

TEST(next_go_after_bestmove_is_not_dropped_while_worker_finishes) {
  BlockingBestmoveBuf buffer;
  std::ostream out(&buffer);
  std::istringstream in;
  Uci uci(in, out);
  uci.handle_line("position startpos");
  uci.handle_line("go depth 1");
  buffer.wait_until_blocked();

  // The first worker has already emitted bestmove data but is still inside
  // the final flush. A GUI sending the next `go` at this point must have it
  // accepted (after the old worker is joined) rather than silently dropped.
  std::thread second([&] { uci.handle_line("go depth 1"); });
  std::this_thread::sleep_for(std::chrono::milliseconds(40));
  buffer.release();
  second.join();
  uci.wait_for_search();

  const std::string text = buffer.str();
  CHECK_EQ(count_bestmoves(text), 2);
  Board board;
  board.set_startpos();
  CHECK(legal_bestmove_for(text, board));
}

TEST(pipelined_stop_then_go_starts_a_new_search) {
  BlockingBestmoveBuf buffer("info depth ");
  std::ostream out(&buffer);
  std::istringstream in;
  Uci uci(in, out);
  uci.handle_line("position startpos");
  uci.handle_line("go infinite");
  buffer.wait_until_blocked();  // worker is still active, flushing an info line

  // A GUI may pipeline `stop` and the next `go` without waiting for the
  // stopped search's bestmove. The new search must run, not be dropped.
  uci.handle_line("stop");
  std::thread second([&] { uci.handle_line("go depth 2"); });
  std::this_thread::sleep_for(std::chrono::milliseconds(40));
  buffer.release();
  second.join();
  uci.wait_for_search();

  const std::string text = buffer.str();
  CHECK_EQ(count_bestmoves(text), 2);
  const std::size_t first_best = text.find("bestmove ");
  CHECK(first_best != std::string::npos);
  const std::size_t second_search = text.find("info depth 2 ", first_best);
  CHECK(second_search != std::string::npos);
  CHECK(second_search < text.find("bestmove ", first_best + 1));
  Board board;
  board.set_startpos();
  CHECK(legal_bestmove_for(text, board));
}

TEST(infinite_dominates_depth_nodes_and_time_limits) {
  const char* commands[] = {
      "go infinite depth 2",
      "go infinite nodes 200",
      "go infinite movetime 10 wtime 10 btime 10",
  };
  for (const char* command : commands) {
    Session session;
    session.send("position startpos");
    session.uci.handle_line(command);
    std::this_thread::sleep_for(std::chrono::milliseconds(40));
    session.uci.handle_line("isready");
    session.uci.handle_line("stop");
    session.uci.wait_for_search();

    const std::string out = session.output();
    CHECK_EQ(count_line(out, "readyok"), 1);
    CHECK_EQ(count_bestmoves(out), 1);
    const std::size_t ready = out.find("readyok");
    const std::size_t best = out.find("bestmove ");
    CHECK(ready != std::string::npos);
    CHECK(best != std::string::npos);
    CHECK(ready < best);  // the search waited for `stop`
    Board board;
    board.set_startpos();
    CHECK(legal_bestmove_for(out, board));
  }
}

TEST(forced_move_replies_instantly_but_infinite_waits_for_stop) {
  Session immediate;
  immediate.send("position fen 4k3/8/8/8/8/8/P7/K1r5 w - - 0 1");
  CHECK_EQ(immediate.send("go depth 4"), std::string("bestmove a1b2\n"));
  CHECK_EQ(immediate.send("go movetime 1000"), std::string("bestmove a1b2\n"));

  Session infinite;
  infinite.send("position fen 4k3/8/8/8/8/8/P7/K1r5 w - - 0 1");
  infinite.uci.handle_line("go infinite");
  infinite.uci.handle_line("isready");
  infinite.uci.handle_line("stop");
  infinite.uci.wait_for_search();
  const std::string out = infinite.output();
  CHECK_EQ(count_line(out, "readyok"), 1);
  CHECK_EQ(count_line(out, "bestmove a1b2"), 1);
  CHECK_EQ(count_bestmoves(out), 1);
  CHECK(out.find("readyok") < out.find("bestmove a1b2"));
}

TEST(go_nodes_movetime_searchmoves_and_mate_info) {
  {
    Session session;
    session.send("position startpos");
    session.uci.handle_line("go nodes 400");
    session.uci.wait_for_search();
    const std::string out = session.output();
    CHECK_EQ(count_bestmoves(out), 1);
    Board board;
    board.set_startpos();
    CHECK(search_has_legal_bestmove(session, board));
    const std::size_t nodes_pos = out.rfind(" nodes ");
    if (nodes_pos != std::string::npos) {
      const long long nodes = std::stoll(out.substr(nodes_pos + 7));
      CHECK(nodes <= 400);
    }
  }
  {
    Session session;
    session.send("position startpos");
    const auto start = std::chrono::steady_clock::now();
    session.uci.handle_line("go movetime 80");
    session.uci.wait_for_search();
    const long long elapsed_ms =
        std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now() - start)
            .count();
    CHECK(elapsed_ms < 1000);
    CHECK_EQ(count_bestmoves(session.output()), 1);
    Board board;
    board.set_startpos();
    CHECK(search_has_legal_bestmove(session, board));
  }
  {
    Session session;
    session.send("position startpos");
    session.uci.handle_line("go depth 2 searchmoves e2e4 d2d4");
    session.uci.wait_for_search();
    const std::string out = session.output();
    CHECK_EQ(count_bestmoves(out), 1);
    const std::string best = bestmove_from(out);
    CHECK(best == "e2e4" || best == "d2d4");
  }
  {
    Session session;
    session.send("position fen 6k1/5ppp/8/8/8/8/5PPP/R5K1 w - - 0 1");
    session.uci.handle_line("go depth 2");
    session.uci.wait_for_search();
    const std::string out = session.output();
    CHECK(out.find("score mate 1 ") != std::string::npos);
    CHECK_EQ(count_line(out, "bestmove a1a8"), 1);
  }
}

TEST(hash_resize_and_ucinewgame_keep_search_working) {
  Session session;
  session.send("position startpos moves e2e4 e7e5");
  session.send("setoption name Hash value 4");
  CHECK_EQ(session.uci.options().hash_mb, 4);
  CHECK_EQ(session.send("isready"), std::string("readyok\n"));
  session.send("setoption name Hash value 4");
  session.send("setoption name Hash value 999");
  CHECK_EQ(session.uci.options().hash_mb, 4);
  session.send("ucinewgame");
  CHECK_EQ(session.uci.board().fen(), std::string(Board::kStartFen));
  session.send("setoption name Hash value 8");
  CHECK_EQ(session.uci.options().hash_mb, 8);
  session.uci.handle_line("go depth 2");
  session.uci.wait_for_search();
  CHECK_EQ(count_bestmoves(session.output()), 1);
  Board board;
  board.set_startpos();
  CHECK(search_has_legal_bestmove(session, board));
}

TEST(debug_decision_log_format_and_determinism) {
  const std::string go = "go depth 3";
  std::string baseline;
  for (int run = 0; run < 2; ++run) {
    Session session;
    CHECK_EQ(session.send("debug on"), std::string(""));
    session.send("position startpos");
    session.send("setoption name Seed value 42");
    const std::string out = run_go(session, go);
    CHECK_EQ(count_bestmoves(out), 1);

    const std::string decision = find_line(out, "info string decision ");
    CHECK(!decision.empty());
    const std::string best = bestmove_from(out);
    CHECK(!best.empty());
    CHECK_EQ(field_after(decision, "move"), best);
    CHECK(!field_after(decision, "best").empty());
    CHECK_EQ(field_after(decision, "level"), std::string("6"));
    CHECK_EQ(field_after(decision, "style"), std::string("Balanced"));
    CHECK_EQ(field_after(decision, "pressure"), std::string("0.000"));
    CHECK_EQ(field_after(decision, "severity"), std::string("125"));
    CHECK_EQ(field_after(decision, "mate_lock"), std::string("0"));
    CHECK_EQ(field_after(decision, "fallback"), std::string("0"));
    CHECK_EQ(field_after(decision, "book"), std::string("0"));
    CHECK(!field_after(decision, "complexity").empty());
    CHECK(!field_after(decision, "noise_sd").empty());
    CHECK(!field_after(decision, "temp").empty());
    CHECK(!field_after(decision, "mistake_p").empty());
    CHECK(!field_after(decision, "rng").empty());
    // Decision is logged before bestmove.
    CHECK(out.find("info string decision ") < out.find("bestmove "));

    const std::vector<LoggedCandidate> candidates =
        parse_candidates(decision);
    CHECK_EQ(candidates.size(), std::size_t{20});
    int chosen = 0;
    int shortlisted = 0;
    double probability_sum = 0.0;
    for (const LoggedCandidate& candidate : candidates) {
      if (candidate.flags.find('C') != std::string::npos) {
        ++chosen;
        CHECK_EQ(candidate.move, best);
        CHECK(candidate.probability > 0.0);
      }
      if (candidate.flags.find('S') != std::string::npos) ++shortlisted;
      probability_sum += candidate.probability;
    }
    CHECK_EQ(chosen, 1);
    CHECK(shortlisted >= 1);
    CHECK_EQ(std::stoi(field_after(decision, "shortlist")), shortlisted);
    CHECK(std::fabs(probability_sum - 1.0) < 0.02);
    CHECK_EQ(candidates[0].move, field_after(decision, "best"));
    CHECK(!candidates[0].flags.empty());

    if (run == 0) {
      baseline = decision;
    } else {
      CHECK_EQ(decision, baseline);
    }
  }

  // A different Seed changes the RNG stream and the decision log.
  Session other;
  other.send("debug on");
  other.send("position startpos");
  other.send("setoption name Seed value 43");
  const std::string out = run_go(other, go);
  const std::string decision = find_line(out, "info string decision ");
  CHECK(!decision.empty());
  CHECK(decision != baseline);
  CHECK(field_after(decision, "rng") != field_after(baseline, "rng"));
}

TEST(debug_off_suppresses_decision_and_unknown_modes_are_ignored) {
  Session session;
  session.send("position startpos");
  std::string out = run_go(session, "go depth 2");
  CHECK(out.find("decision") == std::string::npos);
  CHECK_EQ(count_bestmoves(out), 1);

  CHECK_EQ(session.send("debug maybe"), std::string(""));
  out = run_go(session, "go depth 2");
  CHECK(out.find("decision") == std::string::npos);

  session.send("debug on");
  out = run_go(session, "go depth 2");
  CHECK(out.find("info string decision ") != std::string::npos);

  // Unknown debug modes leave the current setting unchanged.
  session.send("debug maybe");
  out = run_go(session, "go depth 2");
  CHECK(out.find("info string decision ") != std::string::npos);

  session.send("debug off");
  out = run_go(session, "go depth 2");
  CHECK(out.find("decision") == std::string::npos);

  session.send("debug");
  out = run_go(session, "go depth 2");
  CHECK(out.find("decision") == std::string::npos);
}

TEST(opening_book_replies_instantly_and_deterministically) {
  const std::string go = "go wtime 60000 btime 60000 winc 1000 binc 1000";
  std::set<std::string> first_moves;
  for (int seed = 1; seed <= 16; ++seed) {
    Session session;
    session.send("debug on");
    session.send("position startpos");
    session.send("setoption name Seed value " + std::to_string(seed));
    const auto start = std::chrono::steady_clock::now();
    const std::string out = run_go(session, go);
    const long long elapsed_ms =
        std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now() - start)
            .count();
    CHECK(elapsed_ms < 1000);
    CHECK_EQ(count_bestmoves(out), 1);
    CHECK(out.find("info depth ") == std::string::npos);
    const std::string best = bestmove_from(out);
    CHECK(is_startpos_book_move(best));
    first_moves.insert(best);

    const std::string decision = find_line(out, "info string decision ");
    CHECK(!decision.empty());
    CHECK_EQ(field_after(decision, "move"), best);
    CHECK_EQ(field_after(decision, "best"), best);
    CHECK_EQ(field_after(decision, "book"), std::string("1"));
    CHECK_EQ(field_after(decision, "fallback"), std::string("0"));
    CHECK(!field_after(decision, "rng").empty());
    CHECK_EQ(field_after(decision, "shortlist"), std::string("0"));
    const std::vector<LoggedCandidate> candidates =
        parse_candidates(decision);
    CHECK_EQ(candidates.size(), std::size_t{1});
    CHECK_EQ(candidates[0].move, best);
    CHECK_EQ(candidates[0].flags, std::string("C"));
    CHECK(std::fabs(candidates[0].probability - 1.0) < 1e-9);

    if (seed == 7) {
      Session repeat;
      repeat.send("debug on");
      repeat.send("position startpos");
      repeat.send("setoption name Seed value 7");
      CHECK_EQ(run_go(repeat, go), out);
    }
  }
  CHECK(first_moves.size() >= 2);
}

TEST(book_continues_in_book_and_searches_out_of_book) {
  {
    Session in_book;
    in_book.send("debug on");
    in_book.send("setoption name Seed value 5");
    in_book.send("position startpos moves e2e4");
    const std::string out = run_go(in_book, "go wtime 60000 btime 60000");
    CHECK_EQ(count_bestmoves(out), 1);
    CHECK(out.find("info depth ") == std::string::npos);
    const std::string decision = find_line(out, "info string decision ");
    CHECK(!decision.empty());
    CHECK_EQ(field_after(decision, "book"), std::string("1"));
    CHECK_EQ(field_after(decision, "move"), bestmove_from(out));
    CHECK(legal_bestmove_after(out, {"e2e4"}));
  }
  {
    Session out_book;
    out_book.send("debug on");
    out_book.send("setoption name Seed value 5");
    out_book.send("position startpos moves a2a3");
    const auto start = std::chrono::steady_clock::now();
    const std::string out = run_go(out_book, "go wtime 6000 btime 6000");
    const long long elapsed_ms =
        std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now() - start)
            .count();
    CHECK(elapsed_ms < 1000);
    CHECK_EQ(count_bestmoves(out), 1);
    CHECK(out.find("info depth 1 ") != std::string::npos);
    const std::string decision = find_line(out, "info string decision ");
    CHECK(!decision.empty());
    CHECK_EQ(field_after(decision, "book"), std::string("0"));
    CHECK_EQ(field_after(decision, "fallback"), std::string("0"));
    CHECK_EQ(field_after(decision, "move"), bestmove_from(out));
    CHECK(legal_bestmove_after(out, {"a2a3"}));
  }
}

TEST(book_is_skipped_for_restricted_go_commands) {
  {
    Session session;
    session.send("debug on");
    session.send("position startpos");
    session.send("setoption name Seed value 3");
    const std::string out = run_go(session, "go depth 2 wtime 60000 btime 60000");
    CHECK(out.find("info depth 1 ") != std::string::npos);
    CHECK(out.find("info depth 2 ") != std::string::npos);
    CHECK_EQ(field_after(find_line(out, "info string decision "), "book"),
             std::string("0"));
    CHECK_EQ(count_bestmoves(out), 1);
    Board board;
    board.set_startpos();
    CHECK(legal_bestmove_for(out, board));
  }
  {
    Session session;
    session.send("debug on");
    session.send("position startpos");
    const std::string out = run_go(session, "go nodes 600 wtime 60000 btime 60000");
    CHECK(out.find("info depth 1 ") != std::string::npos);
    CHECK_EQ(field_after(find_line(out, "info string decision "), "book"),
             std::string("0"));
    CHECK_EQ(count_bestmoves(out), 1);
  }
  {
    Session session;
    session.send("debug on");
    session.send("position startpos");
    const std::string out =
        run_go(session, "go searchmoves e2e4 d2d4 wtime 60000 btime 60000");
    CHECK(out.find("info depth ") != std::string::npos);
    const std::string best = bestmove_from(out);
    CHECK(best == "e2e4" || best == "d2d4");
    CHECK_EQ(field_after(find_line(out, "info string decision "), "book"),
             std::string("0"));
    CHECK_EQ(count_bestmoves(out), 1);
  }
  {
    Session session;
    session.send("debug on");
    session.send("position startpos");
    session.uci.handle_line("go infinite wtime 60000 btime 60000");
    std::this_thread::sleep_for(std::chrono::milliseconds(40));
    session.uci.handle_line("stop");
    session.uci.wait_for_search();
    const std::string out = session.output();
    CHECK(out.find("info depth ") != std::string::npos);
    CHECK_EQ(count_bestmoves(out), 1);
    const std::string decision = find_line(out, "info string decision ");
    CHECK(!decision.empty());
    CHECK_EQ(field_after(decision, "book"), std::string("0"));
    CHECK_EQ(field_after(decision, "fallback"), std::string("0"));
    CHECK_EQ(field_after(decision, "move"), bestmove_from(out));
    Board board;
    board.set_startpos();
    CHECK(legal_bestmove_for(out, board));
  }
  {
    // Only the opponent's clock is provided: no budget and therefore no book.
    Session session;
    session.send("debug on");
    session.send("position startpos");
    session.send("setoption name Seed value 5");
    const std::string out = run_go(session, "go btime 60000");
    CHECK_EQ(max_info_depth(out), 6);
    CHECK(out.find("info depth 1 ") != std::string::npos);
    const std::string decision = find_line(out, "info string decision ");
    CHECK(!decision.empty());
    CHECK_EQ(field_after(decision, "book"), std::string("0"));
    CHECK_EQ(field_after(decision, "fallback"), std::string("0"));
    CHECK_EQ(field_after(decision, "move"), bestmove_from(out));
    Board board;
    board.set_startpos();
    CHECK(legal_bestmove_for(out, board));
  }
}

TEST(level_presets_cap_depth_only_when_go_has_a_real_limit) {
  {
    Session session;
    session.send("setoption name Level value 1");
    session.send("position startpos");
    const std::string out = run_go(session, "go depth 5");
    CHECK_EQ(max_info_depth(out), 2);
    CHECK(out.find("info depth 3 ") == std::string::npos);
    CHECK_EQ(count_bestmoves(out), 1);
    Board board;
    board.set_startpos();
    CHECK(legal_bestmove_for(out, board));
  }
  {
    Session session;
    session.send("setoption name Level value 2");
    session.send("position startpos");
    const std::string out = run_go(session, "go depth 5");
    CHECK_EQ(max_info_depth(out), 3);
    CHECK(out.find("info depth 4 ") == std::string::npos);
    CHECK_EQ(count_bestmoves(out), 1);
  }
  {
    Session session;
    session.send("setoption name Level value 8");
    session.send("position startpos");
    const std::string out = run_go(session, "go depth 5");
    CHECK_EQ(max_info_depth(out), 5);
    CHECK(out.find("info depth 1 ") != std::string::npos);
    CHECK_EQ(count_bestmoves(out), 1);
  }
  {
    Session session;
    session.send("setoption name Level value 1");
    session.send("position startpos");
    const std::string out = run_go(session, "go nodes 5000");
    CHECK_EQ(max_info_depth(out), 2);
    CHECK(out.find("info depth 3 ") == std::string::npos);
    CHECK_EQ(count_bestmoves(out), 1);
  }
  {
    // A plain `go` keeps the searcher default depth of 6 at every level.
    Session session;
    session.send("setoption name Level value 1");
    session.send("position startpos");
    const std::string out = run_go(session, "go");
    CHECK_EQ(max_info_depth(out), 6);
    CHECK_EQ(count_bestmoves(out), 1);
  }
  {
    // Clocked search out of book applies the level cap and logs level=1.
    Session session;
    session.send("debug on");
    session.send("setoption name Level value 1");
    session.send("position startpos moves a2a3");
    const std::string out = run_go(session, "go wtime 5000 btime 5000");
    CHECK_EQ(max_info_depth(out), 2);
    CHECK(out.find("info depth 3 ") == std::string::npos);
    const std::string decision = find_line(out, "info string decision ");
    CHECK(!decision.empty());
    CHECK_EQ(field_after(decision, "level"), std::string("1"));
    CHECK_EQ(field_after(decision, "book"), std::string("0"));
    CHECK_EQ(field_after(decision, "fallback"), std::string("0"));
  }
}

TEST(movestogo_and_tiny_clocks_still_return_a_legal_move) {
  const char* commands[] = {
      "go wtime 500 btime 500 movestogo 1",
      "go wtime 240 btime 240 movestogo 40",
      "go wtime 240 btime 240 winc 0 binc 0 movestogo 1",
  };
  for (const char* go : commands) {
    Session session;
    session.send("debug on");
    session.send("setoption name OwnBook value false");
    session.send("setoption name Level value 1");
    session.send("position startpos moves a2a3");
    const auto start = std::chrono::steady_clock::now();
    const std::string out = run_go(session, go);
    const long long elapsed_ms =
        std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now() - start)
            .count();
    CHECK(elapsed_ms < 1000);
    CHECK_EQ(count_bestmoves(out), 1);
    CHECK(max_info_depth(out) <= 2);
    CHECK(legal_bestmove_after(out, {"a2a3"}));
    const std::string decision = find_line(out, "info string decision ");
    CHECK(!decision.empty());
    CHECK_EQ(field_after(decision, "move"), bestmove_from(out));
  }
}

TEST(tiny_clock_and_tiny_node_limit_still_return_a_legal_move) {
  {
    Session session;
    session.send("debug on");
    session.send("setoption name OwnBook value false");
    session.send("position startpos");
    const auto start = std::chrono::steady_clock::now();
    const std::string out = run_go(session, "go wtime 10 btime 10");
    const long long elapsed_ms =
        std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now() - start)
            .count();
    CHECK(elapsed_ms < 1000);
    CHECK_EQ(count_bestmoves(out), 1);
    CHECK_EQ(max_info_depth(out), 1);
    Board board;
    board.set_startpos();
    CHECK(legal_bestmove_for(out, board));
    const std::string decision = find_line(out, "info string decision ");
    CHECK(!decision.empty());
    CHECK_EQ(field_after(decision, "move"), bestmove_from(out));
    CHECK_EQ(field_after(decision, "book"), std::string("0"));
    CHECK_EQ(field_after(decision, "fallback"), std::string("0"));
  }
  {
    // One node cannot complete depth 1: the selection layer falls back to the
    // searcher's legal root move and says so in the decision log.
    Session session;
    session.send("debug on");
    session.send("position startpos");
    const std::string out = run_go(session, "go nodes 1");
    CHECK_EQ(count_bestmoves(out), 1);
    CHECK(out.find("info depth ") == std::string::npos);
    const std::string best = bestmove_from(out);
    Board board;
    board.set_startpos();
    CHECK(legal_bestmove_for(out, board));
    const std::string decision = find_line(out, "info string decision ");
    CHECK(!decision.empty());
    CHECK_EQ(field_after(decision, "fallback"), std::string("1"));
    CHECK_EQ(field_after(decision, "move"), best);
    CHECK_EQ(field_after(decision, "best"), best);
    const std::vector<LoggedCandidate> candidates =
        parse_candidates(decision);
    CHECK_EQ(candidates.size(), std::size_t{1});
    CHECK_EQ(candidates[0].move, best);
    CHECK_EQ(candidates[0].flags, std::string("C"));
    CHECK(std::fabs(candidates[0].probability - 1.0) < 1e-9);
  }
}

TEST(zero_budget_clock_keeps_partial_depth_one_candidates) {
  const std::string fen =
      "r1bq1rk1/pp2bppp/2n1pn2/2pp4/3P4/2PBPN2/PP1N1PPP/"
      "R1BQ1RK1 w - - 0 8";
  Session session;
  session.send("debug on");
  session.send("setoption name OwnBook value false");
  session.send("position fen " + fen);
  Board board;
  CHECK(board.set_fen(fen));
  MoveList legal;
  generate_legal_moves(board, legal);

  const auto start = std::chrono::steady_clock::now();
  const std::string out = run_go(session, "go wtime 250 btime 250");
  const long long elapsed_ms =
      std::chrono::duration_cast<std::chrono::milliseconds>(
          std::chrono::steady_clock::now() - start)
          .count();
  CHECK(elapsed_ms < 1000);
  CHECK_EQ(count_bestmoves(out), 1);
  CHECK(legal_bestmove_for(out, board));
  CHECK(out.find("info depth ") == std::string::npos);

  const std::string decision = find_line(out, "info string decision ");
  CHECK(!decision.empty());
  CHECK_EQ(field_after(decision, "book"), std::string("0"));
  CHECK_EQ(field_after(decision, "fallback"), std::string("0"));
  CHECK_EQ(field_after(decision, "move"), bestmove_from(out));

  const std::vector<LoggedCandidate> candidates =
      parse_candidates(decision);
  CHECK(!candidates.empty());
  CHECK(candidates.size() < static_cast<std::size_t>(legal.count));
  CHECK_EQ(candidates[0].move, field_after(decision, "best"));
  int chosen = 0;
  double probability_sum = 0.0;
  for (const LoggedCandidate& candidate : candidates) {
    if (candidate.flags.find('C') != std::string::npos) {
      ++chosen;
      CHECK_EQ(candidate.move, bestmove_from(out));
    }
    probability_sum += candidate.probability;
  }
  CHECK_EQ(chosen, 1);
  CHECK(std::fabs(probability_sum - 1.0) < 0.02);
}
