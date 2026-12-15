#include "temporary_path.hpp"

#include <chrono>
#include <random>
#include <sstream>
#include <stdexcept>
#include <string>

namespace svp::validation {
namespace {

// The names are random, so a clash is already unlikely; a few retries keep a
// crowded temporary directory from failing a validation.
constexpr int kTemporaryNameAttempts = 32;

}  // namespace

std::filesystem::path unique_temporary_path(std::string_view name_prefix,
                                            std::string_view extension) {
  const auto base = std::filesystem::temp_directory_path();
  std::random_device random;
  const auto ticks = std::chrono::steady_clock::now().time_since_epoch().count();

  for (int attempt = 0; attempt < kTemporaryNameAttempts; ++attempt) {
    std::ostringstream name;
    name << name_prefix << ticks << "-" << random() << "-" << attempt << extension;
    auto path = base / name.str();
    if (!std::filesystem::exists(path)) {
      return path;
    }
  }

  throw std::runtime_error("could not allocate a temporary path for " +
                           std::string{name_prefix} + "*" + std::string{extension});
}

}  // namespace svp::validation
