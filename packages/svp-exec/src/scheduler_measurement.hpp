#pragma once

#include "blake3_stream.hpp"
#include "svp/exec/scheduler.hpp"
#include "svp/progress/measurement_file.hpp"
#include "svp/progress/measurement_log.hpp"
#include "svp/progress/measurement_queue.hpp"

#include <memory>

namespace svp::exec::detail {

// One stream per scheduler, including nested graphs. Each JSON line is
// followed by exactly the payload lengths in result.outputs, in that order.
// Exceptions from the diagnostic stream never affect the production sink.
class SchedulerMeasurement final : public ResultCommitSink {
 public:
  explicit SchedulerMeasurement(ResultCommitSink& sink) : sink_(sink) {}

  bool begin(std::uint64_t graph_id, const TaskGraph& graph, const SchedulerPolicy& policy,
             std::span<Executor* const> executors, std::span<const CommittedResult> resumed) {
    if (!progress::MeasurementFile::available()) return false;
    if (!queue_.submit(0, [capture = capture_] {
          if (!capture->file.open()) return false;
          progress::measurement_log("graph_open", capture->file.name());
          return true;
        })) return false;
    nlohmann::json machines = nlohmann::json::array();
    for (auto* e : executors) {
      machines.push_back({{"id", e->id()}, {"slots", e->slots()},
                          {"dynamic", e->dynamic_capacity()},
                          {"quarantine", loss_quarantine_name(e->loss_quarantine())}});
    }
    record({{"kind", "graph"}, {"graph_id", graph_id}, {"nodes", graph.size()}, {"executors", machines},
            {"idle_ms", policy.max_idle_wait.count()}, {"backoff_ms", policy.rejection_backoff.count()},
            {"speculative", policy.speculative_duplicates},
            {"prefer_other", policy.retry.prefer_different_executor},
            {"quarantine_after", policy.retry.quarantine_after_loss_events}});
    for (std::size_t i = 0; i < graph.size() && queue_.available(); ++i) {
      const auto& node = graph.node(i);
      const auto& type = node.spec.task_type;
      const auto& rule = lease_policy_for(policy, type);
      record({{"kind", "node"}, {"spec", task_spec_to_json(node.spec)},
              {"lane", node.order_key.lane}, {"ordinals", node.order_key.ordinals},
              {"lease_ms", rule.lease_floor.count()}, {"lease_factor", rule.lease_factor},
              {"heartbeat_ms", rule.heartbeat_interval.count()},
              {"deadline_ms", rule.attempt_deadline_floor.count()},
              {"deadline_factor", rule.attempt_deadline_factor},
              {"attempt_limit", max_attempts_for(policy, type)}});
    }
    for (const auto& r : resumed) {
      if (!queue_.available()) break;
      result("resumed", r);
    }
    return queue_.available();
  }

  void observe(const AttemptEvent& event) noexcept {
    if (!queue_.available()) return;
    try {
      record({{"kind", "event"}, {"event", attempt_event_kind_name(event.kind)},
              {"task", event.task_id}, {"attempt", event.attempt}, {"executor", event.executor_id},
              {"lease", event.lease_id}, {"speculative", event.speculative}, {"detail", event.detail}});
    } catch (...) { queue_.abandon(); }
  }

  void commit(const TaskSpec& spec, const CommittedResult& committed) override {
    sink_.commit(spec, committed);
    if (!queue_.available()) return;
    try { result("committed", committed); } catch (...) { queue_.abandon(); }
  }

  void finish(const BuildOutcome& outcome) noexcept {
    try {
      record({{"kind", "end"}, {"status", build_status_name(outcome.status)},
              {"committed", outcome.stats.committed}, {"resumed", outcome.stats.resumed},
              {"attempts", outcome.stats.attempts_started}, {"rejected", outcome.stats.leases_rejected}});
      queue_.submit(0, [capture = capture_, sequence = sequence_] {
        const auto receipt = nlohmann::json{
            {"file", capture->file.name()}, {"records", sequence},
            {"blake3", blake3_hex(capture->hash.finalize())}}.dump();
        if (!capture->file.finish()) return false;
        progress::measurement_log("graph_closed", receipt);
        return true;
      });
      queue_.finish();
    } catch (...) { queue_.abandon(); }
  }

 private:
  struct Capture {
    progress::MeasurementFile file;
    Blake3Stream hash;
  };

  void bytes(std::span<const std::byte> data) {
    if (data.empty() || !queue_.available(data.size())) return;
    queue_.submit(data.size(), [capture = capture_, buffer = FramePayload(data.begin(), data.end())] {
      if (!capture->file.append(buffer)) return false;
      capture->hash.update(buffer);
      return true;
    });
  }
  void record(nlohmann::json row) {
    row["seq"] = sequence_++;
    row["wall_us"] = progress::measurement_wall_us();
    const auto line = row.dump() + "\n";
    bytes(std::as_bytes(std::span(line)));
  }
  void result(const char* kind, const CommittedResult& committed) {
    record({{"kind", kind}, {"executor", committed.executor_id},
            {"result", task_result_to_json(committed.result)}});
    for (const auto& payload : committed.payloads) {
      if (!queue_.available()) break;
      bytes(payload);
    }
  }

  ResultCommitSink& sink_;
  std::shared_ptr<Capture> capture_ = std::make_shared<Capture>();
  std::size_t sequence_ = 0;
  progress::MeasurementQueue queue_{[capture = capture_] { capture->file.close(); }};
};

}  // namespace svp::exec::detail
