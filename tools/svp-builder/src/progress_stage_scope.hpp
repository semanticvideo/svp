#pragma once

// One progress stage (build_progress.hpp) for a stretch of work that would
// otherwise run with no stage open, so a `--progress json` reader always sees
// what the build is doing. The stage opens at most once and closes at most
// once, and it never stays open: leaving the scope fails a stage still open.

#include "svp/builder/build_progress.hpp"

#include <cstdint>
#include <functional>
#include <mutex>
#include <string>

namespace svp::builder {

// The stage `stage` on `sink`:
//   - open(message): stage_started, the first time only;
//   - progress(current, total, unit): stage_progress while open;
//   - complete(message): stage_completed while open, or stage_failed when
//     the `cancelled` hook says the build was cancelled;
//   - fail(why): stage_failed while open;
//   - the destructor: stage_failed for a stage still open (the work threw,
//     or returned without closing it), naming cancellation when the build
//     was cancelled.
// Nothing is emitted before open() or after the stage has closed, and a
// null `sink` emits nothing at all. Thread-safe: each event is emitted under
// one lock, so they reach `sink` in order. Nothing here passes on what the
// sink or the hook throws.
class ProgressStageScope {
 public:
  ProgressStageScope(BuildProgressSink* sink, ProgressStageId stage,
                     std::function<bool()> cancelled = {});
  ~ProgressStageScope();
  ProgressStageScope(const ProgressStageScope&) = delete;
  ProgressStageScope& operator=(const ProgressStageScope&) = delete;

  void open(const std::string& message = "");
  void progress(std::uint64_t current, std::uint64_t total, const std::string& unit);
  void complete(const std::string& message = "");
  void fail(const std::string& why);
  [[nodiscard]] bool is_open() const;

 private:
  void emit_locked(const ProgressEvent& event);
  void close_locked(const ProgressEvent& last);
  [[nodiscard]] bool cancelled_locked();

  BuildProgressSink* sink_;
  ProgressStageId stage_;
  std::function<bool()> cancelled_;
  mutable std::mutex mutex_;
  bool opened_ = false;
  bool closed_ = false;
};

}  // namespace svp::builder
