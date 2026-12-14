#include "svp/exec/task_attempt_runner.hpp"

#include "svp/exec/exec_error.hpp"
#include "svp/exec/output_digest.hpp"
#include "svp/progress/measurement_log.hpp"

#include <chrono>
#include <ctime>
#include <exception>
#include <utility>

namespace svp::exec {
namespace {

bool is_retryable_exec_error(ExecErrorCode code) noexcept {
  return code == ExecErrorCode::unresolved_input || code == ExecErrorCode::cancelled;
}

std::uint64_t elapsed_ms(std::chrono::steady_clock::time_point start) {
  return static_cast<std::uint64_t>(
      std::chrono::duration_cast<std::chrono::milliseconds>(
          std::chrono::steady_clock::now() - start)
          .count());
}

std::optional<std::int64_t> caller_cpu_ns() noexcept {
  timespec now{};
  if (::clock_gettime(CLOCK_THREAD_CPUTIME_ID, &now) != 0) return std::nullopt;
  return std::chrono::duration_cast<std::chrono::nanoseconds>(
             std::chrono::seconds(now.tv_sec) + std::chrono::nanoseconds(now.tv_nsec))
      .count();
}

TaskExecution execution_identity(const AttemptContext& context) {
  TaskExecution execution;
  execution.worker_session_id = context.worker_session_id;
  execution.runtime_id = context.runtime_id;
  return execution;
}

AttemptOutput failed_attempt(const TaskSpec& spec, const AttemptContext& context,
                             std::string code, std::string message,
                             bool retryable) {
  TaskResult result;
  result.task_id = spec.task_id;
  result.attempt = context.attempt;
  result.status = TaskStatus::failed;
  result.output_digest = compute_output_digest({});
  result.execution = execution_identity(context);
  result.error = TaskError{
      .code = std::move(code), .message = std::move(message), .retryable = retryable};
  return AttemptOutput{.result = std::move(result), .payloads = {}};
}

}  // namespace

AttemptOutput run_task_attempt(const TaskTypeRegistry& registry,
                               TaskArtifactAccess& artifacts, const TaskSpec& spec,
                               const AttemptContext& context,
                               const CancellationToken& cancellation) {
  try {
    throw_if_cancelled(cancellation, "attempt start");
    const ResolvedInputs inputs = artifacts.resolve_inputs(spec);
    throw_if_cancelled(cancellation, "inputs resolved");
    const bool measure = progress::measurement_enabled();
    // This is only the caller thread. Model threads and child processes
    // can overlap other tasks and must not be attributed to this one.
    const auto cpu = measure ? caller_cpu_ns() : std::nullopt;
    const auto started = std::chrono::steady_clock::now();
    const auto log_work = [&](const TaskResult* result, std::uint64_t compute_ms) noexcept {
      if (!measure) return;
      try {
        const auto finished_cpu = caller_cpu_ns();
        std::uint64_t input_bytes = 0;
        std::uint64_t output_bytes = 0;
        for (const auto& input : spec.inputs) input_bytes += input.second.bytes;
        if (result) {
          for (const auto& ref : result->outputs) output_bytes += ref.bytes;
        }
        nlohmann::json row{
            {"session", spec.build_session_id}, {"worker_session", context.worker_session_id},
            {"task", spec.task_id}, {"type", spec.task_type}, {"attempt", context.attempt},
            {"compute_ms", compute_ms}, {"input_bytes", input_bytes}, {"output_bytes", output_bytes},
            {"cache_key", blake3_prefixed(spec.cache_key)},
            {"status", task_status_name(result ? result->status : TaskStatus::failed)}};
        if (cpu && finished_cpu) row["caller_cpu_ns"] = *finished_cpu - *cpu;
        progress::measurement_log("task_work", row.dump());
      } catch (...) { /* The worker reply never depends on a measurement. */ }
    };
    TaskResult result = [&] {
      try {
        return registry.execute(spec, inputs, cancellation);
      } catch (...) {
        log_work(nullptr, elapsed_ms(started));
        throw;
      }
    }();
    const std::uint64_t compute_ms = elapsed_ms(started);
    log_work(&result, compute_ms);
    result.attempt = context.attempt;
    result.execution.worker_session_id = context.worker_session_id;
    result.execution.runtime_id = context.runtime_id;
    result.execution.timing_ms.compute = compute_ms;
    validate_task_result(result);

    std::vector<FramePayload> payloads;
    if (result.status == TaskStatus::succeeded) {
      payloads = artifacts.read_outputs(result);
    }
    return AttemptOutput{.result = std::move(result), .payloads = std::move(payloads)};
  } catch (const ExecError& error) {
    return failed_attempt(spec, context, std::string(exec_error_code_name(error.code())),
                          error.what(), is_retryable_exec_error(error.code()));
  } catch (const std::exception& error) {
    return failed_attempt(spec, context, std::string(kTaskExceptionErrorCode),
                          error.what(), true);
  }
}

}  // namespace svp::exec
