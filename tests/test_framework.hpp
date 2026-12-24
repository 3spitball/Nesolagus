#pragma once

#include <cstring>
#include <exception>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

namespace nesolagus::test {

struct Failure {
  std::string message;
};

struct TestCase {
  const char* name;
  void (*function)();
};

inline std::vector<TestCase>& registry() {
  static std::vector<TestCase> tests;
  return tests;
}

struct Registrar {
  Registrar(const char* name, void (*function)()) {
    registry().push_back({name, function});
  }
};

inline std::string describe(const std::string& value) { return "\"" + value + "\""; }
inline std::string describe(const char* value) {
  return std::string("\"") + (value != nullptr ? value : "") + "\"";
}
template <typename T>
inline std::string describe(const T& value) {
  std::ostringstream os;
  os << value;
  return os.str();
}

inline int run_all(const char* filter) {
  int passed = 0;
  int failed = 0;
  int filtered = 0;
  for (const TestCase& test : registry()) {
    if (filter != nullptr && filter[0] != '\0' &&
        std::strstr(test.name, filter) == nullptr) {
      ++filtered;
      continue;
    }
    try {
      test.function();
      ++passed;
      std::cout << "[PASS] " << test.name << '\n';
    } catch (const Failure& failure) {
      ++failed;
      std::cout << "[FAIL] " << test.name << ": " << failure.message << '\n';
    } catch (const std::exception& ex) {
      ++failed;
      std::cout << "[FAIL] " << test.name << ": unexpected exception: " << ex.what()
                << '\n';
    } catch (...) {
      ++failed;
      std::cout << "[FAIL] " << test.name << ": unknown exception\n";
    }
  }
  std::cout << (failed == 0 ? "OK" : "FAILED") << " - " << passed
            << " passed, " << failed << " failed";
  if (filtered > 0) std::cout << ", " << filtered << " filtered out";
  std::cout << '\n';
  return failed == 0 ? 0 : 1;
}

}  // namespace nesolagus::test

#define TEST(name)                                                       \
  static void name();                                                    \
  static const ::nesolagus::test::Registrar name##_registrar(#name,      \
                                                             &name);     \
  static void name()

#define CHECK(condition)                                                 \
  do {                                                                   \
    if (!(condition)) {                                                  \
      throw ::nesolagus::test::Failure{                                  \
          std::string("CHECK failed: ") + #condition + " at " + __FILE__ \
          + ":" + std::to_string(__LINE__)};                             \
    }                                                                    \
  } while (false)

#define CHECK_EQ(actual, expected)                                       \
  do {                                                                   \
    const auto actual_value_ = (actual);                                 \
    const auto expected_value_ = (expected);                             \
    if (!(actual_value_ == expected_value_)) {                           \
      throw ::nesolagus::test::Failure{                                  \
          std::string("CHECK_EQ(" #actual ", " #expected ") failed at ") \
          + __FILE__ + ":" + std::to_string(__LINE__) +                  \
          "\n  actual:   " + ::nesolagus::test::describe(actual_value_)  \
          + "\n  expected: " + ::nesolagus::test::describe(expected_value_)}; \
    }                                                                    \
  } while (false)
