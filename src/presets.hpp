#pragma once

namespace nesolagus {

inline constexpr const char* kEngineName = "Nesolagus";
inline constexpr const char* kEngineVersion = "0.1.0";
inline constexpr const char* kEngineAuthor = "Nesolagus developers";

// ---------------------------------------------------------------------------
// Confirmed v1 targets and UCI option defaults (see docs/DESIGN.md).
// Levels 1..8 target roughly 800..1900 estimated Elo, default level 6.
// ---------------------------------------------------------------------------

inline constexpr int kMinLevel = 1;
inline constexpr int kMaxLevel = 8;
inline constexpr int kDefaultLevel = 6;

inline constexpr int kMinHashMb = 4;
inline constexpr int kMaxHashMb = 64;
inline constexpr int kDefaultHashMb = 16;

inline constexpr int kMinMoveOverheadMs = 0;
inline constexpr int kMaxMoveOverheadMs = 5000;
inline constexpr int kDefaultMoveOverheadMs = 30;

inline constexpr long long kMaxSeed = 2147483647LL;

enum class Style { Balanced, Solid, Aggressive };

inline constexpr const char* style_name(Style style) {
  switch (style) {
    case Style::Balanced:
      return "Balanced";
    case Style::Solid:
      return "Solid";
    case Style::Aggressive:
      return "Aggressive";
  }
  return "Balanced";
}

// Tunable subset that distinguishes the eight levels. Only parameters change
// between levels; the selection code path is identical. Higher levels search
// deeper and longer, shortlist fewer moves, sample with a lower temperature,
// add less noise, and blunder less often and less severely.
struct LevelPreset {
  int max_depth;              // depth cap when a real `go` limit exists
  double time_factor;         // fraction of the clock budget used
  int shortlist_margin_cp;    // perceived-score margin kept for softmax
  double temperature_cp;      // softmax temperature in centipawns
  double noise_cp;            // base perceived-score noise standard deviation
  double mistake_prob;        // base mistake-channel probability
  int mistake_severity_cp;    // largest allowed drop below the best deep score
};

inline constexpr int kLevelCount = kMaxLevel - kMinLevel + 1;

inline constexpr LevelPreset kLevelPresets[kLevelCount] = {
    // max_depth, time, margin, temp, noise, mistake, severity
    {2, 0.45, 180, 140.0, 90.0, 0.300, 300},   // Level 1
    {3, 0.55, 155, 115.0, 75.0, 0.240, 260},   // Level 2
    {4, 0.65, 130, 95.0, 62.0, 0.180, 225},    // Level 3
    {5, 0.75, 110, 78.0, 50.0, 0.135, 190},    // Level 4
    {6, 0.88, 90, 62.0, 40.0, 0.095, 155},     // Level 5
    {8, 1.00, 72, 48.0, 30.0, 0.065, 125},     // Level 6 (default)
    {10, 1.12, 58, 36.0, 22.0, 0.040, 95},     // Level 7
    {12, 1.25, 45, 26.0, 15.0, 0.022, 70},     // Level 8
};

inline const LevelPreset& level_preset(int level) {
  if (level < kMinLevel) level = kMinLevel;
  if (level > kMaxLevel) level = kMaxLevel;
  return kLevelPresets[level - kMinLevel];
}

// Runtime-configurable UCI options. All options are active from Phase 3:
// Hash and MoveOverhead feed search/time management; Level, Style, OwnBook
// and Seed feed book lookup and move selection.
struct Options {
  int level = kDefaultLevel;
  Style style = Style::Balanced;
  int hash_mb = kDefaultHashMb;
  int move_overhead_ms = kDefaultMoveOverheadMs;
  bool own_book = true;
  long long seed = 0;  // 0 = varied, nonzero = deterministic with fixed depth/nodes
};

}  // namespace nesolagus
