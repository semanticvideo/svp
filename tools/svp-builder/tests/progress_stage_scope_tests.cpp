// A progress stage that never stays open: open() starts it once, progress()
// reports only while it is open, complete() completes it (or fails it when
// the build was cancelled), fail() fails it, and leaving the scope fails a
// stage still open. Nothing before open() or after the stage closed, nothing
// with a null sink, and a sink or hook that throws never reaches the caller.
// Threads closing it at once close it once.

#include "progress_stage_scope.hpp"

#include "svp/builder/build_progress.hpp"

#include <atomic>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <mutex>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

namespace {

namespace builder = svp::builder;
using builder::ProgressEventKind;
using builder::ProgressStageId;
using builder::ProgressStageScope;

// Any stage: the scope behaves the same for each.
constexpr ProgressStageId kStage = ProgressStageId::worker_preparation;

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
    events.push_back(event);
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

std::vector<ProgressEventKind> kinds(const RecordingSink& sink) {
  std::vector<ProgressEventKind> result;
  for (const builder::ProgressEvent& event : sink.events) {
    require(event.stage_id == kStage, "every event names the scope's stage");
    result.push_back(event.kind);
  }
  return result;
}

void test_open_progress_complete() {
  RecordingSink sink;
  {
    ProgressStageScope stage(&sink, kStage);
    require(!stage.is_open(), "not open before open()");
    stage.progress(1, 2, "items");
    stage.open("first");
    stage.open("again");
    require(stage.is_open(), "open after open()");
    stage.progress(1, 2, "items");
    stage.complete("done");
    require(!stage.is_open(), "closed after complete()");
    stage.progress(2, 2, "items");
    stage.fail("late");
    stage.complete("late");
  }
  require(kinds(sink) == std::vector<ProgressEventKind>{ProgressEventKind::stage_started,
                                                        ProgressEventKind::stage_progress,
                                                        ProgressEventKind::stage_completed},
          "started once, progress while open, completed once, nothing after");
  require(sink.events[1].current == 1 && sink.events[1].total == 2 &&
              sink.events[1].unit == "items",
          "progress carries its counts and unit");
}

void test_fail_closes_once() {
  RecordingSink sink;
  {
    ProgressStageScope stage(&sink, kStage);
    stage.open();
    stage.fail("why");
  }
  require(kinds(sink) == std::vector<ProgressEventKind>{ProgressEventKind::stage_started,
                                                        ProgressEventKind::stage_failed},
          "fail() fails the stage and the destructor adds nothing");
  require(sink.events[1].message == "why", "fail() names why");
}

void test_left_open_fails() {
  RecordingSink sink;
  try {
    ProgressStageScope stage(&sink, kStage);
    stage.open();
    throw std::runtime_error("the work threw");
  } catch (const std::runtime_error&) {
  }
  require(kinds(sink) == std::vector<ProgressEventKind>{ProgressEventKind::stage_started,
                                                        ProgressEventKind::stage_failed},
          "a stage left open by an exception fails");
}

void test_never_opened_emits_nothing() {
  RecordingSink sink;
  {
    ProgressStageScope stage(&sink, kStage);
    stage.progress(1, 1, "items");
    stage.complete();
    stage.fail("nothing to fail");
  }
  require(sink.events.empty(), "closing a stage never opened reports nothing");
  {
    ProgressStageScope stage(&sink, kStage);
  }
  require(sink.events.empty(), "a stage never opened reports nothing");
}

void test_cancelled_complete_fails() {
  RecordingSink sink;
  bool cancelled = false;
  {
    ProgressStageScope stage(&sink, kStage, [&cancelled] { return cancelled; });
    stage.open();
    cancelled = true;
    stage.complete();
  }
  require(kinds(sink) == std::vector<ProgressEventKind>{ProgressEventKind::stage_started,
                                                        ProgressEventKind::stage_failed},
          "completing a cancelled build's stage fails it");
  sink.events.clear();
  {
    ProgressStageScope stage(&sink, kStage, [] { return true; });
    stage.open();
  }
  require(kinds(sink) == std::vector<ProgressEventKind>{ProgressEventKind::stage_started,
                                                        ProgressEventKind::stage_failed},
          "a cancelled build's stage left open fails");
}

void test_null_sink_and_throwing_sink_and_hook() {
  {
    ProgressStageScope stage(nullptr, kStage);
    stage.open();
    stage.progress(1, 1, "items");
    require(stage.is_open(), "a null sink still tracks the stage");
    stage.complete();
  }
  ThrowingSink throwing;
  {
    ProgressStageScope stage(&throwing, kStage,
                             []() -> bool { throw std::runtime_error("hook failed"); });
    stage.open();
    stage.progress(1, 1, "items");
    stage.complete();
    require(!stage.is_open(), "a throwing sink and hook still close the stage");
  }
  {
    ProgressStageScope stage(&throwing, kStage);
    stage.open();
  }
}

void test_threads_close_once() {
  RecordingSink sink;
  {
    ProgressStageScope stage(&sink, kStage);
    stage.open();
    std::atomic<bool> go{false};
    std::vector<std::thread> threads;
    for (int i = 0; i < 8; ++i) {
      threads.emplace_back([&stage, &go, i] {
        while (!go.load()) {
        }
        stage.progress(static_cast<std::uint64_t>(i), 8, "items");
        if (i % 2 == 0) {
          stage.complete();
        } else {
          stage.fail("thread");
        }
      });
    }
    go = true;
    for (std::thread& thread : threads) {
      thread.join();
    }
  }
  std::size_t closes = 0;
  bool closed = false;
  for (const builder::ProgressEvent& event : sink.events) {
    const bool closing = event.kind == ProgressEventKind::stage_completed ||
                         event.kind == ProgressEventKind::stage_failed;
    require(!closed || !closing, "nothing closes the stage twice");
    require(!closed || event.kind != ProgressEventKind::stage_progress,
            "no progress after the stage closed");
    closes += closing ? 1 : 0;
    closed = closed || closing;
  }
  require(closes == 1, "threads closing at once close the stage once");
}

}  // namespace

int main() {
  test_open_progress_complete();
  test_fail_closes_once();
  test_left_open_fails();
  test_never_opened_emits_nothing();
  test_cancelled_complete_fails();
  test_null_sink_and_throwing_sink_and_hook();
  test_threads_close_once();
  std::cout << "progress_stage_scope_tests: all passed\n";
  return 0;
}
