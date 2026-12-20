#pragma once

#include <exception>
#include <iostream>
#include <stdexcept>
#include <string>
#include <utility>

namespace sakura::testing {

class TestFailure : public std::runtime_error {
 public:
  using std::runtime_error::runtime_error;
};

inline void check(bool condition, const char* expression, const char* file, int line) {
  if (!condition) {
    throw TestFailure(std::string(file) + ":" + std::to_string(line) + ": check failed: " + expression);
  }
}

template <typename Function>
void run_test(const char* name, Function&& function, int& failures) {
  try {
    std::forward<Function>(function)();
    std::cout << "[PASS] " << name << '\n';
  } catch (const std::exception& error) {
    ++failures;
    std::cerr << "[FAIL] " << name << ": " << error.what() << '\n';
  } catch (...) {
    ++failures;
    std::cerr << "[FAIL] " << name << ": unknown exception\n";
  }
}

}  // namespace sakura::testing

#define SAKURA_CHECK(expression) \
  ::sakura::testing::check(static_cast<bool>(expression), #expression, __FILE__, __LINE__)
