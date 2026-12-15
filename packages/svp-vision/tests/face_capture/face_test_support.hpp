#pragma once

#include <exception>
#include <functional>
#include <iostream>
#include <stdexcept>
#include <string>

namespace face_test {

inline void require(bool condition, const std::string& what) {
  if (!condition) throw std::runtime_error(what);
}

// Whether `action` throws an `Error`, or something derived from it.
template <typename Error>
[[nodiscard]] bool rejects(const std::function<void()>& action) {
  try {
    action();
  } catch (const Error&) {
    return true;
  }
  return false;
}

inline int run(const std::function<void()>& tests) {
  try {
    tests();
  } catch (const std::exception& error) {
    std::cerr << "FAILED: " << error.what() << '\n';
    return 1;
  }
  return 0;
}

}  // namespace face_test
