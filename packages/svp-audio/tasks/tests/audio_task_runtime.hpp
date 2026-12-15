#pragma once

// An in-process runtime for the audio task types, and a diarization
// dispatcher over it: what a distributed build does with the same tasks,
// without another process.

#include "svp/audio/diarization_window_map.hpp"
#include "svp/audio/tasks/audio_task_environment.hpp"
#include "svp/audio/tasks/diarize_window.hpp"
#include "svp/exec/blake3_digest.hpp"
#include "svp/exec/source_fingerprint.hpp"
#include "svp/models/reference_processor_model_ids.hpp"

#include <cstddef>
#include <filesystem>
#include <functional>
#include <map>
#include <mutex>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace svp::audio::tasks::test {

class TaskRuntime {
 public:
  TaskRuntime(const std::filesystem::path& model_cache, const std::filesystem::path& scratch,
              bool record_start_failures)
      : records_start_failures_(record_start_failures) {
    register_audio_tasks(
        registry_, AudioTaskEnvironment{
                       .model_cache_root = model_cache,
                       .model_cache_for = {},
                       .scratch_dir = scratch,
                       .write_output =
                           [this](std::span<const std::byte> bytes, std::string media_type,
                                  std::string role) {
                             const std::scoped_lock lock(mutex_);
                             svp::exec::ArtifactRef ref{.blake3 = svp::exec::blake3_digest(bytes),
                                                        .bytes = bytes.size(),
                                                        .media_type = std::move(media_type),
                                                        .role = std::move(role)};
                             stored_[svp::exec::blake3_hex(ref.blake3)] =
                                 std::vector<std::byte>(bytes.begin(), bytes.end());
                             return ref;
                           },
                       .record_start_failures = record_start_failures});
  }

  // Whether a window that cannot be mapped is recorded as not mapped, as on
  // the coordinator, or fails its task, as on a worker.
  [[nodiscard]] bool records_start_failures() const noexcept { return records_start_failures_; }

  // Runs `spec` with `wav` as its input; returns its output payloads.
  std::pair<svp::exec::TaskResult, std::vector<std::vector<std::byte>>> run(
      const svp::exec::TaskSpec& spec, const std::filesystem::path& wav) {
    const svp::exec::TaskTypeDefinition* type = registry_.find(spec.task_type, spec.task_type_version);
    if (type == nullptr) throw std::runtime_error("task type not registered: " + spec.task_type);
    if (type->validate_parameters(spec.parameters)) {
      throw std::runtime_error("parameters do not validate");
    }
    svp::exec::ResolvedInputs inputs;
    inputs.emplace(std::string(kAudioTaskInput),
                   svp::exec::ResolvedInput{.ref = spec.inputs.at(std::string(kAudioTaskInput)),
                                            .path = wav});
    const svp::exec::CancellationToken never;
    svp::exec::TaskResult result = type->execute(spec, inputs, never);
    std::vector<std::vector<std::byte>> payloads;
    for (const svp::exec::ArtifactRef& output : result.outputs) {
      payloads.push_back(stored_.at(svp::exec::blake3_hex(output.blake3)));
    }
    return {std::move(result), std::move(payloads)};
  }

 private:
  bool records_start_failures_;
  svp::exec::TaskTypeRegistry registry_;
  std::mutex mutex_;
  std::map<std::string, std::vector<std::byte>> stored_;
};

inline svp::exec::ArtifactRef audio_ref(const std::filesystem::path& wav) {
  const svp::exec::SourceFingerprintRecord fingerprint = svp::exec::fingerprint_source("audio", wav);
  return {.blake3 = fingerprint.blake3,
          .bytes = fingerprint.size_bytes,
          .media_type = std::string(kAudioTaskInputMediaType),
          .role = std::string(kAudioTaskInputRole)};
}

inline svp::exec::TaskModelRef fake_ref(const std::string& model_id) {
  const svp::exec::Blake3Digest digest = svp::exec::blake3_digest(std::string_view(model_id));
  return {.model_id = model_id,
          .model_bundle_id = model_id + "@test+blake3_" + svp::exec::blake3_hex(digest).substr(0, 12),
          .bundle_blake3 = digest};
}

// Maps a diarization run's windows as diarize.window tasks on `runtime`, last
// window first. Windows `map_here` picks are left to the caller, as when a
// task cannot deliver. Counts the windows tasks mapped in `tasks_run`.
inline svp::audio::DiarizationWindowDispatch dispatch_windows_as_tasks(
    TaskRuntime& runtime, std::size_t& tasks_run,
    std::function<bool(std::size_t)> map_here = [](std::size_t) { return false; }) {
  return [&runtime, &tasks_run, map_here = std::move(map_here)](
             const svp::audio::DiarizationWindowWork& work, const auto&)
             -> std::optional<std::vector<std::optional<svp::audio::DiarizationWindowMap>>> {
    DiarizeWindowTaskInputs inputs;
    inputs.build_session_id = "bs_test";
    inputs.audio = audio_ref(work.wav_path);
    inputs.model_ref = fake_ref(svp::models::kSherpaOnnxDiarizationModelId);
    inputs.work = work;
    inputs.sherpa_library = loaded_sherpa_library_identity().value();
    std::vector<std::optional<svp::audio::DiarizationWindowMap>> maps(work.window_count);
    for (std::size_t window = work.window_count; window-- > 0;) {
      if (map_here(window)) continue;
      const svp::exec::TaskSpec spec = make_diarize_window_task_spec(inputs, window);
      auto [result, payloads] = runtime.run(spec, work.wav_path);
      if (result.status != svp::exec::TaskStatus::succeeded) {
        throw std::runtime_error("diarize.window failed: " +
                                 (result.error ? result.error->message : std::string()));
      }
      maps[window] = read_diarize_window_output(spec, result.outputs, payloads);
      if (maps[window].has_value()) {
        ++tasks_run;
      } else if (!runtime.records_start_failures()) {
        throw std::runtime_error("a worker-side window must map or fail the task");
      }
    }
    return maps;
  };
}

}  // namespace svp::audio::tasks::test
