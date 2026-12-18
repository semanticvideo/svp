#include "svp/exec/scheduler.hpp"

#include "scheduler_run.hpp"
#include "scheduler_measurement.hpp"
#include "svp/exec/exec_error.hpp"

#include <atomic>
#include <cstdlib>
#include <set>
#include <string>

namespace svp::exec {
namespace {

void validate_executors(std::span<Executor* const> executors) {
  if (executors.empty()) {
    throw ExecError(ExecErrorCode::invalid_value, "scheduler needs at least one executor");
  }
  std::set<std::string, std::less<>> ids;
  for (const Executor* executor : executors) {
    if (executor == nullptr || (!executor->dynamic_capacity() && executor->slots() == 0)) {
      throw ExecError(ExecErrorCode::invalid_value,
                      "scheduler executors must be non-null with at least one slot");
    }
    if (!ids.emplace(executor->id()).second) {
      throw ExecError(ExecErrorCode::invalid_value,
                      "executor id `" + std::string(executor->id()) + "` is not unique");
    }
  }
}

// Stops every executor on every exit path so no thread or process outlives
// run(), even when the sink or observer throws.
class ExecutorsStopper {
 public:
  explicit ExecutorsStopper(std::span<Executor* const> executors) : executors_(executors) {}
  ~ExecutorsStopper() {
    for (Executor* executor : executors_) {
      executor->stop();
    }
  }
  ExecutorsStopper(const ExecutorsStopper&) = delete;
  ExecutorsStopper& operator=(const ExecutorsStopper&) = delete;

 private:
  std::span<Executor* const> executors_;
};

}  // namespace

Scheduler::Scheduler(SchedulerPolicy policy, const Clock& clock)
    : policy_(policy), clock_(clock) {
  validate_scheduler_policy(policy_);
}

BuildOutcome Scheduler::run(const TaskGraph& graph, std::span<Executor* const> executors,
                            ResultCommitSink& sink, const CancellationToken& cancellation,
                            const AttemptObserver& observer,
                            std::span<const CommittedResult> resumed) const {
  validate_executors(executors);
  std::unique_ptr<detail::SchedulerMeasurement> capture;
  AttemptObserver measured;
  // Announce the graph independently of the bounded payload writer. This
  // lets capture consumers detect a stream that never managed to open.
  if (progress::measurement_enabled() && std::getenv("SVP_MEASURE_DIR")) {
    try {
      static std::atomic_uint64_t next_graph_id{0};
      const auto graph_id = next_graph_id.fetch_add(1, std::memory_order_relaxed);
      progress::measurement_log("graph_started", nlohmann::json{{"graph_id", graph_id}}.dump());
      if (progress::MeasurementFile::available()) {
        capture = std::make_unique<detail::SchedulerMeasurement>(sink);
        if (!capture->begin(graph_id, graph, policy_, executors, resumed)) capture.reset();
        if (capture) {
          measured = [&](const AttemptEvent& event) {
            capture->observe(event);
            if (observer) observer(event);
          };
        }
      }
    } catch (...) { capture.reset(); }
  }
  detail::SchedulerRun run(policy_, clock_, graph, executors, capture ? *capture : sink,
                           cancellation, capture ? measured : observer);
  // Before any executor starts, so a bad resume input throws with nothing to
  // stop.
  run.apply_resumed(resumed);
  const ExecutorsStopper stopper(executors);
  for (Executor* executor : executors) {
    executor->start(run.inbox());
  }
  auto outcome = run.execute();
  if (capture) capture->finish(outcome);
  return outcome;
}

}  // namespace svp::exec
