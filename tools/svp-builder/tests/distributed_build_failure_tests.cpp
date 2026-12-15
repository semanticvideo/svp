// How a --distributed build ends when it, or the supply of its workers, fails:
//
//   - a stage fails while workers are still being supplied: the supply is
//     stopped, and the stage's failure is reported, not the supply's;
//   - the supply fails once the build's own work has succeeded: the supply's
//     own message is reported, as it was thrown.
//
// Either way the journal's session is failed, and a journal that cannot be
// updated never replaces the failure that is reported. The second kind runs a
// whole build, so it decodes video (real_media_fixture.hpp).

#include "accepting_draft_verdict.hpp"
#include "fake_embedding_generator.hpp"
#include "journal_test_support.hpp"
#include "model_cache_test_fixture.hpp"
#include "no_frames_ffmpeg.hpp"
#include "pipeline_input_fixture.hpp"
#include "real_media_fixture.hpp"
#include "svp/builder/build_pipeline.hpp"
#include "svp/builder/distributed_execution.hpp"
#include "svp/exec/journal_layout.hpp"
#include "svp/models/reference_processor_model_ids.hpp"
#include "svp/models/runtime.hpp"
#include "svp/models/thread_plan.hpp"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <exception>
#include <filesystem>
#include <functional>
#include <future>
#include <iostream>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <utility>

namespace {

namespace fs = std::filesystem;
using svp::exec::test::expect;
using svp::exec::test::expect_equal;

constexpr std::string_view kSupplyFailure = "--require-workers 1: only 0 of 1 are ready";
// How long the fake supply waits for a cancel that never comes before it gives
// up, so a build that waits for its workers fails this test instead of hanging.
constexpr std::chrono::seconds kSupplyPatience{30};
constexpr std::chrono::milliseconds kSupplyPoll{5};

// A fleet without workers whose supply runs `supply` on a thread of its own.
class FakeFleet final : public svp::builder::DistributedExecution {
 public:
  using Supply = std::function<void(const svp::exec::CancellationToken&)>;
  explicit FakeFleet(Supply supply) : supply_(std::move(supply)) {}

  svp::builder::DistributedFleet prepare(
      const svp::builder::DistributedOcrWork& work) override {
    prepared = true;
    svp::builder::DistributedFleet fleet;
    fleet.coordinator_ocr_slots = 1;
    fleet.supply = std::async(std::launch::async, [this, token = work.cancellation] {
                     supply_(*token);
                   }).share();
    return fleet;
  }

  std::atomic<bool> prepared = false;

 private:
  Supply supply_;
};

// Fails as a fleet short of --require-workers does.
[[noreturn]] void fail_supply() {
  throw svp::builder::DistributedPreparationError(std::string(kSupplyFailure));
}

// Lets a supply wait until the build has written its index. The index stage
// runs alone, so `then`, run on its thread, can change the journal while
// nothing else writes to it.
class IndexCompletion final : public svp::builder::BuildProgressSink {
 public:
  explicit IndexCompletion(std::function<void()> then) : then_(std::move(then)) {}

  void emit(const svp::builder::ProgressEvent& event) override {
    if (event.stage_id == svp::builder::ProgressStageId::index &&
        event.kind == svp::builder::ProgressEventKind::stage_completed) {
      then_();
      const std::lock_guard lock(mutex_);
      completed_ = true;
      changed_.notify_all();
    }
  }

  void wait() {
    std::unique_lock lock(mutex_);
    if (!changed_.wait_for(lock, kSupplyPatience, [this] { return completed_; })) {
      throw std::runtime_error("the build never wrote its index");
    }
  }

 private:
  std::function<void()> then_;
  std::mutex mutex_;
  std::condition_variable changed_;
  bool completed_ = false;
};

std::string session_status(const fs::path& output) {
  return svp::exec::test::JournalDatabase(svp::exec::journal_layout_for(output).database)
      .value("SELECT status FROM build_session");
}

// From here on, the journal of `output` refuses any change of a session.
void refuse_session_updates(const fs::path& output) {
  sqlite3* database = nullptr;
  const fs::path path = svp::exec::journal_layout_for(output).database;
  const bool refused =
      sqlite3_open(path.c_str(), &database) == SQLITE_OK &&
      sqlite3_exec(database,
                   "CREATE TRIGGER refuse_update BEFORE UPDATE ON build_session "
                   "BEGIN SELECT RAISE(ABORT, 'session updates are refused'); END",
                   nullptr, nullptr, nullptr) == SQLITE_OK;
  sqlite3_close(database);
  expect(refused, "the journal accepts the refusing trigger");
}

// The model cache a build needs to plan OCR batches, which is what makes it
// prepare workers. The bundles verify but hold no real model, so OCR only
// reports that it could not start.
fs::path write_ocr_model_cache(const fs::path& root) {
  return svp::builder::test::write_embedding_model_cache(
      root, {svp::models::kPpOcrV6MediumDetectorModelId,
             svp::models::kPpOcrV6MediumRecognizerModelId});
}

// A distributed build's plan fixes OCR's thread counts; the host's own leaves
// them to the runtime off macOS, and its OCR then stays on this machine.
svp::models::ThreadPlan one_ocr_thread_plan() {
  constexpr int kRecognitionWorkers = 1;
  svp::models::ThreadPlan plan = svp::models::resolve_local_thread_plan(
      svp::models::detect_host_cpu_topology(), kRecognitionWorkers);
  plan.ocr_detection = {.intra_op = 1, .inter_op = 1};
  plan.ocr_recognition = {.intra_op = 1, .inter_op = 1};
  return plan;
}

svp::builder::BuildPipelineOptions package_build_options(
    const fs::path& dir, std::shared_ptr<svp::builder::DistributedExecution> fleet) {
  svp::builder::BuildPipelineOptions options;
  options.output_path = dir / "output.svp";
  options.staging_dir = dir / "staging";
  options.model_cache_dir = write_ocr_model_cache(dir / "model-cache");
  options.embedding_generator = svp::builder::test::generate_fake_embeddings;
  options.draft_verdict = svp::builder::test::accept_every_draft;
  options.stop_after = svp::builder::BuildStage::package_skeleton;
  options.force_single_speaker = true;
  options.thread_plan = one_ocr_thread_plan();
  options.distributed = std::move(fleet);
  return options;
}

void use_media(svp::builder::BuildPipelineOptions& options,
               const svp::builder::test::RealMedia& media) {
  options.source_path = media.clip.string();
  options.ffprobe_path = media.ffprobe.string();
  options.ffmpeg_path = media.ffmpeg.string();
}

void expect_processing_failure(const svp::builder::BuildPipelineResult& result) {
  expect(result.failure == svp::builder::BuildPipelineFailure::processing,
         "the build failed in processing: " + result.error_message);
  expect(result.exit_code == svp::builder::kBuildFailedExitCode, "the build's exit code");
}

// `break_journal`: the journal also refuses to record the failure.
void test_stage_failure_is_reported_over_a_pending_supply(bool break_journal) {
  const svp::exec::test::TemporaryDirectory scratch("svp-distributed-build-failure");
  const fs::path& dir = scratch.path;
  const fs::path source_path = svp::builder::test::write_mock_media_file(dir);
  const fs::path output = dir / "output.svp";
  std::atomic<bool> cancelled = false;
  const auto fleet = std::make_shared<FakeFleet>([&](const auto& token) {
    const auto give_up = std::chrono::steady_clock::now() + kSupplyPatience;
    while (!token.requested() && std::chrono::steady_clock::now() < give_up) {
      std::this_thread::sleep_for(kSupplyPoll);
    }
    cancelled = token.requested();
    if (break_journal) refuse_session_updates(output);
    fail_supply();
  });
  svp::builder::BuildPipelineOptions options = package_build_options(dir, fleet);
  options.source_path = source_path.string();
  options.probe_json_path = svp::builder::test::write_minimal_probe_json(dir).string();
  options.ffmpeg_path = svp::builder::test::write_no_frames_ffmpeg(dir).string();

  const auto result = svp::builder::BuildPipeline{}.run(options);

  expect(fleet->prepared, "the build prepared its workers");
  expect_processing_failure(result);
  expect(result.error_message.find(source_path.string()) != std::string::npos,
         "the colour stage's failure is the one reported: " + result.error_message);
  expect(result.error_message.find(kSupplyFailure) == std::string::npos,
         "the supply's failure does not replace it: " + result.error_message);
  expect(cancelled, "the pending supply was cancelled");
  expect_equal(session_status(output), break_journal ? "active" : "failed",
               "the journal's session status");
}

// The supply fails before publication, which waits for it: nothing is
// published, and the user sees the supply's own message.
void test_supply_failure_at_publication(const svp::builder::test::RealMedia& media,
                                        bool break_journal) {
  const svp::exec::test::TemporaryDirectory scratch("svp-distributed-publication");
  const fs::path output = scratch.path / "output.svp";
  // The index is built from every lane's results: only checking the draft and
  // publishing it come after.
  const auto sink = std::make_shared<IndexCompletion>([&] {
    if (break_journal) refuse_session_updates(output);
  });
  const auto fleet = std::make_shared<FakeFleet>([&](const auto&) {
    sink->wait();
    fail_supply();
  });
  svp::builder::BuildPipelineOptions options = package_build_options(scratch.path, fleet);
  use_media(options, media);
  options.progress_sink = sink;

  const auto result = svp::builder::BuildPipeline{}.run(options);

  expect(fleet->prepared, "the build prepared its workers");
  expect_processing_failure(result);
  expect_equal(result.error_message, kSupplyFailure, "the supply's own message");
  expect(!fs::exists(output), "nothing was published");
  expect_equal(session_status(output), break_journal ? "active" : "failed",
               "the journal's session status");
}

// A resumed build whose every task is already committed publishes nothing
// again, but its supply can still fail.
void test_supply_failure_after_every_task_was_committed(
    const svp::builder::test::RealMedia& media) {
  const svp::exec::test::TemporaryDirectory scratch("svp-distributed-resume");
  const fs::path output = scratch.path / "output.svp";
  svp::builder::BuildPipelineOptions options = package_build_options(
      scratch.path, std::make_shared<FakeFleet>([](const auto&) {}));
  use_media(options, media);
  const auto first = svp::builder::BuildPipeline{}.run(options);
  expect(first.failure == svp::builder::BuildPipelineFailure::none && fs::exists(output),
         "the first build published its package: " + first.error_message);

  // Fake models never yield a strictly valid package, so the journal is kept.
  options.journal_mode = svp::builder::RecoveryJournalMode::resume;
  const auto fleet = std::make_shared<FakeFleet>([](const auto&) { fail_supply(); });
  options.distributed = fleet;
  const auto result = svp::builder::BuildPipeline{}.run(options);

  expect(fleet->prepared, "the resumed build prepared its workers");
  expect_processing_failure(result);
  expect_equal(result.error_message, kSupplyFailure, "the supply's own message");
  expect_equal(session_status(output), "failed", "the journal's session status");
}

int run_real_media_tests() {
  const svp::exec::test::TemporaryDirectory scratch("svp-distributed-media");
  const auto media = svp::builder::test::write_real_media(scratch.path);
  if (!media) return 0;
  test_supply_failure_at_publication(*media, false);
  test_supply_failure_at_publication(*media, true);
  test_supply_failure_after_every_task_was_committed(*media);
  std::cout << "distributed build failure real-media tests passed\n";
  return 0;
}

}  // namespace

int main(int argc, char** argv) {
  if (!svp::models::OnnxSession::is_available()) {
    std::cout << "Skipping: a build without the model runtime prepares no workers\n";
    return 0;
  }
  try {
    if (argc == 2 && argv[1] == svp::builder::test::kRealMediaFlag) {
      return run_real_media_tests();
    }
    test_stage_failure_is_reported_over_a_pending_supply(false);
    test_stage_failure_is_reported_over_a_pending_supply(true);
  } catch (const std::exception& error) {
    std::cerr << "distributed build failure tests failed: " << error.what() << "\n";
    return 1;
  }
  std::cout << "distributed build failure tests passed\n";
  return 0;
}
