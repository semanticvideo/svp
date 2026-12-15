// The worker_calibration progress stage: it starts when the first worker
// begins, reports in "workers" how many of the workers begun have ended,
// and closes only once no worker will begin and every worker begun has
// ended: completed with how many are ready, failed when none is or the
// build was cancelled or failed. Nothing at all without a worker begun; a report
// after the stage closed, out of range, or repeated is ignored; abandon()
// fails an open stage; a worker's preparation that ends without a report
// ends it as not ready; workers on their own threads close it once.

#include "workers/build_ended_message.hpp"
#include "workers/calibration_progress.hpp"

#include "svp/builder/build_progress.hpp"

#include <cstddef>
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
using builder::workers::CalibrationEndedOnExit;
using builder::workers::WorkerCalibrationProgress;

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

void require_progress(const builder::ProgressEvent& event, std::uint64_t current,
                      std::uint64_t total, const std::string& what) {
  require(event.kind == ProgressEventKind::stage_progress, what + ": a stage_progress");
  require(event.stage_id == ProgressStageId::worker_calibration, what + ": the stage");
  require(event.unit == "workers", what + ": counted in workers");
  require(event.current == current && event.total == total,
          what + ": " + std::to_string(current) + " of " + std::to_string(total));
}

std::size_t count(const std::vector<builder::ProgressEvent>& events, ProgressEventKind kind) {
  std::size_t n = 0;
  for (const builder::ProgressEvent& event : events) {
    n += event.kind == kind ? 1 : 0;
  }
  return n;
}

void test_nothing_without_a_worker_begun() {
  RecordingSink sink;
  WorkerCalibrationProgress progress(sink, 3);
  progress.end(0, true);
  progress.no_more_workers();
  progress.begin(1);
  progress.abandon("gone");
  require(sink.events.empty(), "no worker begun: nothing is emitted");
}

void test_closes_once_every_worker_has_ended_and_none_will_begin() {
  RecordingSink sink;
  WorkerCalibrationProgress progress(sink, 3);
  progress.begin(0);
  progress.begin(1);
  progress.end(0, true);
  require(sink.events.size() == 4, "started, then a progress per begin and end");
  require(sink.events[0].kind == ProgressEventKind::stage_started &&
              sink.events[0].stage_id == ProgressStageId::worker_calibration,
          "the first begin starts the stage");
  require_progress(sink.events[1], 0, 1, "first begin");
  require_progress(sink.events[2], 0, 2, "second begin");
  require_progress(sink.events[3], 1, 2, "first end");

  // Every worker begun has ended, but another may still finish its supply.
  progress.end(1, false);
  require(sink.events.size() == 5, "no close while a worker may still begin");
  require_progress(sink.events[4], 2, 2, "second end");
  progress.begin(2);
  require_progress(sink.events[5], 2, 3, "a later worker adds to the total");
  progress.no_more_workers();
  require(sink.events.size() == 6, "no close while a worker begun has not ended");
  progress.end(2, true);
  require(sink.events.size() == 8, "the last end closes the stage");
  require_progress(sink.events[6], 3, 3, "last end");
  require(sink.events[7].kind == ProgressEventKind::stage_completed &&
              sink.events[7].message == "2 of 3 worker(s) ready",
          "completed with how many are ready");

  progress.begin(0);
  progress.end(2, true);
  progress.abandon("late");
  require(sink.events.size() == 8, "nothing after the stage closed");
}

void test_closes_at_no_more_workers_when_all_have_ended() {
  RecordingSink sink;
  WorkerCalibrationProgress progress(sink, 1);
  progress.begin(0);
  progress.end(0, true);
  require(!sink.events.empty() && sink.events.back().kind == ProgressEventKind::stage_completed,
          "all candidates calibrated while source supply can still be running");
  progress.no_more_workers();
  require(sink.events.back().kind == ProgressEventKind::stage_completed &&
              sink.events.back().message == "1 of 1 worker(s) ready",
          "closes when the fill returns after the last end");
  progress.begin(0);
  require(count(sink.events, ProgressEventKind::stage_started) == 1, "started once");
}

void test_fails_when_none_is_ready_or_cancelled() {
  RecordingSink none;
  WorkerCalibrationProgress nothing_ready(none, 2);
  nothing_ready.begin(0);
  nothing_ready.end(0, false);
  nothing_ready.no_more_workers();
  require(none.events.back().kind == ProgressEventKind::stage_failed &&
              none.events.back().message == "0 of 1 worker(s) ready",
          "no worker ready: the stage fails");

  RecordingSink cancelled_sink;
  bool cancelled = false;
  WorkerCalibrationProgress cancelled_progress(
      cancelled_sink, 2, WorkerCalibrationProgress::Hooks{.cancelled = [&] { return cancelled; }});
  cancelled_progress.begin(0);
  cancelled_progress.end(0, true);
  cancelled = true;
  cancelled_progress.no_more_workers();
  require(cancelled_sink.events.back().kind == ProgressEventKind::stage_failed &&
              cancelled_sink.events.back().message ==
                  std::string(builder::workers::kBuildEndedBeforeReady) +
                      "; 1 of 1 worker(s) ready",
          "a build that ended first fails the stage");
}

void test_ignores_repeats_and_out_of_range() {
  RecordingSink sink;
  WorkerCalibrationProgress progress(sink, 2);
  progress.begin(0);
  progress.begin(0);
  progress.begin(5);
  progress.end(1, true);
  progress.end(5, true);
  progress.end(0, true);
  progress.end(0, false);
  require(sink.events.size() == 3, "only the first begin and end of worker 0 count");
  require_progress(sink.events[2], 1, 1, "worker 0 ended once");
}

void test_abandon_fails_an_open_stage() {
  RecordingSink sink;
  WorkerCalibrationProgress progress(sink, 2);
  progress.begin(0);
  progress.abandon("could not start preparing the workers");
  require(sink.events.back().kind == ProgressEventKind::stage_failed &&
              sink.events.back().message == "could not start preparing the workers",
          "abandon fails the open stage");
  const std::size_t emitted = sink.events.size();
  progress.end(0, true);
  progress.no_more_workers();
  require(sink.events.size() == emitted, "nothing after abandon");
}

void test_ended_on_exit() {
  RecordingSink sink;
  WorkerCalibrationProgress progress(sink, 2);
  progress.begin(0);
  progress.begin(1);
  {
    const CalibrationEndedOnExit ended(&progress, 0);
  }
  {
    const CalibrationEndedOnExit ended(&progress, 1);
    progress.end(1, true);
  }
  progress.no_more_workers();
  require(sink.events.back().message == "1 of 2 worker(s) ready",
          "a preparation that left without a report ends as not ready; a report stands");
  { const CalibrationEndedOnExit nothing(nullptr, 0); }
}

void test_a_throwing_sink_never_reaches_the_caller() {
  ThrowingSink sink;
  WorkerCalibrationProgress progress(sink, 1);
  progress.begin(0);
  progress.end(0, true);
  progress.no_more_workers();
  progress.abandon("late");
}

void test_workers_on_their_own_threads() {
  constexpr std::size_t kWorkers = 16;
  RecordingSink sink;
  WorkerCalibrationProgress progress(sink, kWorkers);
  std::vector<std::thread> threads;
  for (std::size_t w = 0; w < kWorkers; ++w) {
    threads.emplace_back([&progress, w] {
      progress.begin(w);
      progress.end(w, w % 2 == 0);
    });
  }
  for (std::thread& thread : threads) {
    thread.join();
  }
  progress.no_more_workers();
  require(count(sink.events, ProgressEventKind::stage_started) == 1, "started once");
  require(count(sink.events, ProgressEventKind::stage_progress) == 2 * kWorkers,
          "a progress per begin and end");
  require(sink.events.back().kind == ProgressEventKind::stage_completed &&
              sink.events.back().message == "8 of 16 worker(s) ready",
          "closed once, with every worker counted");
  std::uint64_t last_current = 0;
  for (const builder::ProgressEvent& event : sink.events) {
    if (event.kind == ProgressEventKind::stage_progress) {
      require(*event.current >= last_current && *event.current <= *event.total,
              "current never decreases nor passes the total");
      last_current = *event.current;
    }
  }
}

}  // namespace

int main() {
  test_nothing_without_a_worker_begun();
  test_closes_once_every_worker_has_ended_and_none_will_begin();
  test_closes_at_no_more_workers_when_all_have_ended();
  test_fails_when_none_is_ready_or_cancelled();
  test_ignores_repeats_and_out_of_range();
  test_abandon_fails_an_open_stage();
  test_ended_on_exit();
  test_a_throwing_sink_never_reaches_the_caller();
  test_workers_on_their_own_threads();
  std::cout << "calibration progress tests passed\n";
  return 0;
}
