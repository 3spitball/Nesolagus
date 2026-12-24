#include "select.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <iomanip>
#include <numeric>
#include <random>
#include <sstream>

#include "eval.hpp"
#include "movegen.hpp"

namespace nesolagus {
namespace {

constexpr double kTwoPi = 6.28318530717958647692;
constexpr int kStyleClampCp = 60;

struct TacticalStats {
  int legal = 0;
  int captures = 0;
  int checks = 0;
};

TacticalStats scan_tactics(const Board& source) {
  TacticalStats stats;
  Board board = source;
  MoveList pseudo;
  generate_pseudo_legal(board, pseudo, GenType::All);
  const Color us = board.side_to_move();
  for (const Move& move : pseudo) {
    const bool capture = move.flag() == Move::EN_PASSANT ||
                         board.piece_at(move.to()) != NO_PIECE ||
                         move.flag() == Move::PROMOTION;
    board.make_move(move);
    if (board.in_check(us)) {
      board.unmake_move(move);
      continue;
    }
    ++stats.legal;
    const bool gives_check = board.in_check();
    board.unmake_move(move);
    if (capture) ++stats.captures;
    if (gives_check) ++stats.checks;
  }
  return stats;
}

double clamp01(double value) {
  if (!(value > 0.0)) return 0.0;
  if (value > 1.0) return 1.0;
  return value;
}

int round_clamp(long value, int low, int high) {
  if (value < low) return low;
  if (value > high) return high;
  return static_cast<int>(value);
}

int clamp_cp(double value) {
  return round_clamp(std::lround(value), -kStyleClampCp, kStyleClampCp);
}

// Evaluation term from `us`'s point of view (EvalBreakdown MG terms are White
// perspective).
int for_color(int white_perspective, Color us) {
  return us == WHITE ? white_perspective : -white_perspective;
}

int ring_attacks(const Board& board, Square king, Color by) {
  int attacks = 0;
  for (int df = -1; df <= 1; ++df) {
    for (int dr = -1; dr <= 1; ++dr) {
      if (df == 0 && dr == 0) continue;
      const Square sq = king + df + dr * 16;
      if (!on_board(sq)) continue;
      if (board.is_attacked(sq, by)) ++attacks;
    }
  }
  return attacks;
}

std::string move_text(Move move) {
  return move.is_none() ? std::string("0000") : move_to_uci(move);
}

int style_bias_with_before(Board& board, Move move, Style style,
                           const EvalBreakdown& before) {
  if (style == Style::Balanced) return 0;

  const Color us = board.side_to_move();
  const Color them = opposite(us);
  const Piece moving = board.piece_at(move.from());
  const PieceType moving_type = piece_type(moving);
  const bool is_capture = move.flag() == Move::EN_PASSANT ||
                          board.piece_at(move.to()) != NO_PIECE;
  const bool is_castle = move.flag() == Move::CASTLING;
  const int to_relative_rank =
      us == WHITE ? rank_of(move.to()) : 7 - rank_of(move.to());

  board.make_move(move);
  const bool gives_check = board.in_check();
  const int attacks = ring_attacks(board, board.king_square(them), us);
  EvalBreakdown after;
  evaluate(board, &after);
  board.unmake_move(move);

  const int d_material =
      for_color(after.material.mg, us) - for_color(before.material.mg, us);
  const int d_pawns =
      for_color(after.pawns.mg, us) - for_color(before.pawns.mg, us);
  const int d_king_safety =
      for_color(after.king_safety.mg, us) -
      for_color(before.king_safety.mg, us);
  const int d_mobility =
      for_color(after.mobility.mg, us) - for_color(before.mobility.mg, us);
  const int d_bishop_pair =
      for_color(after.bishop_pair.mg, us) -
      for_color(before.bishop_pair.mg, us);

  double bias = 0.0;
  if (style == Style::Solid) {
    // Material safety, trades, structure, and king safety.
    bias += 0.15 * d_material;
    bias += 0.25 * d_pawns;
    bias += 0.22 * d_king_safety;
    bias += 0.15 * d_bishop_pair;
    if (is_capture) bias += 5.0;
    if (is_castle) bias += 8.0;
  } else {
    // Initiative, piece activity, king attacks, and pawn advances.
    bias += 0.22 * d_mobility;
    bias += 0.22 * d_king_safety;
    bias += 0.12 * d_pawns;
    if (gives_check) bias += 12.0;
    if (is_capture) bias += 2.0;
    if (moving_type == PAWN) {
      if (to_relative_rank >= 3) bias += 4.0;
      if (to_relative_rank >= 4) bias += 4.0;
      if (to_relative_rank >= 5) bias += 4.0;
    }
    bias += 3.0 * attacks;
  }
  return clamp_cp(bias);
}

}  // namespace

uint64_t Rng::next_u64() {
  state_ += 0x9E3779B97F4A7C15ULL;
  uint64_t z = state_;
  z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
  z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
  return z ^ (z >> 31);
}

double Rng::uniform01() {
  return static_cast<double>(next_u64() >> 11) *
         (1.0 / 9007199254740992.0);  // 2^53
}

double Rng::gaussian() {
  if (has_spare_) {
    has_spare_ = false;
    return spare_;
  }
  double u1 = uniform01();
  if (u1 < 1e-12) u1 = 1e-12;
  const double u2 = uniform01();
  const double radius = std::sqrt(-2.0 * std::log(u1));
  const double angle = kTwoPi * u2;
  spare_ = radius * std::sin(angle);
  has_spare_ = true;
  return radius * std::cos(angle);
}

uint64_t mix_seed(uint64_t seed, uint64_t value) {
  uint64_t z = seed ^ (value + 0x9E3779B97F4A7C15ULL + (seed << 6) + (seed >> 2));
  z ^= z >> 33;
  z *= 0xFF51AFD7ED558CCDULL;
  z ^= z >> 33;
  z *= 0xC4CEB9FE1A85EC53ULL;
  z ^= z >> 33;
  return z;
}

uint64_t derive_seed(long long seed_option, const Board& board) {
  if (seed_option != 0) {
    return mix_seed(static_cast<uint64_t>(seed_option),
                    mix_seed(board.key(), 0x9E3779B97F4A7C15ULL));
  }
  static std::atomic<uint64_t> counter{0};
  uint64_t entropy = static_cast<uint64_t>(
      std::chrono::high_resolution_clock::now().time_since_epoch().count());
  try {
    std::random_device device;
    entropy ^= static_cast<uint64_t>(device()) << 32;
    entropy ^= static_cast<uint64_t>(device());
  } catch (...) {
    // Fall back to clock + counter below when random_device is unavailable.
  }
  const uint64_t sequence = counter.fetch_add(1, std::memory_order_relaxed);
  return mix_seed(entropy, mix_seed(sequence, 0xD1B54A32D192ED03ULL));
}

double estimate_pre_search_complexity(const Board& source) {
  const TacticalStats stats = scan_tactics(source);
  if (stats.legal <= 1) return 0.0;
  const double move_term = clamp01((stats.legal - 8) / 24.0);
  const double tactical_term = clamp01((stats.captures + stats.checks) / 6.0);
  const double check_term = source.in_check() ? 1.0 : 0.0;
  return clamp01(0.30 * move_term + 0.45 * tactical_term + 0.25 * check_term);
}

double estimate_complexity(const Board& source,
                           const std::vector<RootCandidate>& candidates,
                           const std::vector<int>& iteration_scores) {
  const TacticalStats stats = scan_tactics(source);
  if (stats.legal <= 1 && candidates.size() <= 1) return 0.0;

  const double move_term = clamp01((stats.legal - 8) / 24.0);
  const double tactical_term = clamp01((stats.captures + stats.checks) / 6.0);

  double gap_term = 0.0;
  if (candidates.size() >= 2) {
    const long gap =
        std::labs(static_cast<long>(candidates[0].score) - candidates[1].score);
    gap_term = 1.0 - clamp01(static_cast<double>(gap) / 200.0);
  }

  int max_swing = 0;
  for (std::size_t i = 1; i < iteration_scores.size(); ++i) {
    const int swing =
        std::abs(iteration_scores[i] - iteration_scores[i - 1]);
    max_swing = std::max(max_swing, swing);
  }
  const double swing_term = clamp01(max_swing / 150.0);
  const double check_term = source.in_check() ? 1.0 : 0.0;

  return clamp01(0.22 * move_term + 0.28 * tactical_term + 0.22 * gap_term +
                 0.18 * swing_term + 0.10 * check_term);
}

int estimate_style_bias(Board& board, Move move, Style style) {
  if (style == Style::Balanced) return 0;
  EvalBreakdown before;
  evaluate(board, &before);
  return style_bias_with_before(board, move, style, before);
}

SelectionDecision select_move(const Board& board, const SearchResult& result,
                              const SelectionContext& context) {
  SelectionDecision decision;
  decision.level = std::max(kMinLevel, std::min(kMaxLevel, context.level));
  decision.style = context.style;
  decision.time_pressure = clamp01(context.time_pressure);
  decision.rng_seed = derive_seed(context.seed, board);
  const LevelPreset& preset = level_preset(decision.level);

  if (result.candidates.empty()) {
    // No iteration completed (e.g. stop before depth 1). Keep the searcher's
    // legal root fallback; never sample uniformly among legal moves.
    decision.fallback = true;
    decision.move = result.best_move;
    if (!decision.move.is_none()) {
      SelectionCandidate candidate;
      candidate.move = decision.move;
      candidate.deep_score = result.score;
      candidate.probability = 1.0;
      candidate.chosen = true;
      decision.candidates.push_back(candidate);
      decision.chosen_index = 0;
    }
    return decision;
  }

  Rng rng(decision.rng_seed);
  Board work = board;
  decision.candidates.reserve(result.candidates.size());
  for (const RootCandidate& root : result.candidates) {
    SelectionCandidate candidate;
    candidate.move = root.move;
    candidate.deep_score = root.score;
    candidate.shallow_score = root.shallow_score;
    decision.candidates.push_back(candidate);
  }

  decision.complexity =
      estimate_complexity(board, result.candidates, result.iteration_scores);
  const double pressure = decision.time_pressure;
  const double complexity = decision.complexity;
  const std::size_t count = decision.candidates.size();

  // Forced mates stay forced: restrict to the shortest winning mates, add no
  // noise, and skip the mistake channel.
  const int best_deep = decision.candidates[0].deep_score;
  const bool mate_lock = best_deep > kMateThreshold;
  decision.mate_lock = mate_lock;

  decision.noise_sd_cp =
      mate_lock ? 0.0
                : preset.noise_cp * (0.70 + 0.60 * complexity) *
                      (1.0 + 0.80 * pressure);

  EvalBreakdown before;
  if (decision.style != Style::Balanced) evaluate(work, &before);
  for (SelectionCandidate& candidate : decision.candidates) {
    candidate.style_bias =
        style_bias_with_before(work, candidate.move, decision.style, before);
    double z = 0.0;
    if (!mate_lock) {
      z = std::max(-2.5, std::min(2.5, rng.gaussian()));
    }
    candidate.noise = static_cast<int>(std::lround(z * decision.noise_sd_cp));
    candidate.perceived =
        candidate.deep_score + candidate.style_bias + candidate.noise;
  }

  double temperature = preset.temperature_cp *
                       (0.80 + 0.40 * complexity) *
                       (1.0 + 0.75 * pressure);
  if (mate_lock) temperature = std::min(temperature, 4.0);
  decision.temperature_cp = std::max(1.0, temperature);
  decision.mistake_severity_cp = preset.mistake_severity_cp;
  decision.mistake_prob =
      mate_lock ? 0.0
                : std::min(0.75, preset.mistake_prob *
                                     (0.60 + 0.80 * complexity) *
                                     (1.0 + 0.60 * pressure));

  std::vector<int> order(count);
  std::iota(order.begin(), order.end(), 0);
  std::stable_sort(order.begin(), order.end(), [&](int a, int b) {
    if (decision.candidates[a].perceived != decision.candidates[b].perceived) {
      return decision.candidates[a].perceived >
             decision.candidates[b].perceived;
    }
    return decision.candidates[a].deep_score >
           decision.candidates[b].deep_score;
  });

  std::vector<int> shortlist;
  if (mate_lock) {
    const int best_mate = mate_distance_moves(best_deep);
    for (std::size_t i = 0; i < count; ++i) {
      const int score = decision.candidates[i].deep_score;
      if (score > kMateThreshold && mate_distance_moves(score) == best_mate) {
        shortlist.push_back(static_cast<int>(i));
      }
    }
  } else {
    const int best_perceived = decision.candidates[order[0]].perceived;
    for (int index : order) {
      if (best_perceived - decision.candidates[index].perceived <=
          preset.shortlist_margin_cp) {
        shortlist.push_back(index);
      } else {
        break;
      }
    }
  }
  if (shortlist.empty()) shortlist.push_back(order[0]);
  for (int index : shortlist) decision.candidates[index].shortlisted = true;

  // Temptation pool: non-best moves inside the severity bound whose shallow
  // score (or noisy/style-blended perceived score) made them look better.
  std::vector<int> temptation;
  std::vector<double> temptation_score(count, 0.0);
  if (!mate_lock && count >= 2) {
    for (std::size_t i = 0; i < count; ++i) {
      SelectionCandidate& candidate = decision.candidates[i];
      const int loss = best_deep - candidate.deep_score;
      if (loss <= 0 || loss > decision.mistake_severity_cp) continue;
      double shallow_bonus = 0.0;
      if (!is_mate_score(candidate.shallow_score) &&
          !is_mate_score(candidate.deep_score)) {
        shallow_bonus = static_cast<double>(
            std::max(0, std::min(candidate.shallow_score - candidate.deep_score,
                                 decision.mistake_severity_cp)));
      }
      candidate.tempting = true;
      temptation_score[i] = candidate.perceived + shallow_bonus;
      temptation.push_back(static_cast<int>(i));
    }
  }

  const double mistake_roll = rng.uniform01();
  const bool use_temptation =
      !temptation.empty() && mistake_roll < decision.mistake_prob;

  std::vector<int> active;
  std::vector<double> active_scores(count, 0.0);
  if (use_temptation) {
    active = temptation;
    for (int index : active) active_scores[index] = temptation_score[index];
    decision.temperature_cp = std::max(1.0, decision.temperature_cp * 1.25);
  } else {
    active = shortlist;
    for (int index : active)
      active_scores[index] = decision.candidates[index].perceived;
  }

  double max_score = active_scores[active[0]];
  for (int index : active) max_score = std::max(max_score, active_scores[index]);
  std::vector<double> weights(count, 0.0);
  double total_weight = 0.0;
  for (int index : active) {
    const double weight = std::exp(
        (active_scores[index] - max_score) / decision.temperature_cp);
    weights[index] = weight;
    total_weight += weight;
  }
  if (!(total_weight > 0.0)) {
    weights[active[0]] = 1.0;
    total_weight = 1.0;
  }
  for (int index : active) {
    decision.candidates[index].probability = weights[index] / total_weight;
  }

  const double pick = rng.uniform01() * total_weight;
  double cumulative = 0.0;
  int chosen = active.back();
  for (int index : active) {
    cumulative += weights[index];
    if (pick < cumulative) {
      chosen = index;
      break;
    }
  }

  decision.mistake_taken = use_temptation;
  decision.chosen_index = chosen;
  decision.move = decision.candidates[chosen].move;
  decision.candidates[chosen].chosen = true;
  return decision;
}

std::string format_decision(const SelectionDecision& d) {
  std::ostringstream os;
  os << "info string decision move=" << move_text(d.move) << " best="
     << (d.candidates.empty() ? std::string("none")
                              : move_text(d.candidates[0].move))
     << " level=" << d.level << " style=" << style_name(d.style)
     << std::fixed << std::setprecision(3) << " complexity=" << d.complexity
     << " pressure=" << d.time_pressure << std::setprecision(1)
     << " noise_sd=" << d.noise_sd_cp << std::setprecision(1)
     << " temp=" << d.temperature_cp << std::setprecision(3)
     << " mistake_p=" << d.mistake_prob
     << " severity=" << d.mistake_severity_cp
     << " mistake=" << (d.mistake_taken ? 1 : 0)
     << " mate_lock=" << (d.mate_lock ? 1 : 0)
     << " fallback=" << (d.fallback ? 1 : 0) << " book=" << (d.book ? 1 : 0)
     << " rng=" << d.rng_seed;

  int shortlisted = 0;
  for (const SelectionCandidate& candidate : d.candidates) {
    if (candidate.shortlisted) ++shortlisted;
  }
  os << " shortlist=" << shortlisted << " candidates=[";
  for (std::size_t i = 0; i < d.candidates.size(); ++i) {
    const SelectionCandidate& candidate = d.candidates[i];
    if (i > 0) os << ';';
    std::string flags;
    if (candidate.shortlisted) flags += 'S';
    if (candidate.tempting) flags += 'T';
    if (candidate.chosen) flags += 'C';
    if (flags.empty()) flags = "-";
    os << move_text(candidate.move) << ':' << candidate.deep_score << ','
       << candidate.shallow_score << ',' << candidate.style_bias << ','
       << candidate.noise << ',' << candidate.perceived << ','
       << std::setprecision(3) << candidate.probability << ',' << flags;
  }
  os << ']';
  return os.str();
}

}  // namespace nesolagus
