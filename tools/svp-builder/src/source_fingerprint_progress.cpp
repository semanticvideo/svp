#include "source_fingerprint_progress.hpp"

#include <algorithm>
#include <utility>

namespace svp::builder {
namespace {

constexpr const char* kBytesUnit = "bytes";

}  // namespace

SourceFingerprintProgress::SourceFingerprintProgress(BuildProgressSink* sink,
                                                     std::uint64_t total_bytes, Hooks hooks)
    : hooks_(std::move(hooks)),
      stage_(sink, ProgressStageId::source_fingerprint, hooks_.cancelled),
      total_(total_bytes) {}

void SourceFingerprintProgress::start() {
  const std::lock_guard<std::mutex> lock(mutex_);
  if (stage_.is_open()) {
    return;
  }
  stage_.open();
  emit_progress_locked(now_locked());
}

void SourceFingerprintProgress::hashed(std::uint64_t bytes) {
  const std::lock_guard<std::mutex> lock(mutex_);
  current_ += bytes;
  total_ = std::max(total_, current_);
  const Clock::time_point now = now_locked();
  if (now - last_emitted_at_ >= kSourceFingerprintProgressInterval) {
    emit_progress_locked(now);
  }
}

void SourceFingerprintProgress::complete() {
  const std::lock_guard<std::mutex> lock(mutex_);
  if (current_ != last_emitted_) {
    emit_progress_locked(now_locked());
  }
  stage_.complete();
}

void SourceFingerprintProgress::fail(const std::string& why) {
  stage_.fail(why);
}

void SourceFingerprintProgress::emit_progress_locked(Clock::time_point now) {
  stage_.progress(current_, total_, kBytesUnit);
  last_emitted_ = current_;
  last_emitted_at_ = now;
}

SourceFingerprintProgress::Clock::time_point SourceFingerprintProgress::now_locked() {
  if (!hooks_.now) {
    return Clock::now();
  }
  try {
    return hooks_.now();
  } catch (...) {
    return last_emitted_at_;
  }
}

}  // namespace svp::builder
