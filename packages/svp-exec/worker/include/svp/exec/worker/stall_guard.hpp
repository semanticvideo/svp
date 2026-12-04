#pragma once

// A time limit on each frame read or write over one connection
// (stall_limits.hpp): once a read or write has waited longer than the limit,
// the connection is cut (`cut`, which cancels its stream so the blocked call
// returns), and that call throws WorkerError(io) saying the peer stalled.
// Time between calls is not counted, nor time while a Pause is held. One
// read or write at a time; `cut` may run on the guard's own thread.

#include "svp/exec/frame.hpp"
#include "svp/exec/frame_stream.hpp"

#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <thread>

namespace svp::exec::worker {

class StallGuard {
 public:
  // `peer` names the other side in the error ("the worker").
  StallGuard(std::chrono::milliseconds limit, std::function<void()> cut, std::string peer);
  // Stops the watch; `cut` is never called after this returns.
  ~StallGuard();
  StallGuard(const StallGuard&) = delete;
  StallGuard& operator=(const StallGuard&) = delete;

  [[nodiscard]] std::optional<Frame> read(FrameReader& reader);
  void write(FrameWriter& writer, const Frame& frame);

  // While one is held, reads and writes are not timed: a wait for the peer's
  // own work, which grows with the data, from a peer that does not report
  // it (stall_limits.hpp).
  class Pause {
   public:
    explicit Pause(StallGuard& guard);
    ~Pause();
    Pause(const Pause&) = delete;
    Pause& operator=(const Pause&) = delete;

   private:
    StallGuard& guard_;
  };

  // The connection was cut.
  [[nodiscard]] bool stalled() const;

 private:
  void begin();
  void end();
  [[noreturn]] void throw_stalled() const;
  void watch();

  const std::chrono::milliseconds limit_;
  const std::function<void()> cut_;
  const std::string peer_;
  mutable std::mutex mutex_;
  std::condition_variable changed_;
  bool stop_ = false;
  bool armed_ = false;
  bool stalled_ = false;
  int paused_ = 0;
  std::uint64_t call_ = 0;
  std::chrono::steady_clock::time_point deadline_;
  std::thread watcher_;
};

}  // namespace svp::exec::worker
