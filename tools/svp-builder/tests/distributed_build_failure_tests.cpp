// What a --distributed build does when one of its own stages fails while
// workers are still being supplied: it stops the supply, reports the stage's
// failure rather than the supply's, and records the session as failed.

#include "accepting_draft_verdict.hpp"
#include "fake_embedding_generator.hpp"
#include "journal_test_support.hpp"
#include "model_cache_test_fixture.hpp"
#include "pipeline_input_fixture.hpp"
#include "svp/builder/build_pipeline.hpp"
#include "svp/builder/distributed_execution.hpp"
#include "svp/exec/journal_layout.hpp"
#include "svp/models/reference_processor_model_ids.hpp"
#include "svp/models/runtime.hpp"

#include <atomic>
#include <chrono>
#include <exception>
#include <filesystem>
#include <future>
#include <iostream>
#include <memory>
#include <string>
#include <string_view>
#include <thread>

namespace {

namespace fs = std::filesystem;
using svp::exec::test::expect;
using svp::exec::test::expect_equal;

constexpr std::string_view kSupplyFailure = "no worker became ready";
// How long the fake supply waits for a cancel that never comes before it gives
// up, so a build that waits for its workers fails this test instead of hanging.
constexpr std::chrono::seconds kSupplyPatience{30};
constexpr std::chrono::milliseconds kSupplyPoll{5};

// A fleet whose one supply is still copying when the build fails. It ends only
// when the build cancels it, and then fails as a short fleet does.
class PendingSupply final : public svp::builder::DistributedExecution {
 public:
  svp::builder::DistributedFleet prepare(
      const svp::builder::DistributedOcrWork& work) override {
    prepared = true;
    svp::builder::DistributedFleet fleet;
    fleet.coordinator_ocr_slots = 1;
    fleet.supply = std::async(std::launch::async, [this, token = work.cancellation] {
                     const auto give_up = std::chrono::steady_clock::now() + kSupplyPatience;
                     while (!token->requested() && std::chrono::steady_clock::now() < give_up) {
                       std::this_thread::sleep_for(kSupplyPoll);
                     }
                     cancelled = token->requested();
                     throw svp::builder::DistributedPreparationError(std::string(kSupplyFailure));
                   }).share();
    return fleet;
  }

  std::atomic<bool> prepared = false;
  std::atomic<bool> cancelled = false;
};

// The model cache a build needs to plan OCR batches, which is what makes it
// prepare workers. No model runs: the build fails before any OCR.
fs::path write_ocr_model_cache(const fs::path& root) {
  using svp::builder::test::write_valid_model_bundle;
  const std::string detector = svp::models::kPpOcrV6MediumDetectorModelId;
  const std::string recognizer = svp::models::kPpOcrV6MediumRecognizerModelId;
  svp::builder::test::write_model_lock(
      root, {write_valid_model_bundle(root / detector, detector),
             write_valid_model_bundle(root / recognizer, recognizer)});
  return root;
}

void test_stage_failure_is_reported_over_a_pending_supply() {
  const svp::exec::test::TemporaryDirectory scratch("svp-distributed-build-failure");
  const fs::path& dir = scratch.path;
  const fs::path source_path = svp::builder::test::write_mock_media_file(dir);
  const fs::path package_path = dir / "output.svp";
  const auto fleet = std::make_shared<PendingSupply>();

  svp::builder::BuildPipelineOptions options;
  options.source_path = source_path.string();
  options.probe_json_path = svp::builder::test::write_minimal_probe_json(dir).string();
  options.ffmpeg_path = "/bin/echo";  // answers -version, decodes nothing
  options.output_path = package_path;
  options.staging_dir = dir / "staging";
  options.model_cache_dir = write_ocr_model_cache(dir / "model-cache");
  options.embedding_generator = svp::builder::test::generate_fake_embeddings;
  options.draft_verdict = svp::builder::test::accept_every_draft;
  options.stop_after = svp::builder::BuildStage::package_skeleton;
  options.force_single_speaker = true;
  options.distributed = fleet;

  std::string thrown;
  svp::builder::BuildPipelineResult result;
  try {
    result = svp::builder::BuildPipeline{}.run(options);
  } catch (const std::exception& error) {
    thrown = error.what();
  }

  expect(fleet->prepared, "the build prepared its workers");
  expect_equal(thrown, "", "the build reports its failure as a result");
  expect(result.failure == svp::builder::BuildPipelineFailure::processing,
         "the build failed in processing: " + result.error_message);
  expect(result.exit_code == svp::builder::kBuildFailedExitCode, "the build's exit code");
  expect(result.error_message.find(source_path.string()) != std::string::npos,
         "the colour stage's failure is the one reported: " + result.error_message);
  expect(result.error_message.find(kSupplyFailure) == std::string::npos,
         "the supply's failure does not replace it: " + result.error_message);
  expect(fleet->cancelled, "the pending supply was cancelled");

  const svp::exec::test::JournalDatabase journal(
      svp::exec::journal_layout_for(package_path).database);
  expect_equal(journal.value("SELECT status FROM build_session"), "failed",
               "the journal's session status");
}

}  // namespace

int main() {
  if (!svp::models::OnnxSession::is_available()) {
    std::cout << "Skipping: a build without the model runtime prepares no workers\n";
    return 0;
  }
  try {
    test_stage_failure_is_reported_over_a_pending_supply();
  } catch (const std::exception& error) {
    std::cerr << "distributed build failure tests failed: " << error.what() << "\n";
    return 1;
  }
  std::cout << "distributed build failure tests passed\n";
  return 0;
}
