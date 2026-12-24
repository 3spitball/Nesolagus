#include "uci.hpp"

#include <algorithm>
#include <cctype>
#include <limits>
#include <sstream>

#include "book.hpp"
#include "movegen.hpp"
#include "select.hpp"
#include "time.hpp"

namespace nesolagus {
namespace {

constexpr long long kMaxParsedTimeMs = 24LL * 60 * 60 * 1000;
constexpr int kMaxDepthLimit = 64;

std::string lower_ascii(std::string text) {
  for (char& c : text) {
    if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
  }
  return text;
}

std::vector<std::string> tokenize(const std::string& line) {
  std::vector<std::string> tokens;
  std::string current;
  for (char c : line) {
    if (std::isspace(static_cast<unsigned char>(c))) {
      if (!current.empty()) {
        tokens.push_back(current);
        current.clear();
      }
    } else {
      current += c;
    }
  }
  if (!current.empty()) tokens.push_back(current);
  return tokens;
}

std::string join_tokens(const std::vector<std::string>& tokens, std::size_t begin,
                        std::size_t end) {
  std::string out;
  for (std::size_t i = begin; i < end; ++i) {
    if (i > begin) out += ' ';
    out += tokens[i];
  }
  return out;
}

bool parse_nonnegative_int(const std::string& text, long long& out) {
  if (text.empty()) return false;
  long long value = 0;
  for (char c : text) {
    if (c < '0' || c > '9') return false;
    const int digit = c - '0';
    if (value > (std::numeric_limits<long long>::max() - digit) / 10) return false;
    value = value * 10 + digit;
  }
  out = value;
  return true;
}

std::string format_info(const SearchInfo& info) {
  std::ostringstream os;
  os << "info depth " << info.depth << " seldepth " << info.seldepth
     << " score ";
  if (is_mate_score(info.score)) {
    os << "mate " << mate_distance_moves(info.score);
  } else {
    os << "cp " << info.score;
  }
  const long long time_ms = std::max(0LL, info.time_ms);
  const unsigned long long denom =
      static_cast<unsigned long long>(std::max(1LL, time_ms));
  const unsigned long long nps = info.nodes * 1000ULL / denom;
  os << " nodes " << info.nodes << " nps " << nps << " time " << time_ms;
  if (!info.pv.empty()) {
    os << " pv";
    for (Move move : info.pv) os << ' ' << move_to_uci(move);
  }
  return os.str();
}

}  // namespace

Uci::Uci(std::istream& in, std::ostream& out)
    : in_(in), out_(out), board_(), options_(), searcher_(), book_() {}

Uci::~Uci() { stop_search_and_wait(); }

void Uci::send(const std::string& text) {
  std::lock_guard<std::mutex> lock(out_mutex_);
  out_ << text << '\n';
  out_.flush();
}

void Uci::wait_for_search() {
  if (worker_.joinable()) worker_.join();
  search_active_.store(false, std::memory_order_release);
}

void Uci::stop_search() {
  stop_.store(true, std::memory_order_relaxed);
}

void Uci::stop_search_and_wait() {
  stop_.store(true, std::memory_order_relaxed);
  if (worker_.joinable()) worker_.join();
  search_active_.store(false, std::memory_order_release);
  stop_.store(false, std::memory_order_relaxed);
}

void Uci::print_handshake() {
  std::ostringstream os;
  os << "id name " << kEngineName << ' ' << kEngineVersion << '\n'
     << "id author " << kEngineAuthor << '\n'
     << "option name Level type spin default " << kDefaultLevel << " min "
     << kMinLevel << " max " << kMaxLevel << '\n'
     << "option name Style type combo default " << style_name(Style::Balanced)
     << " var Balanced var Solid var Aggressive\n"
     << "option name Hash type spin default " << kDefaultHashMb << " min "
     << kMinHashMb << " max " << kMaxHashMb << '\n'
     << "option name MoveOverhead type spin default " << kDefaultMoveOverheadMs
     << " min " << kMinMoveOverheadMs << " max " << kMaxMoveOverheadMs << '\n'
     << "option name OwnBook type check default true\n"
     << "option name Seed type spin default 0 min 0 max " << kMaxSeed << '\n'
     << "uciok";
  send(os.str());
}

void Uci::handle_setoption(const std::vector<std::string>& tokens) {
  if (tokens.size() < 3 || lower_ascii(tokens[1]) != "name") return;

  std::size_t value_pos = tokens.size();
  for (std::size_t i = 2; i < tokens.size(); ++i) {
    if (lower_ascii(tokens[i]) == "value") {
      value_pos = i;
      break;
    }
  }

  const std::string name = lower_ascii(join_tokens(tokens, 2, value_pos));
  const std::string value =
      value_pos < tokens.size()
          ? lower_ascii(join_tokens(tokens, value_pos + 1, tokens.size()))
          : std::string();

  long long number = 0;
  if (name == "level") {
    if (parse_nonnegative_int(value, number) && number >= kMinLevel &&
        number <= kMaxLevel) {
      options_.level = static_cast<int>(number);
    }
  } else if (name == "style") {
    if (value == "balanced") {
      options_.style = Style::Balanced;
    } else if (value == "solid") {
      options_.style = Style::Solid;
    } else if (value == "aggressive") {
      options_.style = Style::Aggressive;
    }
  } else if (name == "hash") {
    if (parse_nonnegative_int(value, number) && number >= kMinHashMb &&
        number <= kMaxHashMb) {
      const int mb = static_cast<int>(number);
      if (mb != options_.hash_mb) {
        stop_search_and_wait();
        options_.hash_mb = mb;
        searcher_.set_hash_mb(mb);
      }
    }
  } else if (name == "moveoverhead") {
    if (parse_nonnegative_int(value, number) && number >= kMinMoveOverheadMs &&
        number <= kMaxMoveOverheadMs) {
      options_.move_overhead_ms = static_cast<int>(number);
    }
  } else if (name == "ownbook") {
    if (value == "true") {
      options_.own_book = true;
    } else if (value == "false") {
      options_.own_book = false;
    }
  } else if (name == "seed") {
    if (parse_nonnegative_int(value, number) && number >= 0 &&
        number <= kMaxSeed) {
      options_.seed = number;
    }
  }
}

void Uci::handle_position(const std::vector<std::string>& tokens) {
  if (tokens.size() < 2) return;
  stop_search_and_wait();

  Board next;
  std::size_t idx = 2;
  const std::string kind = lower_ascii(tokens[1]);

  if (kind == "startpos") {
    next.set_startpos();
  } else if (kind == "fen") {
    std::size_t fen_end = 2;
    while (fen_end < tokens.size() && lower_ascii(tokens[fen_end]) != "moves") {
      ++fen_end;
    }
    const std::size_t fields = fen_end - 2;
    if (fields < 4 || fields > 6) return;
    const std::string fen = join_tokens(tokens, 2, fen_end);
    if (!next.set_fen(fen)) return;
    idx = fen_end;
  } else {
    return;
  }

  if (idx < tokens.size() && lower_ascii(tokens[idx]) == "moves") {
    ++idx;
    for (; idx < tokens.size(); ++idx) {
      Move move;
      // Stop at the first illegal or malformed move, keeping the legal prefix.
      if (!parse_uci_move(next, tokens[idx], move)) break;
      next.make_move(move);
    }
  }

  board_ = std::move(next);
}

void Uci::handle_go(const std::vector<std::string>& tokens) {
  if (search_active_.load(std::memory_order_acquire)) {
    if (!stop_.load(std::memory_order_relaxed)) return;
    stop_search_and_wait();
  }
  if (worker_.joinable()) worker_.join();

  MoveList legal;
  generate_legal_moves(board_, legal);
  if (legal.empty()) {
    send("bestmove 0000");
    return;
  }

  SearchLimits limits;
  TimeLimits time;
  time.move_overhead_ms = options_.move_overhead_ms;
  bool has_time_field = false;

  for (std::size_t i = 1; i < tokens.size();) {
    const std::string token = lower_ascii(tokens[i]);
    if (token == "depth") {
      long long value = 0;
      if (i + 1 < tokens.size() &&
          parse_nonnegative_int(tokens[i + 1], value) && value > 0) {
        limits.depth = static_cast<int>(std::min<long long>(value, kMaxDepthLimit));
      }
      i += 2;
    } else if (token == "nodes") {
      long long value = 0;
      if (i + 1 < tokens.size() &&
          parse_nonnegative_int(tokens[i + 1], value) && value > 0) {
        limits.nodes = static_cast<uint64_t>(value);
      }
      i += 2;
    } else if (token == "movetime") {
      long long value = 0;
      if (i + 1 < tokens.size() &&
          parse_nonnegative_int(tokens[i + 1], value)) {
        time.movetime_ms = std::min(value, kMaxParsedTimeMs);
        has_time_field = true;
      }
      i += 2;
    } else if (token == "wtime" || token == "btime" || token == "winc" ||
               token == "binc") {
      long long value = 0;
      if (i + 1 < tokens.size() &&
          parse_nonnegative_int(tokens[i + 1], value)) {
        value = std::min(value, kMaxParsedTimeMs);
        if (token == "wtime") {
          time.wtime_ms = value;
        } else if (token == "btime") {
          time.btime_ms = value;
        } else if (token == "winc") {
          time.winc_ms = value;
        } else {
          time.binc_ms = value;
        }
        has_time_field = true;
      }
      i += 2;
    } else if (token == "movestogo") {
      long long value = 0;
      if (i + 1 < tokens.size() &&
          parse_nonnegative_int(tokens[i + 1], value) && value > 0) {
        time.movestogo = static_cast<int>(std::min<long long>(value, 1000));
        has_time_field = true;
      }
      i += 2;
    } else if (token == "infinite") {
      limits.infinite = true;
      ++i;
    } else if (token == "searchmoves") {
      ++i;
      while (i < tokens.size()) {
        Move move;
        if (!parse_uci_move(board_, tokens[i], move)) break;
        limits.search_moves.push_back(move);
        ++i;
      }
    } else {
      ++i;
    }
  }

  // Snapshot all session options for this search and decision. The worker
  // never reads options_ directly, so later setoption calls cannot race.
  const Options opts = options_;
  const LevelPreset& preset = level_preset(opts.level);
  const bool white_to_move = board_.side_to_move() == WHITE;

  // Instant reply for forced moves (but `infinite` must wait for stop).
  if (legal.count == 1 && !limits.infinite) {
    send("bestmove " + move_to_uci(legal[0]));
    return;
  }

  // A budget exists only when `go` supplied a time field and we know either
  // movetime or our own clock. This is equivalent to calling
  // compute_time_budget() up front, but avoids touching the board until a book
  // miss actually needs complexity/time estimates.
  const long long own_clock =
      white_to_move ? time.wtime_ms : time.btime_ms;
  const bool has_clock_budget =
      has_time_field && !limits.infinite &&
      (time.movetime_ms >= 0 || own_clock >= 0);

  // Opening book: instant weighted reply for clocked, unrestricted `go`.
  const bool book_allowed = opts.own_book && has_clock_budget &&
                            limits.depth == 0 && limits.nodes == 0 &&
                            limits.search_moves.empty();
  if (book_allowed) {
    const uint64_t book_seed = derive_seed(opts.seed, board_);
    Rng rng(book_seed);
    const Move book_move = book_.choose_move(board_, rng);
    if (!book_move.is_none()) {
      if (debug_) {
        SelectionDecision book_decision;
        book_decision.move = book_move;
        book_decision.level = opts.level;
        book_decision.style = opts.style;
        book_decision.book = true;
        book_decision.rng_seed = book_seed;
        SelectionCandidate chosen;
        chosen.move = book_move;
        chosen.chosen = true;
        chosen.probability = 1.0;
        book_decision.candidates.push_back(chosen);
        book_decision.chosen_index = 0;
        send(format_decision(book_decision));
      }
      send("bestmove " + move_to_uci(book_move));
      return;
    }
  }

  double pressure = 0.0;
  if (has_clock_budget) {
    const double pre_complexity = estimate_pre_search_complexity(board_);
    TimeOptions time_options;
    time_options.factor = preset.time_factor;
    time_options.complexity = pre_complexity;
    const TimeBudget budget =
        compute_time_budget(white_to_move, time, time_options);
    limits.soft_time_ms = budget.soft_ms;
    limits.hard_time_ms = budget.hard_ms;
    if (budget.soft_ms >= 0 || budget.hard_ms >= 0) {
      pressure = compute_time_pressure(white_to_move, time);
    }
  }

  // Level depth cap applies only when a real limit exists; `go infinite` and
  // a plain `go` (searcher default depth 6) are left untouched.
  if (!limits.infinite) {
    const bool has_real_limit = limits.depth > 0 || limits.nodes > 0 ||
                                limits.soft_time_ms >= 0 ||
                                limits.hard_time_ms >= 0;
    if (has_real_limit) {
      limits.depth = limits.depth > 0
                         ? std::min(limits.depth, preset.max_depth)
                         : preset.max_depth;
    }
  }

  const bool debug = debug_;
  stop_.store(false, std::memory_order_relaxed);
  auto run_search = [this, limits, opts, debug, pressure]() {
    const auto on_info = [this](const SearchInfo& info) {
      send(format_info(info));
    };
    const SearchResult result = searcher_.search(board_, limits, stop_, on_info);
    SelectionContext context;
    context.level = opts.level;
    context.style = opts.style;
    context.seed = opts.seed;
    context.time_pressure = pressure;
    const SelectionDecision decision = select_move(board_, result, context);
    // Mark the search finished before the final output becomes visible. A GUI
    // that sends the next `go` immediately after reading `bestmove` must not
    // observe an active worker and drop the command. handle_go() joins this
    // (still-finishing) thread before starting the next search, preserving
    // output order.
    search_active_.store(false, std::memory_order_release);
    if (debug) send(format_decision(decision));
    if (decision.move.is_none()) {
      send("bestmove 0000");
    } else {
      send("bestmove " + move_to_uci(decision.move));
    }
  };
  search_active_.store(true, std::memory_order_release);
  // A zero budget means the clock is at (or below) the reserve floor: reply on
  // the main thread so an instant depth-1 cutoff cannot be delayed by worker
  // scheduling. The stop check still fires after at most 64 nodes.
  if (!limits.infinite && limits.soft_time_ms == 0 && limits.hard_time_ms == 0) {
    run_search();
    return;
  }
  worker_ = std::thread(std::move(run_search));
}

void Uci::handle_line(const std::string& line) {
  const std::vector<std::string> tokens = tokenize(line);
  if (tokens.empty()) return;

  const std::string command = lower_ascii(tokens[0]);
  if (command == "uci") {
    print_handshake();
  } else if (command == "isready") {
    send("readyok");
  } else if (command == "setoption") {
    handle_setoption(tokens);
  } else if (command == "ucinewgame") {
    stop_search_and_wait();
    board_.set_startpos();
    searcher_.clear();
  } else if (command == "position") {
    handle_position(tokens);
  } else if (command == "go") {
    handle_go(tokens);
  } else if (command == "stop") {
    stop_search();
  } else if (command == "debug") {
    if (tokens.size() >= 2) {
      const std::string mode = lower_ascii(tokens[1]);
      if (mode == "on") {
        debug_ = true;
      } else if (mode == "off") {
        debug_ = false;
      }
    }
  } else if (command == "quit") {
    stop_search_and_wait();
    quit_ = true;
  }
  // ponderhit and unknown commands are ignored defensively.
}

void Uci::run() {
  std::string line;
  while (!quit_ && std::getline(in_, line)) {
    handle_line(line);
  }
}

}  // namespace nesolagus
