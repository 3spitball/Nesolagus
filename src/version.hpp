#pragma once

// Single source of truth for the engine identity and release version.
// CMakeLists.txt, tools/package_release.py, and the CI workflows read
// kEngineVersion from this file; bin/version tests assert that UCI
// `id name` and `--version` match it.
namespace nesolagus {

inline constexpr const char* kEngineName = "Nesolagus";
inline constexpr const char* kEngineVersion = "1.0.1";
inline constexpr const char* kEngineAuthor = "Nesolagus developers";

}  // namespace nesolagus
