// When the OCR stage splits into frame batches (engine/ocr_frame_batch_plan
// .hpp): with a plan that fixes OCR's thread counts, however few cores the
// host has, every batch carries them. A plan that leaves a count to the
// runtime, as every plan made off macOS does, keeps the stage whole; it never
// fails the build.

#include "model_cache_test_fixture.hpp"
#include "pipeline_input_fixture.hpp"

#include "engine/ocr_frame_batch_plan.hpp"
#include "svp/media/media_ingest_plan.hpp"
#include "svp/media/media_probe.hpp"
#include "svp/models/reference_processor_model_ids.hpp"
#include "svp/models/thread_plan.hpp"

#include <cstdlib>
#include <filesystem>
#include <functional>
#include <iostream>
#include <string>
#include <unistd.h>

namespace {

namespace fs = std::filesystem;
namespace engine = svp::builder::engine;
using svp::models::kRuntimeChoosesThreadCount;
using svp::models::ThreadPlan;

constexpr int kRecognitionWorkers = 1;

void require(bool condition, const std::string& message) {
  if (!condition) {
    std::cerr << "FAIL: " << message << "\n";
    std::exit(1);
  }
}

// A package build of a three-second clip whose only ready models are PP-OCR.
struct PackageBuild {
  svp::builder::BuildPipelineOptions options;
  svp::media::MediaIngestPlan media;
  nlohmann::json media_json;

  explicit PackageBuild(const fs::path& dir) {
    options.source_path = svp::builder::test::write_mock_media_file(dir).string();
    options.ffmpeg_path = "/bin/echo";  // answers -version
    options.model_cache_dir = dir / "model-cache";
    const std::string detector = svp::models::kPpOcrV6MediumDetectorModelId;
    const std::string recognizer = svp::models::kPpOcrV6MediumRecognizerModelId;
    for (const std::string& id : {detector, recognizer}) {
      (void)svp::builder::test::write_valid_model_bundle(options.model_cache_dir / id, id);
    }
    media = svp::media::build_media_ingest_plan(
        options.source_path,
        svp::media::load_media_probe_json(svp::builder::test::write_minimal_probe_json(dir)));
    media_json = svp::media::media_ingest_plan_to_json(media);
  }

  std::optional<engine::OcrWorkPlan> plan(const ThreadPlan& threads) const {
    return engine::plan_ocr_work(
        {.options = options,
         .stage_plan = svp::builder::execution_plan_for_stage(
             svp::builder::BuildStage::package_skeleton),
         .media_plan = media,
         .media_plan_json = media_json,
         .thread_plan = threads,
         .model_runtime_available = true});
  }
};

// The host's plan with every ONNX Runtime count explicit, as macOS makes it.
ThreadPlan explicit_plan(unsigned logical_cpus) {
  ThreadPlan plan = svp::models::resolve_local_thread_plan({logical_cpus}, kRecognitionWorkers);
  for (svp::models::OrtThreadCounts* counts : {&plan.ocr_detection, &plan.ocr_recognition}) {
    if (counts->intra_op == kRuntimeChoosesThreadCount) counts->intra_op = 1;
    if (counts->inter_op == kRuntimeChoosesThreadCount) counts->inter_op = 1;
  }
  return plan;
}

std::size_t batches_of(std::optional<engine::OcrWorkPlan> work) {
  return engine::make_ocr_frame_batch_plan(std::move(*work), {}, "bs_test", {}).nodes.size();
}

void test_explicit_counts_split_on_any_core_count(const PackageBuild& build) {
  // 0: the host cannot report its core count.
  for (const unsigned logical_cpus : {0U, 1U, 2U, 3U, 4U}) {
    const std::string host = std::to_string(logical_cpus) + " logical CPUs";
    std::optional<engine::OcrWorkPlan> work = build.plan(explicit_plan(logical_cpus));
    require(work.has_value(), host + ": the stage splits");
    require(work->pp_ocr.det_threads.intra_op >= 1 && work->pp_ocr.rec_threads.intra_op >= 1,
            host + ": the batches' thread counts are explicit");
    require(batches_of(std::move(work)) > 0, host + ": the batches are made");
  }
}

// The plan this platform makes for itself, whatever it can name.
void test_host_plan_never_fails(const PackageBuild& build) {
  for (const unsigned logical_cpus : {0U, 1U, 2U, 3U, 4U}) {
    const ThreadPlan threads =
        svp::models::resolve_local_thread_plan({logical_cpus}, kRecognitionWorkers);
    if (std::optional<engine::OcrWorkPlan> work = build.plan(threads)) {
      require(batches_of(std::move(work)) > 0, "a split stage has batches");
    }
  }
}

void test_runtime_chosen_counts_keep_the_stage_whole(const PackageBuild& build) {
  const std::function<int&(ThreadPlan&)> counts[] = {
      [](ThreadPlan& plan) -> int& { return plan.ocr_detection.intra_op; },
      [](ThreadPlan& plan) -> int& { return plan.ocr_detection.inter_op; },
      [](ThreadPlan& plan) -> int& { return plan.ocr_recognition.intra_op; },
      [](ThreadPlan& plan) -> int& { return plan.ocr_recognition.inter_op; }};
  for (const auto& count : counts) {
    ThreadPlan threads = explicit_plan(1);
    count(threads) = kRuntimeChoosesThreadCount;
    require(!build.plan(threads).has_value(),
            "a count left to the runtime is not handed to batches");
  }
}

}  // namespace

int main() {
  const fs::path dir =
      fs::temp_directory_path() / ("svp-ocr-work-plan-tests-" + std::to_string(::getpid()));
  fs::create_directories(dir);
  const PackageBuild build(dir);
  test_explicit_counts_split_on_any_core_count(build);
  test_host_plan_never_fails(build);
  test_runtime_chosen_counts_keep_the_stage_whole(build);
  fs::remove_all(dir);
  std::cout << "ocr work plan tests passed\n";
  return 0;
}
