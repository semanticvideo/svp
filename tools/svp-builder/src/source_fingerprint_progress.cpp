#include "source_fingerprint_progress.hpp"

#include <algorithm>
#include <utility>

namespace svp::builder {
namespace {

constexpr const char* kBytesUnit = "bytes";

}  // namespace

SourceFingerprintProgress::SourceFingerprintProgress(BuildProgressSink* sink,
                                                     std::uint64_t total_bytes,
                                                     const svp::exec::CancellationToken* cancellation,
                                                     std::function<Clock::time_point()> clock)
    : clock_(std::move(clock)),
      stage_(sink, ProgressStageId::source_fingerprint, cancellation),
      total_(total_bytes) {}

void SourceFingerprintProgress::start() {
  if (stage_.is_open()) {
    return;
  }
  stage_.open();
  emit_progress(read_clock());
}

void SourceFingerprintProgress::hashed(std::uint64_t bytes) {
  current_ += bytes;
  total_ = std::max(total_, current_);
  const Clock::time_point now = read_clock();
  if (now - last_emitted_at_ >= kSourceFingerprintProgressInterval) {
    emit_progress(now);
  }
}

void SourceFingerprintProgress::complete() {
  if (current_ != last_emitted_) {
    emit_progress(read_clock());
  }
  stage_.complete();
}

void SourceFingerprintProgress::fail(const std::string& why) {
  stage_.fail(why);
}

void SourceFingerprintProgress::emit_progress(Clock::time_point now) {
  stage_.progress(current_, total_, kBytesUnit);
  last_emitted_ = current_;
  last_emitted_at_ = now;
}

SourceFingerprintProgress::Clock::time_point SourceFingerprintProgress::read_clock() {
  if (!clock_) {
    return Clock::now();
  }
  try {
    return clock_();
  } catch (...) {
    return last_emitted_at_;
  }
}

}  // namespace svp::builder
