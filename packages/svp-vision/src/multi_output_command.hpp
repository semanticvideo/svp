#pragma once

// A shell command with several output streams: its stdout and any number of
// further descriptors. popen gives only the first.

#include <cstddef>
#include <string>
#include <vector>

namespace svp::vision::detail {

// The descriptor the command writes output `index` to: 0 is its stdout, and
// the others follow stderr.
[[nodiscard]] constexpr int output_descriptor(std::size_t index) {
  return index == 0 ? 1 : static_cast<int>(index) + 2;
}

class MultiOutputCommand {
 public:
  // Starts `command` with /bin/sh, in place of the shell, with `outputs`
  // streams in all. Its stdin is empty. Throws std::runtime_error with the
  // reason when it cannot start.
  MultiOutputCommand(const std::string& command, std::size_t outputs);
  // Stops the command when wait() was not called.
  ~MultiOutputCommand();
  MultiOutputCommand(const MultiOutputCommand&) = delete;
  MultiOutputCommand& operator=(const MultiOutputCommand&) = delete;

  // Fills `bytes` from one output and returns how many it got: fewer than
  // `size` when the output ends first. Each output may be read from its own
  // thread. All must be read, or closed, for the command to finish.
  [[nodiscard]] std::size_t read(std::size_t output, void* bytes, std::size_t size);
  // Everything left in each of `outputs`, read as it comes, so the command
  // never waits for one of them while another is read.
  [[nodiscard]] std::vector<std::string> read_all(const std::vector<std::size_t>& outputs);
  void close(std::size_t output);

  // Ends the command at once, so every output ends. Call wait() after.
  void stop();

  // Closes every output and waits for the command's exit code, or 128 plus
  // the signal that ended it.
  [[nodiscard]] int wait();

 private:
  std::vector<int> descriptors_;
  int pid_ = -1;
};

}  // namespace svp::vision::detail
