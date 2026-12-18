// Reuse immutable spec inputs, never simulated results, for affected leaf
// kernels.
#include "blake3_stream.hpp"
#include "svp/audio/tasks/audio_task_environment.hpp"
#include "svp/builder/runtime_tools.hpp"
#include "svp/exec/output_digest.hpp"
#include "svp/exec/source_fingerprint.hpp"
#include "svp/exec/task_registry.hpp"
#include "svp/exec/worker/worker_layout.hpp"
#include "svp/models/cache.hpp"
#include "svp/vision/tasks/dispatched_vision_tasks.hpp"
#include "svp/vision/tasks/ocr_frame_batch_task.hpp"
#include "svp/vision/tasks/track_window_task.hpp"
#include "worker_reservation.hpp"
#include "workers/worker_model_view.hpp"
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
using namespace svp::exec;
namespace fs = std::filesystem;
using json = nlohmann::json;
using BenchmarkClock = std::chrono::steady_clock;
using namespace svp::vision::tasks;
void check(const fs::path &p, const ArtifactRef &ref) {
  if (fs::file_size(p) != ref.bytes)
    throw std::runtime_error("input length");
  std::ifstream f(p, std::ios::binary);
  svp::exec::detail::Blake3Stream h;
  std::vector<std::byte> data(BUFSIZ);
  while (f) {
    f.read(reinterpret_cast<char *>(data.data()), data.size());
    h.update(std::span(data).first(f.gcount()));
  }
  if (!f.eof() || h.finalize() != ref.blake3)
    throw std::runtime_error("input BLAKE3");
}
#include "capture_clock.hpp"
#include "stage_task.hpp"
int main(int argc, char **argv) try {
  if (argc == 2 && std::string_view(argv[1]) == "--reserve-worker")
    return svp::bench::run_worker_session(argv[0]);
  if (argc != 1)
    throw std::runtime_error("usage: svp-bench-tasks [--reserve-worker]");
  json req;
  std::cin >> req;
  if (req.contains("fingerprint")) {
    const auto source =
        fingerprint_source("source", req.at("fingerprint").get<std::string>());
    std::cout << artifact_ref_to_json(
                     ArtifactRef{.blake3 = source.blake3,
                                 .bytes = source.size_bytes,
                                 .media_type = "application/octet-stream",
                                 .role = "source"})
                     .dump()
              << '\n';
    return 0;
  }
  if (req.contains("worker_root")) {
    using svp::builder::RuntimeTool;
    using svp::builder::runtime_tool_spec;
    using namespace svp::exec::worker;
    const WorkerLayout layout{req.at("worker_root").get<std::string>()};
    const auto runtime = layout.current() / kRuntimeBundleDir;
    std::cout
        << json{{"current", layout.current().string()},
                {"runtimes", layout.runtimes().string()},
                {"program", layout.service_program().string()},
                {"manifest", runtime_manifest_path(layout.current()).string()},
                {"models", layout.models().string()},
                {"library", (layout.current() / kRuntimeLibraryDir).string()},
                {"ffmpeg", (runtime / runtime_tool_spec(RuntimeTool::ffmpeg).bundle_path).string()},
                {"ffprobe", (runtime / runtime_tool_spec(RuntimeTool::ffprobe).bundle_path).string()},
                {"sherpa", (runtime / runtime_tool_spec(RuntimeTool::sherpa_onnx).bundle_path).string()}}
               .dump()
        << '\n';
    return 0;
  }
  const fs::path scratch = req.at("scratch").get<std::string>();
  const fs::path output_dir = req.value("output_dir", scratch.string());
  if (req.contains("before")) {
    std::cout << package_task(req, scratch).dump();
    return 0;
  }
  if (req.contains("sherpa"))
    svp::audio::set_sherpa_lib_path(req.at("sherpa"));
  auto models = svp::models::model_cache_root();
  std::shared_ptr<svp::builder::workers::WorkerModelView> worker_models;
  std::function<fs::path(const TaskSpec &)> model_cache_for;
  if (req.contains("worker_models")) {
    worker_models = std::make_shared<svp::builder::workers::WorkerModelView>(
        req.at("worker_models").get<std::string>(), scratch);
    model_cache_for = [worker_models](const TaskSpec &spec) {
      return worker_models->cache_for(spec);
    };
  }
  fs::path ffmpeg = req.at("ffmpeg").get<std::string>();
  TaskTypeRegistry registry;
  std::map<Blake3Digest, std::vector<std::byte>> written;
  auto save = [&](std::span<const std::byte> b, std::string m, std::string r) {
    auto ref = make_artifact_ref(b, m, r);
    written.emplace(ref.blake3, std::vector<std::byte>(b.begin(), b.end()));
    return ref;
  };
  auto ocr = std::make_shared<PpOcrSessionPool>();
  register_ocr_frame_batch_task(registry,
                                {.model_cache_root = models,
                                 .ffmpeg_path = ffmpeg,
                                 .write_output = save,
                                 .model_cache_for = model_cache_for},
                                ocr);
  register_dispatched_vision_tasks(registry,
                                   {.model_cache_root = models,
                                    .model_cache_for = model_cache_for,
                                    .ffmpeg_path = ffmpeg,
                                    .scratch_dir = scratch,
                                    .write_output = save},
                                   ocr);
  register_track_window_task(registry, {.model_cache_root = models,
                                        .ffmpeg_path = ffmpeg,
                                        .write_output = save,
                                        .model_cache_for = model_cache_for});
  svp::audio::tasks::register_audio_tasks(registry,
                                          {.model_cache_root = models,
                                           .model_cache_for = model_cache_for,
                                           .scratch_dir = scratch,
                                           .write_output = save});
  std::map<Blake3Digest, fs::path> checked;
  json results = json::array();
  for (auto &job : req.at("jobs")) {
    auto spec = task_spec_from_json(job.at("spec"));
    ResolvedInputs inputs;
    for (auto &[name, ref] : spec.inputs) {
      fs::path p =
          req.at("inputs").at(blake3_hex(ref.blake3)).get<std::string>();
      if (checked.emplace(ref.blake3, p).second)
        check(p, ref);
      inputs[name] = {ref, p};
    }
    auto t = BenchmarkClock::now();
    auto result = registry.execute(spec, inputs, CancellationToken{});
    double elapsed =
        std::chrono::duration<double, std::milli>(BenchmarkClock::now() - t)
            .count();
    if (result.status != TaskStatus::succeeded)
      throw std::runtime_error("task failed: " +
                               task_result_to_json(result).dump());
    if (job.contains("result")) {
      auto old = task_result_from_json(job.at("result"));
      if (result.outputs != old.outputs ||
          result.output_digest != old.output_digest)
        throw std::runtime_error("changed task output " + spec.task_id);
    }
    for (auto &ref : result.outputs) {
      const auto &bytes = written.at(ref.blake3);
      fs::path path = output_dir / blake3_hex(ref.blake3);
      if (!fs::exists(path)) {
        std::ofstream f(path, std::ios::binary);
        f.write(reinterpret_cast<const char *>(bytes.data()), bytes.size());
        f.close();
        if (!f)
          throw std::runtime_error("write failure");
      }
    }
    written.clear();
    results.push_back({{"task", spec.task_id},
                       {"elapsed_ms", elapsed},
                       {"result", task_result_to_json(result)}});
  }
  std::cout << results.dump() << '\n';
  return 0;
} catch (const std::exception &e) {
  std::cerr << e.what() << '\n';
  return 1;
}
