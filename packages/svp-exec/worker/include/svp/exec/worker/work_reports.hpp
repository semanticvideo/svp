#pragma once

// A worker's WORKING reports in one coordinator session
// (transfer_messages.hpp, protocol 1.4): while a Scope is held, the
// session's writer gets a WORKING frame every `interval`, so the coordinator
// waiting for the session's next answer can tell a worker at its own work
// from a frozen one (stall_limits.hpp). The reports come from a thread of
// their own: a process that freezes stops sending them, and work that takes
// long does not. No report is written once its Scope has ended, so every
// report reaches the coordinator before the answer that follows the work.

#include "svp/exec/frame_stream.hpp"

#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <mutex>
#include <thread>

namespace svp::exec::worker {

class WorkReports {
 public:
  WorkReports(FrameWriter& writer, std::chrono::milliseconds interval);
  // Stops the reports; nothing is written after this returns.
  ~WorkReports();
  WorkReports(const WorkReports&) = delete;
  WorkReports& operator=(const WorkReports&) = delete;

  // Reports while held. One at a time.
  class Scope {
   public:
    // Null: nothing is reported (a coordinator older than protocol 1.4).
    explicit Scope(WorkReports* reports);
    // Returns once no report is being written.
    ~Scope();
    Scope(const Scope&) = delete;
    Scope& operator=(const Scope&) = delete;

   private:
    WorkReports* reports_;
  };

 private:
  void report();

  FrameWriter& writer_;
  const std::chrono::milliseconds interval_;
  std::mutex mutex_;
  std::condition_variable changed_;
  bool stop_ = false;
  bool working_ = false;
  std::uint64_t scope_ = 0;
  std::thread reporter_;
};

}  // namespace svp::exec::worker
