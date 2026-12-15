// Output path policy for builder artifacts.
//
// 1. Every spelling of an output path must behave the same: a bare filename
//    ("clip.svp") is "./clip.svp", and nested relative or absolute paths get
//    their missing parent directories created.
// 2. A package or artifact that cannot be written must fail the command with a
//    non-zero exit status and must never print a success line.
// 3. A build stopped by a failing stage writes no artifact and fails the same
//    way, and its run report does not say it succeeded.
// 4. A package draft the strict validator refuses is never published: the
//    destination keeps what it held and the recovery journal is kept.
//
// Synthetic media never yields a strictly valid package, so the checks of
// output paths publish every draft (accepting_draft_verdict.hpp); the
// refusal checks keep the strict validator's verdict.
//
// argv[1] is the svp-builder test host that publishes every draft and argv[2]
// the one that keeps the strict verdict, used for the command-line checks.

#include "accepting_draft_verdict.hpp"
#include "fake_embedding_generator.hpp"
#include "svp/builder/build_pipeline.hpp"
#include "svp/builder/interlace.hpp"
#include "svp/exec/journal_layout.hpp"
#include "svp/package/output_directory.hpp"

#include "builder_command_test_support.hpp"
#include "model_cache_test_fixture.hpp"
#include "pipeline_input_fixture.hpp"
#include "real_media_fixture.hpp"

#include <nlohmann/json.hpp>

#include <cassert>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <optional>
#include <string>
#include <vector>
#include <unistd.h>

namespace {

namespace fs = std::filesystem;

using svp::builder::test::CommandResult;
using svp::builder::test::read_file;

// Directory permissions that allow listing and traversal but not creating
// entries, used to force artifact writes to fail.
constexpr fs::perms kReadOnlyDirectory =
    fs::perms::owner_read | fs::perms::owner_exec;

class ScopedCwd {
 public:
  explicit ScopedCwd(const fs::path& path) : saved_(fs::current_path()) {
    fs::create_directories(path);
    fs::current_path(path);
  }
  ~ScopedCwd() { fs::current_path(saved_); }

 private:
  fs::path saved_;
};

class ReadOnlyDirectory {
 public:
  explicit ReadOnlyDirectory(const fs::path& path) : path_(path) {
    fs::create_directories(path_);
    fs::permissions(path_, kReadOnlyDirectory, fs::perm_options::replace);
  }
  ~ReadOnlyDirectory() {
    fs::permissions(path_, fs::perms::owner_all, fs::perm_options::replace);
  }
  const fs::path& path() const { return path_; }

 private:
  fs::path path_;
};

// One way a user can spell an output path, relative to the process cwd.
struct OutputSpelling {
  std::string label;
  std::function<fs::path(const fs::path& cwd, const std::string& name)> make;
};

std::vector<OutputSpelling> output_spellings() {
  return {
      {"bare", [](const fs::path&, const std::string& name) {
         return fs::path(name);
       }},
      {"dot", [](const fs::path&, const std::string& name) {
         return fs::path(".") / name;
       }},
      {"nested", [](const fs::path&, const std::string& name) {
         return fs::path("nested") / "deeper" / name;
       }},
      {"absolute", [](const fs::path& cwd, const std::string& name) {
         return cwd / "absolute-parent" / name;
       }},
  };
}

fs::path make_root() {
  const fs::path root = fs::temp_directory_path() /
                        ("svp-output-path-tests-" + std::to_string(::getpid()));
  fs::remove_all(root);
  fs::create_directories(root);
  return root;
}

struct PipelineInputs {
  fs::path media;
  fs::path model_cache;
  // Only in the real-media run.
  std::optional<svp::builder::test::RealMedia> real;
};

PipelineInputs write_pipeline_inputs(const fs::path& root) {
  const fs::path inputs = root / "inputs";
  fs::create_directories(inputs);
  return {
      .media = svp::builder::test::write_mock_media_file(inputs),
      .model_cache =
          svp::builder::test::write_embedding_model_cache(inputs / "model-cache"),
      .real = std::nullopt,
  };
}

// Which verdict a package draft gets.
enum class DraftVerdict { publish_every_draft, strict };

svp::builder::BuildPipelineResult run_package_build(
    const PipelineInputs& inputs, const fs::path& output_path,
    DraftVerdict verdict = DraftVerdict::publish_every_draft) {
  svp::builder::BuildPipelineOptions options;
  // Synthetic media has no model bundles: deterministic inference.
  options.embedding_generator = svp::builder::test::generate_fake_embeddings;
  if (verdict == DraftVerdict::publish_every_draft) {
    options.draft_verdict = svp::builder::test::accept_every_draft;
  }
  options.source_path = inputs.real->clip.string();
  options.ffprobe_path = inputs.real->ffprobe.string();
  options.ffmpeg_path = inputs.real->ffmpeg.string();
  options.output_path = output_path;
  options.model_cache_dir = inputs.model_cache;
  options.stop_after = svp::builder::BuildStage::package_skeleton;
  options.force_single_speaker = true;
  return svp::builder::BuildPipeline{}.run(options);
}

svp::builder::InterlaceCreateResult run_core_only_svpi(
    const PipelineInputs& inputs, const fs::path& output_path) {
  svp::builder::InterlaceCreateOptions options;
  options.source_path = inputs.media.string();
  options.output_path = output_path.string();
  options.ffprobe_path = "/usr/bin/true";
  options.compute_chunk_proof = false;
  options.core_only_diagnostic = true;
  return svp::builder::interlace_create(options);
}

CommandResult run_builder(const fs::path& builder,
                          const std::vector<std::string>& args,
                          const fs::path& capture_dir) {
  return svp::builder::test::run_builder(builder, args, capture_dir,
                                        []([[maybe_unused]] bool ok, const char*) { assert(ok); });
}

bool printed_success(const CommandResult& result) {
  return result.out.find(" created") != std::string::npos;
}

void fail(const std::string& message, const CommandResult& result) {
  std::cerr << message << "\nexit=" << result.exit_code
            << "\nstdout:\n" << result.out << "\nstderr:\n" << result.err
            << "\n";
  std::abort();
}

// --- ensure_parent_directory -------------------------------------------------

void test_parent_directory_policy_accepts_every_spelling(const fs::path& root) {
  const fs::path cwd = root / "policy";
  ScopedCwd scoped(cwd);
  for (const auto& spelling : output_spellings()) {
    const fs::path output = spelling.make(cwd, "artifact.bin");
    svp::package::ensure_parent_directory(output);
    const fs::path parent = output.parent_path();
    assert(parent.empty() || fs::is_directory(parent));
    std::ofstream(output) << "x";
    assert(fs::exists(output));
  }
  std::cout << "  test_parent_directory_policy_accepts_every_spelling passed\n";
}

// --- in-process pipeline and interlace writers -------------------------------

void test_package_build_accepts_every_output_spelling(
    const fs::path& root, const PipelineInputs& inputs) {
  std::optional<int> reference_exit;
  for (const auto& spelling : output_spellings()) {
    const fs::path cwd = root / ("package-" + spelling.label);
    ScopedCwd scoped(cwd);
    const fs::path output = spelling.make(cwd, "clip.svp");
    const auto result = run_package_build(inputs, output);
    if (result.failure != svp::builder::BuildPipelineFailure::none ||
        !fs::is_regular_file(output)) {
      std::cerr << spelling.label << ": package not written, exit="
                << result.exit_code << " " << result.error_message << "\n";
      std::abort();
    }
    // Every spelling must produce the same verdict as every other.
    if (!reference_exit) reference_exit = result.exit_code;
    assert(result.exit_code == *reference_exit);
  }
  std::cout << "  test_package_build_accepts_every_output_spelling passed\n";
}

void test_package_write_failure_fails_the_build(
    const fs::path& root, const PipelineInputs& inputs) {
  ReadOnlyDirectory locked(root / "package-readonly");
  const fs::path output = locked.path() / "clip.svp";
  const auto result = run_package_build(inputs, output);
  assert(result.exit_code == svp::builder::kBuildFailedExitCode);
  assert(result.failure == svp::builder::BuildPipelineFailure::package_write);
  assert(!fs::exists(output));
  std::cout << "  test_package_write_failure_fails_the_build passed\n";
}

void test_svpi_create_accepts_every_output_spelling(
    const fs::path& root, const PipelineInputs& inputs) {
  for (const auto& spelling : output_spellings()) {
    const fs::path cwd = root / ("svpi-" + spelling.label);
    ScopedCwd scoped(cwd);
    const fs::path output = spelling.make(cwd, "clip.svpi");
    const auto result = run_core_only_svpi(inputs, output);
    if (!result.success || !fs::is_regular_file(output)) {
      std::cerr << spelling.label << ": svpi not written: "
                << result.error_message << "\n";
      std::abort();
    }
  }
  std::cout << "  test_svpi_create_accepts_every_output_spelling passed\n";
}

void test_svpi_write_failure_fails_create(const fs::path& root,
                                          const PipelineInputs& inputs) {
  ReadOnlyDirectory locked(root / "svpi-readonly");
  const fs::path output = locked.path() / "clip.svpi";
  const auto result = run_core_only_svpi(inputs, output);
  assert(!result.success);
  assert(!fs::exists(output));
  std::cout << "  test_svpi_write_failure_fails_create passed\n";
}

// A destination that already holds a file, and what it holds.
std::string write_previous_output(const fs::path& output) {
  fs::create_directories(output.parent_path());
  const std::string previous = "previous output";
  std::ofstream(output) << previous;
  return previous;
}

void test_package_build_refuses_an_invalid_draft(
    const fs::path& root, const PipelineInputs& inputs) {
  const fs::path output = root / "package-refused" / "clip.svp";
  const std::string previous = write_previous_output(output);
  const auto result = run_package_build(inputs, output, DraftVerdict::strict);
  assert(result.failure == svp::builder::BuildPipelineFailure::none);
  assert(result.exit_code != 0);
  assert(!result.validation_errors.empty());
  assert(read_file(output) == previous);
  assert(fs::is_directory(svp::exec::journal_layout_for(output).root));
  std::cout << "  test_package_build_refuses_an_invalid_draft passed\n";
}

// --- command line -----------------------------------------------------------

std::vector<std::string> build_args(const PipelineInputs& inputs,
                                    const fs::path& output) {
  return {"build", inputs.real->clip.string(),
          "--ffprobe", inputs.real->ffprobe.string(),
          "--ffmpeg", inputs.real->ffmpeg.string(),
          "--model-cache", inputs.model_cache.string(),
          "--force-single-speaker",
          "--progress", "none",
          "--out", output.string()};
}

std::vector<std::string> interlace_create_args(const PipelineInputs& inputs,
                                               const fs::path& output) {
  return {"interlace", "create", inputs.media.string(),
          "--ffprobe", "/usr/bin/true",
          "--core-only-diagnostic",
          "--progress", "none",
          "--out", output.string()};
}

void test_cli_build_accepts_every_output_spelling(
    const fs::path& builder, const fs::path& root,
    const PipelineInputs& inputs) {
  std::optional<int> reference_exit;
  for (const auto& spelling : output_spellings()) {
    const fs::path cwd = root / ("cli-build-" + spelling.label);
    ScopedCwd scoped(cwd);
    const fs::path output = spelling.make(cwd, "clip.svp");
    const auto result =
        run_builder(builder, build_args(inputs, output), root / "capture");
    if (!fs::is_regular_file(output)) {
      fail(spelling.label + ": build did not write the package", result);
    }
    if (result.err.find("create_directories") != std::string::npos) {
      fail(spelling.label + ": empty parent directory was created", result);
    }
    if (!reference_exit) reference_exit = result.exit_code;
    if (result.exit_code != *reference_exit) {
      fail(spelling.label + ": exit differs between spellings", result);
    }
    if (printed_success(result) != (result.exit_code == 0)) {
      fail(spelling.label + ": success line disagrees with exit", result);
    }
  }
  std::cout << "  test_cli_build_accepts_every_output_spelling passed\n";
}

void test_cli_build_refuses_an_invalid_draft(const fs::path& strict_builder,
                                             const fs::path& root,
                                             const PipelineInputs& inputs) {
  const fs::path output = root / "cli-build-refused" / "clip.svp";
  const std::string previous = write_previous_output(output);
  auto args = build_args(inputs, output);
  args.push_back("--overwrite");
  const auto result = run_builder(strict_builder, args, root / "capture");
  if (result.exit_code == 0 || printed_success(result) || read_file(output) != previous ||
      !fs::is_directory(svp::exec::journal_layout_for(output).root)) {
    fail("a refused draft must fail the build, keep the destination and keep the journal",
         result);
  }
  std::cout << "  test_cli_build_refuses_an_invalid_draft passed\n";
}

void test_cli_build_write_failure_exits_nonzero_silently(
    const fs::path& builder, const fs::path& root,
    const PipelineInputs& inputs) {
  ReadOnlyDirectory locked(root / "cli-build-readonly");
  const fs::path output = locked.path() / "clip.svp";
  const auto result =
      run_builder(builder, build_args(inputs, output), root / "capture");
  if (result.exit_code == 0 || printed_success(result) ||
      fs::exists(output) ||
      result.err.find("failed to write SVP package") == std::string::npos) {
    fail("unwritable build output must fail without a success line", result);
  }
  std::cout << "  test_cli_build_write_failure_exits_nonzero_silently passed\n";
}

void test_cli_svpi_accepts_every_output_spelling(
    const fs::path& builder, const fs::path& root,
    const PipelineInputs& inputs) {
  for (const auto& spelling : output_spellings()) {
    const fs::path cwd = root / ("cli-svpi-" + spelling.label);
    ScopedCwd scoped(cwd);
    const fs::path output = spelling.make(cwd, "clip.svpi");
    const auto result = run_builder(
        builder, interlace_create_args(inputs, output), root / "capture");
    if (result.exit_code != 0 || !printed_success(result) ||
        !fs::is_regular_file(output)) {
      fail(spelling.label + ": interlace create failed", result);
    }
  }
  std::cout << "  test_cli_svpi_accepts_every_output_spelling passed\n";
}

void test_cli_svpi_write_failure_exits_nonzero_silently(
    const fs::path& builder, const fs::path& root,
    const PipelineInputs& inputs) {
  ReadOnlyDirectory locked(root / "cli-svpi-readonly");
  const fs::path output = locked.path() / "clip.svpi";
  const auto result = run_builder(
      builder, interlace_create_args(inputs, output), root / "capture");
  if (result.exit_code == 0 || printed_success(result) || fs::exists(output)) {
    fail("unwritable svpi output must fail without a success line", result);
  }
  std::cout << "  test_cli_svpi_write_failure_exits_nonzero_silently passed\n";
}

// `build --output-format svpi` without --allow-fallback-diarization or
// --force-single-speaker, on media diarization cannot run on: the transcribe
// stage stops the build.
void test_cli_svpi_build_fails_when_a_stage_stops_it(
    const fs::path& builder, const fs::path& root,
    const PipelineInputs& inputs) {
  const fs::path cwd = root / "cli-svpi-stage-stops";
  ScopedCwd scoped(cwd);
  const fs::path output = cwd / "clip.svpi";
  const fs::path report_path = cwd / "report.json";
  const auto result = run_builder(
      builder,
      {"build", inputs.real->clip.string(),
       "--output-format", "svpi",
       "--ffprobe", inputs.real->ffprobe.string(),
       "--ffmpeg", inputs.real->ffmpeg.string(),
       "--model-cache", inputs.model_cache.string(),
       "--progress", "none",
       "--run-report", report_path.string(),
       "--out", output.string()},
      root / "capture");
  if (result.exit_code == 0 || printed_success(result) || fs::exists(output) ||
      result.err.find("diarization") == std::string::npos) {
    fail("a build stopped by a stage must fail, say why, and write no SVPI", result);
  }
  const nlohmann::json report = nlohmann::json::parse(read_file(report_path));
  bool diarization_failed = false;
  for (const nlohmann::json& stage : report.at("stages")) {
    if (stage.at("stage") != "diarization") continue;
    for (const nlohmann::json& span : stage.at("spans")) {
      diarization_failed = diarization_failed || span.at("end") == "failed";
    }
  }
  if (report.at("status") == "succeeded" || report.at("exit_code") == 0 ||
      !diarization_failed) {
    fail("the run report must record the failed build and stage: " + report.dump(),
         result);
  }
  std::cout << "  test_cli_svpi_build_fails_when_a_stage_stops_it passed\n";
}

// The same stop in a package build: the reason is on stderr once, whatever
// the stage's own lines did. An SVPI build reports it only in its own words.
void test_cli_build_says_once_why_a_stage_stopped_it(
    const fs::path& builder, const fs::path& root,
    const PipelineInputs& inputs) {
  // Every stage exit's error code (src/engine/stage_task_registry.hpp).
  const std::string stage_exit_code = "stage_exit_status";
  const auto occurrences = [](const std::string& text, const std::string& part) {
    std::size_t count = 0;
    for (std::size_t at = text.find(part); at != std::string::npos;
         at = text.find(part, at + part.size())) {
      ++count;
    }
    return count;
  };
  for (const std::string format : {"svp", "svpi"}) {
    const fs::path cwd = root / ("cli-stage-stops-" + format);
    ScopedCwd scoped(cwd);
    const fs::path output = cwd / ("clip." + format);
    const auto result = run_builder(
        builder,
        {"build", inputs.real->clip.string(),
         "--output-format", format,
         "--ffprobe", inputs.real->ffprobe.string(),
         "--ffmpeg", inputs.real->ffmpeg.string(),
         "--model-cache", inputs.model_cache.string(),
         "--progress", "none",
         "--out", output.string()},
        root / "capture");
    if (result.exit_code != svp::builder::kBuildFailedExitCode || fs::exists(output) ||
        occurrences(result.err, stage_exit_code) != 1) {
      fail("a build stopped by a stage must say why once", result);
    }
  }
  std::cout << "  test_cli_build_says_once_why_a_stage_stopped_it passed\n";
}

void test_cli_run_report_accepts_bare_filename(const fs::path& builder,
                                               const fs::path& root,
                                               const PipelineInputs& inputs) {
  const fs::path cwd = root / "cli-report-bare";
  ScopedCwd scoped(cwd);
  auto args = interlace_create_args(inputs, "clip.svpi");
  args.insert(args.end(), {"--run-report", "report.json"});
  const auto result = run_builder(builder, args, root / "capture");
  if (result.exit_code != 0 || !printed_success(result) ||
      !fs::is_regular_file(cwd / "report.json")) {
    fail("bare --run-report filename must be written in the cwd", result);
  }
  std::cout << "  test_cli_run_report_accepts_bare_filename passed\n";
}

void test_cli_run_report_write_failure_fails_command(
    const fs::path& builder, const fs::path& root,
    const PipelineInputs& inputs) {
  const fs::path cwd = root / "cli-report-readonly";
  ScopedCwd scoped(cwd);
  ReadOnlyDirectory locked(cwd / "locked");
  auto args = interlace_create_args(inputs, "clip.svpi");
  args.insert(args.end(),
              {"--run-report", (locked.path() / "report.json").string()});
  const auto result = run_builder(builder, args, root / "capture");
  if (result.exit_code == 0 || printed_success(result)) {
    fail("an unwritable --run-report must fail the command", result);
  }
  std::cout << "  test_cli_run_report_write_failure_fails_command passed\n";
}

}  // namespace

int main(int argc, char** argv) {
  const bool real_media = argc == 4 && argv[3] == svp::builder::test::kRealMediaFlag;
  if (argc != 3 && !real_media) {
    std::cerr << "usage: svp-builder-output-path-tests <publishing-builder> "
                 "<strict-builder> ["
              << svp::builder::test::kRealMediaFlag << "]\n";
    return 2;
  }
  const fs::path builder = fs::absolute(argv[1]);
  const fs::path strict_builder = fs::absolute(argv[2]);
  const fs::path root = make_root();
  PipelineInputs inputs = write_pipeline_inputs(root);
  if (real_media) {
    inputs.real = svp::builder::test::write_real_media(root / "inputs");
    if (inputs.real) {
      test_package_build_accepts_every_output_spelling(root, inputs);
      test_package_write_failure_fails_the_build(root, inputs);
      test_package_build_refuses_an_invalid_draft(root, inputs);
      test_cli_build_accepts_every_output_spelling(builder, root, inputs);
      test_cli_build_refuses_an_invalid_draft(strict_builder, root, inputs);
      test_cli_build_write_failure_exits_nonzero_silently(builder, root, inputs);
      test_cli_svpi_build_fails_when_a_stage_stops_it(builder, root, inputs);
      test_cli_build_says_once_why_a_stage_stopped_it(builder, root, inputs);
      std::cout << "All output path real-media tests passed.\n";
    }
    fs::remove_all(root);
    return 0;
  }

  std::cout << "Running output path tests...\n";
  test_parent_directory_policy_accepts_every_spelling(root);
  test_svpi_create_accepts_every_output_spelling(root, inputs);
  test_svpi_write_failure_fails_create(root, inputs);
  test_cli_svpi_accepts_every_output_spelling(builder, root, inputs);
  test_cli_svpi_write_failure_exits_nonzero_silently(builder, root, inputs);
  test_cli_run_report_accepts_bare_filename(builder, root, inputs);
  test_cli_run_report_write_failure_fails_command(builder, root, inputs);

  fs::remove_all(root);
  std::cout << "All output path tests passed.\n";
  return 0;
}
