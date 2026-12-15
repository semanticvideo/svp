#include "supply_progress.hpp"

#include "build_ended_message.hpp"

#include "svp/exec/message_type.hpp"

#include <algorithm>
#include <utility>
#include <variant>

namespace svp::builder::workers {

BlobBytesCountingWriter::BlobBytesCountingWriter(
    svp::exec::FrameWriter& inner, std::vector<svp::exec::worker::BlobRef> counted,
    std::function<void(std::uint64_t)> on_bytes)
    : inner_(inner), counted_(std::move(counted)), on_bytes_(std::move(on_bytes)) {}

void BlobBytesCountingWriter::write(const svp::exec::Frame& frame) {
  inner_.write(frame);
  if (frame.type != svp::exec::MessageType::blob_put || frame.payloads.size() != 1) {
    return;
  }
  // The frame has gone out: neither reading its header back nor reporting
  // its bytes may fail the transfer.
  try {
    const svp::exec::worker::BlobPut put = svp::exec::worker::blob_put_from_frame(frame);
    const auto* chunk = std::get_if<svp::exec::worker::BlobChunk>(&put);
    if (chunk != nullptr &&
        std::find(counted_.begin(), counted_.end(), chunk->blob) != counted_.end()) {
      on_bytes_(frame.payloads.front().size());
    }
  } catch (...) {
  }
}

WorkerSupplyProgress::WorkerSupplyProgress(BuildProgressSink& sink,
                                           std::uint64_t bytes_per_worker, std::size_t workers,
                                           Hooks hooks)
    : WorkerSupplyProgress(sink, bytes_per_worker, workers, workers, std::move(hooks)) {}

WorkerSupplyProgress::WorkerSupplyProgress(BuildProgressSink& sink,
                                           std::uint64_t bytes_per_worker, std::size_t workers,
                                           std::size_t expected, Hooks hooks)
    : sink_(sink),
      bytes_per_worker_(bytes_per_worker),
      total_(bytes_per_worker * std::min(expected, workers)),
      hooks_(std::move(hooks)),
      settled_(workers, 0),
      begun_(workers, false),
      ended_(workers, false),
      expected_(std::min(expected, workers)),
      begun_count_(expected_) {
  // Counted here, before any worker's thread can report.
  std::fill_n(begun_.begin(), begun_count_, true);
  if (!hooks_.cancelled) {
    hooks_.cancelled = [] { return false; };
  }
  if (!hooks_.now) {
    hooks_.now = [] { return Clock::now(); };
  }
}

void WorkerSupplyProgress::start() {
  const std::lock_guard<std::mutex> lock(mutex_);
  if (started_ || closed_ || begun_count_ == 0) {
    return;
  }
  started_ = true;
  emit_locked(make_stage_started(ProgressStageId::worker_supply,
                                 std::to_string(begun_count_) + " worker(s)"));
}

void WorkerSupplyProgress::begin(std::size_t worker) {
  const std::lock_guard<std::mutex> lock(mutex_);
  if (!open_locked() || worker >= begun_.size() || begun_[worker]) {
    return;
  }
  begun_[worker] = true;
  ++begun_count_;
  total_ += bytes_per_worker_;
  emit_progress_locked(false);
}

void WorkerSupplyProgress::sent(std::size_t worker, std::uint64_t bytes) {
  const std::lock_guard<std::mutex> lock(mutex_);
  if (!open_locked() || !counting_locked(worker)) {
    return;
  }
  const std::uint64_t settled = std::min(bytes_per_worker_, settled_[worker] + bytes);
  current_ += settled - settled_[worker];
  settled_[worker] = settled;
  emit_progress_locked(true);
}

void WorkerSupplyProgress::supply_ended(std::size_t worker, bool supplied) {
  const std::lock_guard<std::mutex> lock(mutex_);
  if (!open_locked() || !counting_locked(worker)) {
    return;
  }
  ended_[worker] = true;
  current_ += bytes_per_worker_ - settled_[worker];
  settled_[worker] = bytes_per_worker_;
  ++ended_count_;
  if (supplied) {
    ++supplied_count_;
  }
  emit_progress_locked(false);
  close_if_done_locked();
}

void WorkerSupplyProgress::close_if_done_locked() {
  if (ended_count_ < begun_count_) {
    return;
  }
  // Under a cap, a worker that was not supplied may still be replaced: wait
  // for that replacement to begin, unless the workers counted from the
  // start were all supplied (the cap is met; the stage closes at the last
  // supply's end, as without a cap) or none will begin.
  if (expected_ < settled_.size() && supplied_count_ < expected_ && !no_more_workers_) {
    return;
  }
  const std::string summary = std::to_string(supplied_count_) + " of " +
                              std::to_string(begun_count_) + " worker(s) supplied";
  bool cancelled = false;
  try {
    cancelled = hooks_.cancelled();
  } catch (...) {
  }
  if (cancelled) {
    close_locked(make_stage_failed(ProgressStageId::worker_supply,
                                   std::string(kBuildEndedBeforeReady) + "; " + summary));
  } else if (supplied_count_ == 0) {
    close_locked(make_stage_failed(ProgressStageId::worker_supply, summary));
  } else {
    close_locked(make_stage_completed(ProgressStageId::worker_supply, summary));
  }
}

void WorkerSupplyProgress::no_more_workers() {
  const std::lock_guard<std::mutex> lock(mutex_);
  if (!open_locked()) {
    return;
  }
  no_more_workers_ = true;
  close_if_done_locked();
}

void WorkerSupplyProgress::abandon(const std::string& why) {
  const std::lock_guard<std::mutex> lock(mutex_);
  if (!open_locked()) {
    closed_ = true;
    return;
  }
  close_locked(make_stage_failed(ProgressStageId::worker_supply, why));
}

void WorkerSupplyProgress::emit_locked(const ProgressEvent& event) {
  try {
    sink_.emit(event);
  } catch (...) {
    // Progress is never a reason for a supply, or the build, to fail.
  }
}

void WorkerSupplyProgress::emit_progress_locked(bool throttled) {
  if (emitted_progress_ && current_ == last_emitted_ && total_ == last_emitted_total_) {
    return;
  }
  Clock::time_point now{};
  try {
    now = hooks_.now();
  } catch (...) {
  }
  if (throttled && emitted_progress_) {
    const std::uint64_t step = std::max<std::uint64_t>(1, total_ / kSupplyProgressSteps);
    if (now - last_emitted_at_ < kSupplyProgressInterval || current_ - last_emitted_ < step) {
      return;
    }
  }
  emit_locked(make_stage_progress(ProgressStageId::worker_supply, current_, total_, "bytes"));
  emitted_progress_ = true;
  last_emitted_ = current_;
  last_emitted_total_ = total_;
  last_emitted_at_ = now;
}

void WorkerSupplyProgress::close_locked(const ProgressEvent& last) {
  closed_ = true;
  emit_locked(last);
}

SupplyEndedOnExit::~SupplyEndedOnExit() {
  if (progress_ == nullptr) {
    return;
  }
  try {
    progress_->supply_ended(worker_, false);
  } catch (...) {
  }
}

SuppliedSession supply_reporting_progress(const SupplySession& supply,
                                          svp::exec::FrameReader& reader,
                                          svp::exec::FrameWriter& writer,
                                          const WorkerSupplies& supplies,
                                          WorkerSupplyProgress* progress, std::size_t worker) {
  if (progress == nullptr) {
    return supply(reader, writer, supplies);
  }
  std::vector<svp::exec::worker::BlobRef> counted;
  for (const svp::exec::worker::BlobSource& blob : supplies.blobs) {
    counted.push_back(blob.ref);
  }
  BlobBytesCountingWriter counting(writer, std::move(counted),
                                   [progress, worker](std::uint64_t bytes) {
                                     progress->sent(worker, bytes);
                                   });
  SuppliedSession session;
  try {
    session = supply(reader, counting, supplies);
  } catch (...) {
    // The supply's own error is what the caller sees, whatever progress
    // does.
    try {
      progress->supply_ended(worker, false);
    } catch (...) {
    }
    throw;
  }
  // A supply that succeeded stays a success, whatever progress does.
  try {
    progress->supply_ended(worker, true);
  } catch (...) {
  }
  return session;
}

}  // namespace svp::builder::workers
