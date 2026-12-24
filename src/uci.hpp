#pragma once

#include <atomic>
#include <istream>
#include <mutex>
#include <ostream>
#include <string>
#include <thread>
#include <vector>

#include "board.hpp"
#include "book.hpp"
#include "presets.hpp"
#include "search.hpp"

namespace nesolagus {

// Line-oriented UCI session. Accepts any std::istream/std::ostream so the
// protocol can be unit tested in-process. `go` starts a search on a worker
// thread; `stop` cancels it and `isready` is always answered immediately.
class Uci {
 public:
  Uci(std::istream& in, std::ostream& out);
  ~Uci();

  Uci(const Uci&) = delete;
  Uci& operator=(const Uci&) = delete;

  void run();
  void handle_line(const std::string& line);

  // Waits for an in-progress search to finish naturally (used by tests and
  // when starting a fresh session). Does not request cancellation.
  void wait_for_search();

  bool quit_requested() const { return quit_; }
  const Board& board() const { return board_; }
  const Options& options() const { return options_; }
  const Book& book() const { return book_; }
  bool debug() const { return debug_; }

 private:
  void send(const std::string& text);
  void print_handshake();
  void handle_setoption(const std::vector<std::string>& tokens);
  void handle_position(const std::vector<std::string>& tokens);
  void handle_go(const std::vector<std::string>& tokens);
  void stop_search();
  void stop_search_and_wait();

  std::istream& in_;
  std::ostream& out_;
  mutable std::mutex out_mutex_;
  Board board_;
  Options options_;
  Searcher searcher_;
  Book book_;
  std::thread worker_;
  std::atomic<bool> stop_{false};
  std::atomic<bool> search_active_{false};
  bool quit_ = false;
  bool debug_ = false;
};

}  // namespace nesolagus
