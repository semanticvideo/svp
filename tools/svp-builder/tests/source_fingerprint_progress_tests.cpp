// The source_fingerprint stage: start() opens it at 0 of the source's size
// in "bytes"; while the source is hashed, stage_progress at most once per
// kSourceFingerprintProgressInterval; complete() reports the last count
// (when it changed) and completes the stage, or fails it when the build was
// cancelled; fail() and an exception fail it; `total` never falls below
// `current`. Nothing reaches the hash from a sink that throws.

#include "source_fingerprint_progress.hpp"

#include "svp/builder/build_progress.hpp"

#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <mutex>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

namespace builder = svp::builder;
using builder::ProgressEventKind;
using builder::ProgressStageId;
using builder::SourceFingerprintProgress;
using Clock = SourceFingerprintProgress::Clock;

void require(bool condition, const std::string& message) {
  if (!condition) {
    std::cerr << "Test failed: " << message << "\n";
    std::exit(1);
  }
}

class RecordingSink final : public builder::BuildProgressSink {
 public:
  void emit(const builder::ProgressEvent& event) override {
    const std::lock_guard<std::mutex> lock(mutex_);
    require(event.stage_id == ProgressStageId::source_fingerprint, "the stage");
    events.push_back(event);
  }
  [[nodiscard]] std::vector<builder::ProgressEvent> of(ProgressEventKind kind) const {
    std::vector<builder::ProgressEvent> result;
    for (const builder::ProgressEvent& event : events) {
      if (event.kind == kind) {
        result.push_back(event);
      }
    }
    return result;
  }
  std::vector<builder::ProgressEvent> events;

 private:
  std::mutex mutex_;
};

class ThrowingSink final : public builder::BuildProgressSink {
 public:
  void emit(const builder::ProgressEvent& /*event*/) override {
    throw std::runtime_error("the progress reader went away");
  }
};

// A clock the test moves by hand.
struct FakeClock {
  Clock::time_point now = Clock::time_point{} + std::chrono::hours(1);
  SourceFingerprintProgress::Hooks hooks(const bool* cancelled = nullptr) {
    return SourceFingerprintProgress::Hooks{
        .cancelled = [cancelled] { return cancelled != nullptr && *cancelled; },
        .now = [this] { return now; }};
  }
};

void test_progress_is_rate_bounded_and_ends_at_total() {
  RecordingSink sink;
  FakeClock clock;
  // Derived from the policy, not from a particular source: a chunk is
  // hashed every tenth of the interval, for ten intervals.
  constexpr std::uint64_t kChunks = 100;
  constexpr std::uint64_t kChunkBytes = 1000;
  const auto step = builder::kSourceFingerprintProgressInterval / 10;
  {
    SourceFingerprintProgress progress(&sink, kChunks * kChunkBytes, clock.hooks());
    progress.start();
    for (std::uint64_t i = 0; i < kChunks; ++i) {
      clock.now += step;
      progress.hashed(kChunkBytes);
    }
    progress.complete();
  }
  require(sink.events.front().kind == ProgressEventKind::stage_started, "starts first");
  require(sink.events.back().kind == ProgressEventKind::stage_completed, "completes last");
  const std::vector<builder::ProgressEvent> steps = sink.of(ProgressEventKind::stage_progress);
  require(steps.front().current == 0 && steps.front().total == kChunks * kChunkBytes,
          "the first progress is 0 of the source's size");
  require(steps.back().current == kChunks * kChunkBytes &&
              steps.back().total == kChunks * kChunkBytes,
          "the last progress is the whole source");
  for (const builder::ProgressEvent& event : steps) {
    require(event.unit == "bytes", "progress is in bytes");
    require(event.current <= event.total, "never past the total");
  }
  // One at start, one per elapsed interval, and the last at completion.
  const std::uint64_t intervals =
      (step * kChunks) / builder::kSourceFingerprintProgressInterval;
  require(steps.size() <= intervals + 2, "at most one progress per interval");
  require(steps.size() >= intervals, "progress keeps coming while hashing");
  for (std::size_t i = 1; i < steps.size(); ++i) {
    require(*steps[i].current >= *steps[i - 1].current, "progress never goes back");
  }
}

void test_no_repeat_when_last_count_already_reported() {
  RecordingSink sink;
  FakeClock clock;
  {
    SourceFingerprintProgress progress(&sink, 10, clock.hooks());
    progress.start();
    clock.now += builder::kSourceFingerprintProgressInterval;
    progress.hashed(10);
    progress.complete();
  }
  require(sink.of(ProgressEventKind::stage_progress).size() == 2,
          "the last count is not reported twice");
}

void test_total_never_below_current() {
  RecordingSink sink;
  FakeClock clock;
  {
    SourceFingerprintProgress progress(&sink, 5, clock.hooks());
    progress.start();
    progress.hashed(8);
    progress.complete();
  }
  const builder::ProgressEvent last = sink.of(ProgressEventKind::stage_progress).back();
  require(last.current == 8 && last.total == 8, "a source that grew raises the total");
}

void test_cancel_fail_and_exception() {
  {
    RecordingSink sink;
    FakeClock clock;
    bool cancelled = false;
    {
      SourceFingerprintProgress progress(&sink, 4, clock.hooks(&cancelled));
      progress.start();
      progress.hashed(4);
      cancelled = true;
      progress.complete();
    }
    require(sink.events.back().kind == ProgressEventKind::stage_failed,
            "a cancelled build fails the stage");
    require(sink.of(ProgressEventKind::stage_completed).empty(), "and never completes it");
  }
  {
    RecordingSink sink;
    {
      SourceFingerprintProgress progress(&sink, 4);
      progress.start();
      progress.fail("read error");
      progress.complete();
    }
    require(sink.events.back().kind == ProgressEventKind::stage_failed &&
                sink.events.back().message == "read error",
            "fail() fails the stage, naming why");
    require(sink.of(ProgressEventKind::stage_completed).empty(), "and nothing completes it");
  }
  {
    RecordingSink sink;
    try {
      SourceFingerprintProgress progress(&sink, 4);
      progress.start();
      throw std::runtime_error("hash threw");
    } catch (const std::runtime_error&) {
    }
    require(sink.events.back().kind == ProgressEventKind::stage_failed,
            "a stage left open by an exception fails");
  }
}

void test_throwing_sink_never_reaches_the_hash() {
  ThrowingSink sink;
  SourceFingerprintProgress progress(&sink, 4);
  progress.start();
  progress.hashed(2);
  progress.hashed(2);
  progress.complete();
}

}  // namespace

int main() {
  test_progress_is_rate_bounded_and_ends_at_total();
  test_no_repeat_when_last_count_already_reported();
  test_total_never_below_current();
  test_cancel_fail_and_exception();
  test_throwing_sink_never_reaches_the_hash();
  std::cout << "source_fingerprint_progress_tests: all passed\n";
  return 0;
}
