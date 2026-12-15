#pragma once

// A shell command with two output streams: its stdout and its descriptor
// kSecondOutputDescriptor. popen gives only the first.

#include <string>

namespace svp::vision::detail {

// The descriptor the command writes its second output to.
inline constexpr int kSecondOutputDescriptor = 3;

class TwoOutputCommand {
 public:
  // Starts `command` with /bin/sh, in place of the shell. Its stdin is
  // empty. Throws std::runtime_error with the reason when it cannot start.
  explicit TwoOutputCommand(const std::string& command);
  // Stops the command when wait() was not called.
  ~TwoOutputCommand();
  TwoOutputCommand(const TwoOutputCommand&) = delete;
  TwoOutputCommand& operator=(const TwoOutputCommand&) = delete;

  // Fill `bytes` from one output; false when it ends first. Each output may
  // be read from its own thread. Both must be read, or closed, for the
  // command to finish.
  [[nodiscard]] bool read_first(void* bytes, std::size_t size);
  [[nodiscard]] bool read_second(void* bytes, std::size_t size);
  void close_second();

  // Ends the command at once, so both outputs end. Call wait() after.
  void stop();

  // Closes both outputs and waits; true when the command exited with 0.
  [[nodiscard]] bool wait();

 private:
  int first_ = -1;
  int second_ = -1;
  int pid_ = -1;
};

}  // namespace svp::vision::detail
