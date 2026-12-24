#include <iostream>
#include <string>

#include "uci.hpp"
#include "version.hpp"

namespace {

void print_usage(std::ostream& out) {
  out << "Usage: nesolagus [--version] [--help]\n"
      << "\n"
      << "With no arguments, starts a UCI chess engine session reading commands\n"
      << "from standard input and writing responses to standard output.\n";
}

}  // namespace

int main(int argc, char** argv) {
  for (int i = 1; i < argc; ++i) {
    const std::string arg = argv[i];
    if (arg == "--version" || arg == "-v") {
      std::cout << nesolagus::kEngineName << ' ' << nesolagus::kEngineVersion
                << '\n';
      return 0;
    }
    if (arg == "--help" || arg == "-h") {
      print_usage(std::cout);
      return 0;
    }
    std::cerr << "Unknown argument: " << arg << "\n";
    print_usage(std::cerr);
    return 2;
  }

  std::ios::sync_with_stdio(false);
  std::cin.tie(nullptr);

  nesolagus::Uci uci(std::cin, std::cout);
  uci.run();
  return 0;
}
