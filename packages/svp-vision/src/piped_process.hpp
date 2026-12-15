#pragma once

#include <cstdint>
#include <filesystem>
#include <span>
#include <string>
#include <vector>

namespace svp::vision {

struct PipedProcessResult {
  // The exit status, or 128 plus the signal that ended the process.
  int exit_code = 0;
  std::vector<std::uint8_t> output;
  // The start of what it wrote to standard error.
  std::string errors;
};

// Runs a program without a shell, gives it `input` piece by piece on standard
// input, and returns what it wrote. A path without a slash is looked up in
// PATH. Input and output move at the same time, so neither side can wait for
// the other forever, and a program that stops reading early is no error here.
// The process has ended and is cleaned up when this returns or throws. Throws
// std::runtime_error when it cannot be started or talked to.
[[nodiscard]] PipedProcessResult run_piped_process(
    const std::filesystem::path& executable, const std::vector<std::string>& arguments,
    std::span<const std::span<const std::uint8_t>> input);

}  // namespace svp::vision
