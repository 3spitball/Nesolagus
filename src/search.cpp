#include "search.hpp"

#include <algorithm>
#include <chrono>
#include <limits>
#include <thread>

#include "eval.hpp"
#include "movegen.hpp"

namespace nesolagus {
namespace {

constexpr int kInfinity = 32000;
constexpr int kDefaultGoDepth = 6;
constexpr int kMaxSearchDepth = 64;

constexpr int kOrderValue[6] = {100, 320, 330, 500, 900, 10000};

constexpr int kTtMoveScore = 10000000;
constexpr int kCaptureScore = 2000000;
constexpr int kPromotionScore = 1500000;
constexpr int kKillerScore1 = 900000;
constexpr int kKillerScore2 = 800000;
constexpr int kHistoryCap = 650000;
constexpr int kDeltaMargin = 200;

long long elapsed_since(std::chrono::steady_clock::time_point start) {
  return std::chrono::duration_cast<std::chrono::milliseconds>(
             std::chrono::steady_clock::now() - start)
      .count();
}

}  // namespace

int mate_distance_moves(int score) {
  if (score > kMateThreshold) {
    const int plies = kMateScore - score;
    return (plies + 1) / 2;
  }
  if (score < -kMateThreshold) {
    const int plies = kMateScore + score;
    return -((plies + 1) / 2);
  }
  return 0;
}

Searcher::Searcher() : history_(2 * 128 * 128, 0) {
  set_hash_mb(kDefaultHashMb);
  for (auto& killer : killers_) {
    killer[0] = Move::none();
    killer[1] = Move::none();
  }
}

void Searcher::set_hash_mb(int mb) {
  mb = std::max(kMinHashMb, std::min(kMaxHashMb, mb));
  hash_mb_ = mb;
  const std::size_t bytes = static_cast<std::size_t>(mb) * 1024 * 1024;
  std::size_t entries = 1;
  while (entries * 2 * sizeof(TTEntry) <= bytes) entries *= 2;
  std::vector<TTEntry> fresh(entries);
  tt_.swap(fresh);
  tt_mask_ = entries - 1;
  generation_ = 0;
}

void Searcher::clear() {
  std::fill(tt_.begin(), tt_.end(), TTEntry{});
  std::fill(history_.begin(), history_.end(), 0);
  for (auto& killer : killers_) {
    killer[0] = Move::none();
    killer[1] = Move::none();
  }
  generation_ = 0;
}

bool Searcher::check_stop() {
  if (stopped_) return true;
  if (stop_flag_->load(std::memory_order_relaxed)) {
    stopped_ = true;
    return true;
  }
  if (node_limit_ > 0 && nodes_ >= node_limit_) {
    stopped_ = true;
    return true;
  }
  ++nodes_;
  if (has_deadline_ && (nodes_ & 63u) == 0) {
    if (std::chrono::steady_clock::now() >= deadline_) {
      stopped_ = true;
      deadline_stop_ = true;
      return true;
    }
  }
  return false;
}

bool Searcher::tt_probe(uint64_t key, int depth, int ply, int alpha, int beta,
                        Move& move, int& score) {
  if (tt_.empty()) return false;
  const TTEntry& entry = tt_[key & tt_mask_];
  if (entry.key != key) return false;
  move = entry.move;
  if (entry.depth < depth) return false;
  int value = entry.score;
  if (value > kMateThreshold) {
    value -= ply;
  } else if (value < -kMateThreshold) {
    value += ply;
  }
  if (entry.bound == BOUND_EXACT) {
    score = value;
    return true;
  }
  if (entry.bound == BOUND_LOWER && value >= beta) {
    score = value;
    return true;
  }
  if (entry.bound == BOUND_UPPER && value <= alpha) {
    score = value;
    return true;
  }
  return false;
}

void Searcher::tt_store(uint64_t key, int depth, int ply, int score,
                        Bound bound, Move move) {
  if (tt_.empty() || key == 0) return;
  int stored = score;
  if (stored > kMateThreshold) {
    stored += ply;
  } else if (stored < -kMateThreshold) {
    stored -= ply;
  }
  stored = std::max(-kInfinity, std::min(kInfinity, stored));

  TTEntry& entry = tt_[key & tt_mask_];
  if (entry.key == key) {
    if (depth >= entry.depth || entry.generation != generation_) {
      entry.score = static_cast<int16_t>(stored);
      entry.depth = static_cast<int16_t>(depth);
      entry.bound = static_cast<uint8_t>(bound);
      entry.generation = generation_;
      if (!move.is_none()) entry.move = move;
    }
  } else if (entry.key == 0 || entry.generation != generation_ ||
             depth >= entry.depth) {
    entry.key = key;
    entry.score = static_cast<int16_t>(stored);
    entry.depth = static_cast<int16_t>(depth);
    entry.bound = static_cast<uint8_t>(bound);
    entry.generation = generation_;
    entry.move = move;
  }
}

int Searcher::score_move(const Board& board, Move move, Move tt_move,
                         int ply) const {
  if (move == tt_move) return kTtMoveScore;

  int score = 0;
  const bool capture = move.flag() == Move::EN_PASSANT ||
                       board.piece_at(move.to()) != NO_PIECE;
  if (capture) {
    const Piece victim = move.flag() == Move::EN_PASSANT
                             ? make_piece(opposite(board.side_to_move()), PAWN)
                             : board.piece_at(move.to());
    const Piece attacker = board.piece_at(move.from());
    score += kCaptureScore + kOrderValue[piece_type(victim)] * 16 -
             kOrderValue[piece_type(attacker)];
  }
  if (move.flag() == Move::PROMOTION) {
    score += kPromotionScore + kOrderValue[move.promotion()];
  }
  if (score != 0) return score;

  if (ply <= kMaxPly) {
    if (killers_[ply][0] == move) return kKillerScore1;
    if (killers_[ply][1] == move) return kKillerScore2;
  }
  const int index = static_cast<int>(board.side_to_move()) * 128 * 128 +
                    move.from() * 128 + move.to();
  return std::min(history_[index], kHistoryCap);
}

void Searcher::record_killer(Move move, int ply) {
  if (ply > kMaxPly) return;
  if (killers_[ply][0] != move) {
    killers_[ply][1] = killers_[ply][0];
    killers_[ply][0] = move;
  }
}

void Searcher::update_history(Color color, Move move, int bonus, bool quiet) {
  if (!quiet) return;
  const int index = static_cast<int>(color) * 128 * 128 + move.from() * 128 +
                    move.to();
  int& value = history_[index];
  value += bonus;
  if (value > kHistoryCap) value = kHistoryCap;
  if (value < 0) value = 0;
}

int Searcher::qsearch(Board& board, int alpha, int beta, int ply) {
  pv_len_[ply] = 0;
  if (check_stop()) return 0;
  if (ply >= kMaxPly) return evaluate(board);
  if (ply > seldepth_) seldepth_ = ply;

  if (board.is_insufficient_material()) return 0;
  const bool in_check = board.in_check();
  if (board.halfmove_clock() >= 100) {
    if (!in_check || has_any_legal_move(board)) return 0;
    return -kMateScore + ply;
  }
  if (ply > 0 && board.halfmove_clock() >= 4 && board.has_repetition()) {
    return 0;
  }

  const Color us = board.side_to_move();
  int best_score;
  if (!in_check) {
    const int stand_pat = evaluate(board);
    if (stand_pat >= beta) {
      // A stalemated side has no quiet or capture move and scores exactly 0,
      // not a stand-pat cutoff.
      return has_any_legal_move(board) ? stand_pat : 0;
    }
    if (stand_pat > alpha) alpha = stand_pat;
    best_score = stand_pat;
  } else {
    best_score = -kInfinity;
  }

  MoveList moves;
  generate_pseudo_legal(board, moves,
                        in_check ? GenType::All : GenType::Captures);
  int scores[MoveList::kMaxMoves];
  for (int i = 0; i < moves.count; ++i) {
    scores[i] = score_move(board, moves[i], Move::none(), ply);
  }

  int legal_count = 0;
  for (int i = 0; i < moves.count; ++i) {
    int best_idx = i;
    for (int j = i + 1; j < moves.count; ++j) {
      if (scores[j] > scores[best_idx]) best_idx = j;
    }
    if (best_idx != i) {
      std::swap(moves.moves[i], moves.moves[best_idx]);
      std::swap(scores[i], scores[best_idx]);
    }

    const Move move = moves.moves[i];
    const bool capture = move.flag() == Move::EN_PASSANT ||
                         board.piece_at(move.to()) != NO_PIECE;
    if (!in_check) {
      int gain = 0;
      if (capture) {
        const Piece victim =
            move.flag() == Move::EN_PASSANT
                ? make_piece(opposite(us), PAWN)
                : board.piece_at(move.to());
        gain += kOrderValue[piece_type(victim)];
      }
      if (move.flag() == Move::PROMOTION) {
        gain += kOrderValue[move.promotion()] - kOrderValue[PAWN];
      }
      if (best_score + gain + kDeltaMargin <= alpha) continue;
    }

    board.make_move(move);
    if (board.in_check(us)) {
      board.unmake_move(move);
      continue;
    }
    ++legal_count;
    const int score = -qsearch(board, -beta, -alpha, ply + 1);
    board.unmake_move(move);
    if (stopped_) return 0;

    if (score > best_score) {
      best_score = score;
      if (score > alpha) {
        alpha = score;
        pv_table_[ply][ply] = move;
        pv_len_[ply] = 1;
        if (alpha >= beta) break;
      }
    }
  }

  if (in_check && legal_count == 0) return -kMateScore + ply;
  if (!in_check && legal_count == 0 && !has_any_legal_move(board)) return 0;
  return best_score;
}

int Searcher::negamax(Board& board, int depth, int alpha, int beta, int ply) {
  pv_len_[ply] = 0;
  if (check_stop()) return 0;
  if (ply >= kMaxPly) return evaluate(board);
  if (ply > seldepth_) seldepth_ = ply;

  const bool in_check = board.in_check();
  if (ply > 0) {
    if (board.is_insufficient_material()) return 0;
    if (board.halfmove_clock() >= 100) {
      if (!in_check || has_any_legal_move(board)) return 0;
      return -kMateScore + ply;
    }
    if (board.halfmove_clock() >= 4 && board.has_repetition()) return 0;
  }

  if (in_check && ply + 1 < kMaxPly) ++depth;
  if (depth <= 0) return qsearch(board, alpha, beta, ply);

  // Mate-distance pruning.
  alpha = std::max(alpha, -kMateScore + ply);
  beta = std::min(beta, kMateScore - ply - 1);
  if (alpha >= beta) return alpha;

  // Transposition entries carry no halfmove-clock context, so skip them near
  // the fifty-move boundary where otherwise identical positions can score
  // differently as draws.
  const bool use_tt = board.halfmove_clock() < 80;
  Move tt_move = Move::none();
  int tt_score = 0;
  if (use_tt && tt_probe(board.key(), depth, ply, alpha, beta, tt_move, tt_score)) {
    return tt_score;
  }

  const int alpha_orig = alpha;
  const Color us = board.side_to_move();
  int best_score = -kInfinity;
  Move best_move = Move::none();
  int legal_count = 0;

  MoveList moves;
  generate_pseudo_legal(board, moves, GenType::All);
  int scores[MoveList::kMaxMoves];
  for (int i = 0; i < moves.count; ++i) {
    scores[i] = score_move(board, moves[i], tt_move, ply);
  }

  for (int i = 0; i < moves.count; ++i) {
    int best_idx = i;
    for (int j = i + 1; j < moves.count; ++j) {
      if (scores[j] > scores[best_idx]) best_idx = j;
    }
    if (best_idx != i) {
      std::swap(moves.moves[i], moves.moves[best_idx]);
      std::swap(scores[i], scores[best_idx]);
    }

    const Move move = moves.moves[i];
    const bool capture = move.flag() == Move::EN_PASSANT ||
                         board.piece_at(move.to()) != NO_PIECE;
    const bool quiet = !capture && move.flag() != Move::PROMOTION;

    board.make_move(move);
    if (board.in_check(us)) {
      board.unmake_move(move);
      continue;
    }
    ++legal_count;

    int score;
    if (legal_count == 1) {
      score = -negamax(board, depth - 1, -beta, -alpha, ply + 1);
    } else {
      score = -negamax(board, depth - 1, -alpha - 1, -alpha, ply + 1);
      if (score > alpha && score < beta && !stopped_) {
        score = -negamax(board, depth - 1, -beta, -alpha, ply + 1);
      }
    }
    board.unmake_move(move);
    if (stopped_) return 0;

    if (score > best_score) {
      best_score = score;
      best_move = move;
      if (score > alpha) {
        alpha = score;
        pv_table_[ply][ply] = move;
        const int child_len = pv_len_[ply + 1];
        for (int k = 0; k < child_len; ++k) {
          pv_table_[ply][ply + 1 + k] = pv_table_[ply + 1][ply + 1 + k];
        }
        pv_len_[ply] = child_len + 1;
        if (alpha >= beta) {
          if (quiet) {
            record_killer(move, ply);
            update_history(us, move, depth * depth, true);
          }
          break;
        }
      }
    }
  }

  if (legal_count == 0) {
    return in_check ? -kMateScore + ply : 0;
  }

  Bound bound = BOUND_EXACT;
  if (best_score <= alpha_orig) {
    bound = BOUND_UPPER;
  } else if (best_score >= beta) {
    bound = BOUND_LOWER;
  }
  if (use_tt) tt_store(board.key(), depth, ply, best_score, bound, best_move);
  return best_score;
}

SearchResult Searcher::search(
    Board& board, const SearchLimits& limits, const std::atomic<bool>& stop,
    const std::function<void(const SearchInfo&)>& on_info) {
  SearchResult result;
  stop_flag_ = &stop;
  start_ = std::chrono::steady_clock::now();
  nodes_ = 0;
  seldepth_ = 0;
  stopped_ = false;
  deadline_stop_ = false;
  infinite_ = limits.infinite;
  node_limit_ = limits.infinite ? 0 : limits.nodes;
  has_deadline_ = !limits.infinite && limits.hard_time_ms >= 0;
  if (has_deadline_) {
    deadline_ = start_ + std::chrono::milliseconds(limits.hard_time_ms);
  }

  generation_ = static_cast<uint8_t>(generation_ + 1);
  std::fill(history_.begin(), history_.end(), 0);
  for (auto& killer : killers_) {
    killer[0] = Move::none();
    killer[1] = Move::none();
  }

  MoveList legal;
  generate_legal_moves(board, legal);
  if (legal.empty()) {
    result.time_ms = elapsed_since(start_);
    result.nodes = nodes_;
    return result;
  }

  std::vector<RootMove> root;
  if (!limits.search_moves.empty()) {
    for (const Move& move : legal) {
      for (const Move& wanted : limits.search_moves) {
        if (move == wanted) {
          root.push_back({move, 0});
          break;
        }
      }
    }
  }
  if (root.empty()) {
    for (const Move& move : legal) root.push_back({move, 0});
  }

  Move tt_move = Move::none();
  int unused_score = 0;
  if (board.halfmove_clock() < 80) {
    tt_probe(board.key(), 0, 0, 0, 0, tt_move, unused_score);
  }
  if (!tt_move.is_none()) {
    for (std::size_t i = 0; i < root.size(); ++i) {
      if (root[i].move == tt_move) {
        std::swap(root[0], root[i]);
        break;
      }
    }
  }
  result.best_move = root[0].move;

  // `infinite` dominates every other limit: search until `stop` is raised,
  // ignoring depth, nodes, and time fields that may share the `go` line.
  int max_depth = kMaxSearchDepth;
  if (!limits.infinite) {
    if (limits.depth > 0) {
      max_depth = std::min(limits.depth, kMaxSearchDepth);
    } else if (limits.nodes == 0 && limits.soft_time_ms < 0 &&
               limits.hard_time_ms < 0) {
      max_depth = std::min(max_depth, kDefaultGoDepth);
    }
  }

  int last_completed_depth = 0;
  for (int depth = 1; depth <= max_depth; ++depth) {
    if (!limits.infinite && limits.soft_time_ms >= 0 &&
        last_completed_depth > 0 &&
        elapsed_since(start_) >= limits.soft_time_ms) {
      break;
    }

    int iteration_best = 0;
    int iteration_score = -kInfinity;
    std::vector<Move> iteration_pv;

    std::size_t completed_roots = 0;
    for (std::size_t i = 0; i < root.size(); ++i) {
      const Move move = root[i].move;
      board.make_move(move);
      // Every root move is scored with an open window so the selection layer
      // gets real deep/shallow diagnostics for all candidates (a PVS null
      // window only yields bounds and breaks down near mate scores).
      // Alpha-beta/PVS still applies inside each subtree.
      const int score = -negamax(board, depth - 1, -kInfinity, kInfinity, 1);
      board.unmake_move(move);
      if (stopped_) break;
      completed_roots = i + 1;
      root[i].score = score;
      if (depth <= 2) {
        root[i].shallow_score = score;
        root[i].shallow_depth = depth;
      }

      if (score > iteration_score) {
        iteration_score = score;
        iteration_best = static_cast<int>(i);
        iteration_pv.clear();
        iteration_pv.push_back(move);
        const int child_len = pv_len_[1];
        for (int k = 0; k < child_len; ++k) {
          iteration_pv.push_back(pv_table_[1][1 + k]);
        }
      }
    }

    if (stopped_) {
      // In clock mode a long depth-1 search can be interrupted mid-iteration.
      // Keep the root moves that were fully scored (with real search scores)
      // rather than discarding the whole iteration and falling back. Fixed
      // depth/nodes/movetime searches keep the old all-or-nothing contract.
      if (depth == 1 && limits.keep_partial_first && deadline_stop_ &&
          completed_roots > 0) {
        const std::size_t count = completed_roots;
        std::stable_sort(root.begin(), root.begin() + count,
                         [](const RootMove& a, const RootMove& b) {
                           return a.score > b.score;
                         });
        last_completed_depth = 1;
        result.best_move = root[0].move;
        result.score = root[0].score;
        result.depth = 1;
        result.seldepth = seldepth_;
        result.nodes = nodes_;
        result.time_ms = elapsed_since(start_);
        result.pv = {root[0].move};
        result.iteration_scores.push_back(root[0].score);
        result.candidates.clear();
        result.candidates.reserve(count);
        for (std::size_t i = 0; i < count; ++i) {
          const RootMove& rm = root[i];
          RootCandidate candidate;
          candidate.move = rm.move;
          candidate.score = rm.score;
          candidate.shallow_score =
              rm.shallow_depth > 0 ? rm.shallow_score : rm.score;
          candidate.shallow_depth = rm.shallow_depth;
          candidate.depth = 1;
          result.candidates.push_back(candidate);
        }
      }
      break;
    }

    last_completed_depth = depth;
    result.best_move = root[static_cast<std::size_t>(iteration_best)].move;
    result.score = iteration_score;
    result.depth = depth;
    result.seldepth = seldepth_;
    result.nodes = nodes_;
    result.time_ms = elapsed_since(start_);
    result.pv = iteration_pv;

    std::stable_sort(root.begin(), root.end(),
                     [](const RootMove& a, const RootMove& b) {
                       return a.score > b.score;
                     });

    result.iteration_scores.push_back(iteration_score);
    result.candidates.clear();
    result.candidates.reserve(root.size());
    for (const RootMove& rm : root) {
      RootCandidate candidate;
      candidate.move = rm.move;
      candidate.score = rm.score;
      candidate.shallow_score =
          rm.shallow_depth > 0 ? rm.shallow_score : rm.score;
      candidate.shallow_depth = rm.shallow_depth;
      candidate.depth = depth;
      result.candidates.push_back(candidate);
    }

    if (on_info) {
      SearchInfo info;
      info.depth = depth;
      info.seldepth = seldepth_;
      info.score = iteration_score;
      info.nodes = nodes_;
      info.time_ms = result.time_ms;
      info.pv = iteration_pv;
      on_info(info);
    }
  }

  if (infinite_ && !stopped_) {
    while (!stop.load(std::memory_order_relaxed)) {
      std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    stopped_ = true;
  }

  result.time_ms = elapsed_since(start_);
  result.nodes = nodes_;
  result.seldepth = seldepth_;
  result.stopped = stopped_;
  if (result.best_move.is_none() && !root.empty()) {
    result.best_move = root[0].move;
  }
  return result;
}

}  // namespace nesolagus
