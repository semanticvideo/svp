#pragma once

// One progress stage (build_progress.hpp) for a stretch of work that would
// otherwise run with no stage open, so a `--progress json` reader always sees
// what the build is doing. The stage opens at most once and closes at most
// once, and it never stays open: leaving the scope fails a stage still open.

#include "svp/builder/build_progress.hpp"
#include "svp/exec/cancellation_token.hpp"

#include <cstdint>
#include <string>

namespace svp::builder {

// The stage `stage` on `sink`:
//   - open(message): stage_started, the first time only;
//   - progress(current, total, unit): stage_progress while open;
//   - complete(message): stage_completed while open, or stage_failed when
//     the cancellation token is requested;
//   - fail(why): stage_failed while open;
//   - the destructor: stage_failed for a stage still open (the work threw,
//     or returned without closing it), naming cancellation when the build
//     was cancelled.
// Nothing is emitted before open() or after the stage has closed, and a
// null `sink` emits nothing at all. Use each scope from one thread.
// Exceptions from the sink are ignored.
class ProgressStageScope {
 public:
  ProgressStageScope(BuildProgressSink* sink, ProgressStageId stage,
                     const svp::exec::CancellationToken* cancellation = nullptr);
  ~ProgressStageScope();
  ProgressStageScope(const ProgressStageScope&) = delete;
  ProgressStageScope& operator=(const ProgressStageScope&) = delete;

  void open(const std::string& message = "");
  void progress(std::uint64_t current, std::uint64_t total, const std::string& unit);
  void complete(const std::string& message = "");
  void fail(const std::string& why);
  [[nodiscard]] bool is_open() const;

 private:
  void emit(const ProgressEvent& event);
  void close(const ProgressEvent& last);
  [[nodiscard]] bool cancelled() const noexcept;

  BuildProgressSink* sink_;
  ProgressStageId stage_;
  const svp::exec::CancellationToken* cancellation_;
  bool opened_ = false;
  bool closed_ = false;
};

}  // namespace svp::builder
