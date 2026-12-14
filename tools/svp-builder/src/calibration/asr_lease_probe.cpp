#include "calibration/asr_lease_probe.hpp"

#include "svp/progress/measurement_log.hpp"

namespace svp::builder::calibration {

void AsrLeaseProbe::observe(const svp::exec::AttemptEvent& event,
                            const svp::exec::InMemoryResultCommitSink& sink,
                            Clock::time_point now) {
  using Kind = svp::exec::AttemptEventKind;
  if (invalid_ || repeat_) {
    return;
  }
  if (event.kind == Kind::leased && lease_.empty() && !event.speculative) {
    lease_ = event.lease_id;
    started_ = now;
    return;
  }
  // A rejection, retry or overlapping lease can warm the session before
  // the successful lease. Never substitute a later pair for the first pair.
  if (event.kind != Kind::committed || lease_.empty() || event.lease_id != lease_) {
    invalid_ = true;
    return;
  }
  lease_.clear();
  const auto* committed = sink.find(event.task_id);
  if (!committed || !committed->result.diagnostics.contains("measure")) {
    invalid_ = true;
    return;
  }
  const auto& measure = committed->result.diagnostics.at("measure");
  const auto chunks = measure.find("chunks_s");
  const double elapsed = std::chrono::duration<double>(now - started_).count();
  if (chunks == measure.end() || !chunks->is_number() ||
      !(chunks->get<double>() > 0.0 && chunks->get<double>() <= elapsed)) {
    invalid_ = true;
    return;
  }
  const double outside = elapsed - chunks->get<double>();
  if (svp::progress::measurement_enabled()) {
    const nlohmann::json sample{{"executor", event.executor_id}, {"task", event.task_id},
                                {"lease_s", elapsed}, {"outside_chunks_s", outside},
                                {"timing", measure}};
    svp::progress::measurement_log("asr_calibration", sample.dump());
  }
  (first_ ? repeat_ : first_) = outside;
}

std::optional<AsrBatchCosts> AsrLeaseProbe::costs(std::uint64_t repeat_items,
                                                std::uint64_t clip_bytes) const {
  if (invalid_ || !first_ || !repeat_ || repeat_items == 0 || clip_bytes == 0) {
    return std::nullopt;
  }
  return AsrBatchCosts{*first_, *repeat_, repeat_items, clip_bytes};
}

}  // namespace svp::builder::calibration
