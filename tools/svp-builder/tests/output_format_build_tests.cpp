// Builds of the SVPI and embedded SVPI output formats.
//
// 1. A build succeeds only with an SVPI that passed strict validation, and
//    interlace recombine only with a package that passed it.
// 2. An embedded SVPI build refuses, before any analysis and with exit
//    status 2, a source container SVPI embedding does not support and an
//    output suffix that does not match the source's container.
// 3. An embedded SVPI build's recovery journal holds the build lock for the
//    whole build, is resumed only when it is an embedded build's, and is
//    deleted once the output is written. A cancel stops the build before the
//    embedding, as a cancelled build that keeps the journal.
// 4. --quiet with JSON progress leaves only JSON progress on standard error
//    for an SVPI build.
// 5. An SVPI build whose package draft the strict validator refuses writes
//    no SVPI, leaves the destination as it was and keeps the journal.
//
// A build without model bundles never yields a strictly valid package, so the
// builds that check formats publish every draft (accepting_draft_verdict.hpp); the
// refusal check keeps the strict validator's verdict.
//
// argv[1] is the svp-builder test host that publishes every draft and argv[2]
// the one that keeps the strict verdict, used for the command-line checks.

#include "interlace/svpi_strict_outcome.hpp"
#include "transport/embed_step_journal.hpp"
#include "transport/embedded_output_preflight.hpp"
#include "transport/embedding_interrupt.hpp"
#include "build_interrupt.hpp"

#include "svp/builder/build_pipeline.hpp"
#include "svp/builder/embedded_svpi_transport.hpp"
#include "svp/exec/cancellation_token.hpp"
#include "svp/builder/interlace.hpp"
#include "svp/exec/journal_layout.hpp"
#include "svp/exec/journal_records.hpp"
#include "svp/exec/recovery_journal.hpp"

#include "builder_command_test_support.hpp"
#include "model_cache_test_fixture.hpp"
#include "pipeline_input_fixture.hpp"
#include "real_media_fixture.hpp"

#include <nlohmann/json.hpp>

#include <array>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <optional>
#include <sstream>
#include <string>
#include <vector>
#include <unistd.h>

namespace {

namespace fs = std::filesystem;

using svp::builder::test::CommandResult;
using svp::builder::test::read_file;

// Exit status of a command line the builder refuses before doing any work.
constexpr int kUsageExitCode = 2;

void require(bool condition, const std::string& what) {
  if (!condition) {
    std::cerr << "requirement failed: " << what << "\n";
    std::abort();
  }
}

fs::path make_root() {
  const fs::path root = fs::temp_directory_path() /
                        ("svp-output-format-tests-" + std::to_string(::getpid()));
  fs::remove_all(root);
  fs::create_directories(root);
  return root;
}

// An ISO BMFF file holding only an `ftyp` box whose major and compatible
// brand is `isom`, the brand of the plain MP4 family.
fs::path write_iso_bmff_mp4(const fs::path& path) {
  const std::array<std::uint8_t, 20> ftyp = {
      0x00, 0x00, 0x00, 0x14, 'f', 't', 'y', 'p', 'i', 's',
      'o', 'm', 0x00, 0x00, 0x02, 0x00, 'i', 's', 'o', 'm'};
  std::ofstream out(path, std::ios::binary);
  out.write(reinterpret_cast<const char*>(ftyp.data()), ftyp.size());
  return path;
}

CommandResult run_builder(const fs::path& builder, const std::vector<std::string>& args,
                          const fs::path& capture_dir) {
  return svp::builder::test::run_builder(builder, args, capture_dir, require);
}

void report_and_fail(const std::string& what, const CommandResult& result) {
  std::cerr << what << "\nexit=" << result.exit_code << "\nstdout:\n"
            << result.out << "\nstderr:\n" << result.err << "\n";
  std::abort();
}

struct PipelineInputs {
  fs::path media;
  fs::path probe;
  fs::path model_cache;
  // Only in the real-media run.
  std::optional<svp::builder::test::RealMedia> real;
};

PipelineInputs write_pipeline_inputs(const fs::path& root) {
  const fs::path inputs = root / "inputs";
  fs::create_directories(inputs);
  return {.media = svp::builder::test::write_mock_media_file(inputs),
          .probe = svp::builder::test::write_minimal_probe_json(inputs),
          .model_cache = svp::builder::test::write_embedding_model_cache(inputs / "model-cache"),
          .real = std::nullopt};
}

std::vector<std::string> build_args(const PipelineInputs& inputs, const fs::path& source,
                                    const fs::path& output, const std::string& format) {
  return {"build", source.string(),
          "--output-format", format,
          "--probe-json", inputs.probe.string(),
          "--ffprobe", "/usr/bin/true",
          "--ffmpeg", "/usr/bin/true",
          "--model-cache", inputs.model_cache.string(),
          "--force-single-speaker",
          "--out", output.string()};
}

// An SVPI build of decodable media, run through to the publication gate.
std::vector<std::string> svpi_build_args(const PipelineInputs& inputs,
                                         const fs::path& output) {
  return {"build", inputs.real->clip.string(),
          "--output-format", "svpi",
          "--ffprobe", inputs.real->ffprobe.string(),
          "--ffmpeg", inputs.real->ffmpeg.string(),
          "--model-cache", inputs.model_cache.string(),
          "--force-single-speaker",
          "--out", output.string()};
}

// --- 1. strict validation --------------------------------------------------

void test_svpi_failing_strict_validation_fails_the_build() {
  svp::builder::InterlaceCreateResult written_but_invalid;
  written_but_invalid.success = true;
  written_but_invalid.validator_passed = false;
  svp::builder::require_strictly_valid_svpi(written_but_invalid);
  require(!written_but_invalid.success, "an SVPI failing strict validation fails the build");
  require(!written_but_invalid.error_message.empty(), "the failure says why");

  svp::builder::InterlaceCreateResult refused;
  refused.error_message = "refused";
  refused.validation_errors = {{.code = "ERR_EXAMPLE", .message = "why", .path = "/entry"}};
  svp::builder::require_strictly_valid_svpi(refused);
  require(refused.error_message.starts_with("refused") &&
              refused.error_message.find("ERR_EXAMPLE /entry: why") != std::string::npos,
          "a refusal names the validation errors it carries");

  svp::builder::InterlaceCreateResult valid;
  valid.success = true;
  valid.validator_passed = true;
  svp::builder::require_strictly_valid_svpi(valid);
  require(valid.success && valid.error_message.empty(), "a valid SVPI succeeds");

  svp::builder::InterlaceCreateResult not_written;
  not_written.error_message = "write failed";
  const std::string original = not_written.error_message;
  svp::builder::require_strictly_valid_svpi(not_written);
  require(!not_written.success && not_written.error_message == original,
          "an SVPI that was not written keeps its own failure");
  std::cout << "  test_svpi_failing_strict_validation_fails_the_build passed\n";
}

// A core-only SVPI declares every section not generated, so the .svp
// recombined from it lacks the Core entries RC2 requires and always fails
// strict validation, whatever the media.
void test_cli_recombine_fails_when_the_package_fails_validation(const fs::path& builder,
                                                                const fs::path& root,
                                                                const PipelineInputs& inputs) {
  const fs::path dir = root / "cli-recombine";
  fs::create_directories(dir);
  const fs::path svpi = dir / "core-only.svpi";
  svp::builder::InterlaceCreateOptions create;
  create.source_path = inputs.media.string();
  create.output_path = svpi.string();
  create.ffprobe_path = "/usr/bin/true";
  create.core_only_diagnostic = true;
  require(svp::builder::interlace_create(create).success, "the core-only SVPI is written");

  const fs::path package = dir / "recombined.svp";
  const CommandResult result = run_builder(
      builder,
      {"interlace", "recombine", inputs.media.string(), svpi.string(),
       "--ffprobe", "/usr/bin/true", "--progress", "none", "--out", package.string()},
      dir / "capture");
  if (result.exit_code != svp::builder::kBuildFailedExitCode || !fs::exists(package)) {
    report_and_fail("a recombined package failing strict validation must fail the command "
                    "and stay for inspection",
                    result);
  }
  std::cout << "  test_cli_recombine_fails_when_the_package_fails_validation passed\n";
}

// --- 2. embedded output preflight ------------------------------------------

void test_embedded_preflight_defers_missing_source(const fs::path& root) {
  using svp::builder::detail::embedded_output_refusal;
  require(!embedded_output_refusal(root / "missing.mp4", root / "out.mp4"),
          "a missing source is left for the build to report");
  std::cout << "  test_embedded_preflight_defers_missing_source passed\n";
}

void require_refused_before_analysis(const fs::path& builder, const PipelineInputs& inputs,
                                     const fs::path& source, const fs::path& output,
                                     const fs::path& capture, const std::string& what) {
  const CommandResult result =
      run_builder(builder, build_args(inputs, source, output, "embedded-svpi"), capture);
  if (result.exit_code != kUsageExitCode || fs::exists(output) ||
      fs::exists(svp::exec::journal_layout_for(output).root)) {
    report_and_fail(what + ": must exit 2 before any build work", result);
  }
}

void test_cli_embedded_build_refuses_before_analysis(const fs::path& builder,
                                                     const fs::path& root,
                                                     const PipelineInputs& inputs) {
  const fs::path dir = root / "cli-preflight";
  fs::create_directories(dir);
  require_refused_before_analysis(builder, inputs, inputs.media, dir / "unsupported.mp4",
                                  dir / "capture", "an unsupported container");
  const fs::path mp4 = write_iso_bmff_mp4(dir / "source.mp4");
  require_refused_before_analysis(builder, inputs, mp4, dir / "suffix.mov", dir / "capture",
                                  "a mismatched output suffix");
  std::cout << "  test_cli_embedded_build_refuses_before_analysis passed\n";
}

// --- 3. embed step journal -------------------------------------------------

template <typename Action>
bool refused(Action action) {
  try {
    action();
  } catch (const std::exception&) {
    return true;
  }
  return false;
}

void test_cli_embedded_build_protects_unowned_workspace(const fs::path& builder,
                                                       const fs::path& root,
                                                       const PipelineInputs& inputs) {
  const fs::path dir = root / "unowned-workspace";
  const fs::path output = dir / "clip.mp4";
  const fs::path work = dir / "clip.mp4-embedding";
  fs::create_directories(work);
  const fs::path source = write_iso_bmff_mp4(work / "source.mp4");
  const std::string original = read_file(source);

  const auto args = build_args(inputs, source, output, "embedded-svpi");
  for (const std::string flag : {"", "--fresh"}) {
    auto command = args;
    if (!flag.empty()) {
      command.push_back(flag);
    }
    const CommandResult result = run_builder(builder, command, dir / "capture");
    if (result.exit_code != svp::builder::kBuildFailedExitCode || fs::exists(output) ||
        fs::exists(svp::exec::journal_layout_for(output).root) ||
        !fs::is_regular_file(source) || read_file(source) != original) {
      report_and_fail("a build without an owner journal must preserve an existing workspace",
                      result);
    }
  }
  std::cout << "  test_cli_embedded_build_protects_unowned_workspace passed\n";
}

void test_embed_step_journal_lifecycle(const fs::path& root) {
  using svp::builder::detail::EmbedStepJournal;
  using svp::builder::RecoveryJournalMode;
  const fs::path output = root / "journal" / "clip.mp4";
  const svp::exec::JournalLayout layout = svp::exec::journal_layout_for(output);

  require(refused([&] { (void)EmbedStepJournal::resume(output); }),
          "no journal: --resume is refused");
  {
    EmbedStepJournal step = EmbedStepJournal::begin(output, RecoveryJournalMode::require_new);
    require(fs::exists(layout.lock_file), "the build holds the journal's build lock file");
    require(refused([&] { (void)EmbedStepJournal::begin(output, RecoveryJournalMode::require_new); }),
            "a second build of the same output is refused");
    require(refused([&] { (void)EmbedStepJournal::begin(output, RecoveryJournalMode::fresh); }),
            "--fresh does not discard a journal another build holds");
    require(refused([&] { (void)EmbedStepJournal::resume(output); }),
            "a journal in use is not taken over");
    step.keep_failed();
  }
  require(fs::exists(layout.root), "a failed build keeps the journal");
  require(refused([&] { (void)EmbedStepJournal::begin(output, RecoveryJournalMode::require_new); }),
          "a kept journal stops a new build that did not pass --resume or --fresh");
  EmbedStepJournal::resume(output).keep_interrupted();
  require(fs::exists(layout.root), "an interrupted build keeps the journal");
  EmbedStepJournal::resume(output).finish();
  require(!fs::exists(layout.root), "a written output deletes the journal");
  std::cout << "  test_embed_step_journal_lifecycle passed\n";
}

void test_fresh_replaces_a_kept_journal(const fs::path& root) {
  using svp::builder::detail::EmbedStepJournal;
  const fs::path output = root / "journal-fresh" / "clip.mp4";
  EmbedStepJournal::begin(output, svp::builder::RecoveryJournalMode::require_new).keep_failed();
  EmbedStepJournal::begin(output, svp::builder::RecoveryJournalMode::fresh).finish();
  require(!fs::exists(svp::exec::journal_layout_for(output).root),
          "--fresh replaced the kept journal with the new build's");
  std::cout << "  test_fresh_replaces_a_kept_journal passed\n";
}

void test_resume_refuses_a_journal_of_another_build(const fs::path& root) {
  const fs::path output = root / "package-journal" / "clip.mp4";
  fs::create_directories(output.parent_path());
  {
    svp::exec::RecoveryJournal journal = svp::exec::RecoveryJournal::create(
        output,
        svp::exec::BuildSessionRecord{.id = "bs_test", .started_utc = "2026-01-01T00:00:00Z"},
        {});
    journal.record_task(svp::exec::JournalTaskRecord{.task_id = "svpi_write",
                                                     .task_type = "svpi_write"});
  }
  require(refused([&] { (void)svp::builder::detail::EmbedStepJournal::resume(output); }),
          "a journal that is not an embedded build's is not resumed as one");
  require(fs::exists(svp::exec::journal_layout_for(output).root),
          "that journal is left untouched");
  std::cout << "  test_resume_refuses_a_journal_of_another_build passed\n";
}

// A cancel that lands while or after the SVPI is built stops the build
// before the embedding, as a cancelled build with its journal kept.
void test_cancel_stops_the_build_before_the_embedding(const fs::path& root) {
  using svp::builder::detail::EmbedStepJournal;
  using svp::builder::detail::stop_before_embedding;
  const fs::path output = root / "cancel" / "clip.mp4";
  svp::exec::CancellationToken cancellation;
  svp::builder::EmbeddedTransportBuildResult result;
  result.output_path = output;

  EmbedStepJournal running =
      EmbedStepJournal::begin(output, svp::builder::RecoveryJournalMode::require_new);
  require(!stop_before_embedding(cancellation, running, result),
          "without a cancel the build goes on to the embedding");
  require(result.pipeline_failure == svp::builder::BuildPipelineFailure::none,
          "without a cancel the result is untouched");

  cancellation.request();
  require(stop_before_embedding(cancellation, running, result),
          "a cancel stops the build before the embedding");
  require(!result.success &&
              result.pipeline_failure == svp::builder::BuildPipelineFailure::cancelled &&
              result.pipeline_exit_code == svp::builder::cancelled_build_exit_code(),
          "the build ends cancelled, with the exit status of a cancelled build");
  EmbedStepJournal::resume(output).finish();
  std::cout << "  test_cancel_stops_the_build_before_the_embedding passed\n";
}

// --- 4. --quiet --------------------------------------------------------------

void test_cli_quiet_svpi_build_prints_only_json_progress(const fs::path& builder,
                                                         const fs::path& root,
                                                         const PipelineInputs& inputs) {
  require(::unsetenv("SVP_MEASURE") == 0, "could not unset timing diagnostics");
  const fs::path dir = root / "cli-quiet";
  fs::create_directories(dir);
  std::vector<std::string> args = svpi_build_args(inputs, dir / "clip.svpi");
  // Without speech models the transcript is blocked, and a sidecar cannot
  // establish transcript chunk, scene text or speaker voice coverage from it,
  // so the build omits chunks, scenes and voice by request.
  args.insert(args.end(), {"--progress", "json", "--quiet",
                           "--transcript-chunk-embeddings", "off",
                           "--scene-embeddings", "off",
                           "--voice-embeddings", "off"});
  const CommandResult result = run_builder(builder, args, dir / "capture");
  if (result.exit_code != 0) {
    report_and_fail("the quiet SVPI build must succeed", result);
  }
  if (result.out.find("SVP_MEASURE ") != std::string::npos ||
      result.err.find("SVP_MEASURE ") != std::string::npos) {
    report_and_fail("the default build must omit developer timing logs", result);
  }
  std::istringstream lines(result.err);
  std::string line;
  while (std::getline(lines, line)) {
    if (line.empty()) continue;
    const nlohmann::json event = nlohmann::json::parse(line, nullptr, false);
    if (event.is_discarded() || !event.is_object()) {
      report_and_fail("--quiet stderr holds a line that is not JSON progress", result);
    }
  }
  std::cout << "  test_cli_quiet_svpi_build_prints_only_json_progress passed\n";
}

// --- 5. publication gate ----------------------------------------------------

void test_cli_svpi_build_refuses_an_invalid_draft(const fs::path& strict_builder,
                                                  const fs::path& root,
                                                  const PipelineInputs& inputs) {
  const fs::path dir = root / "cli-svpi-refused";
  fs::create_directories(dir);
  const fs::path output = dir / "clip.svpi";
  const std::string previous = "previous output";
  std::ofstream(output) << previous;
  std::vector<std::string> args = svpi_build_args(inputs, output);
  args.insert(args.end(), {"--progress", "none", "--overwrite"});
  const CommandResult result = run_builder(strict_builder, args, dir / "capture");
  if (result.exit_code == 0 || read_file(output) != previous ||
      !fs::is_directory(svp::exec::journal_layout_for(output).root)) {
    report_and_fail("a refused draft must fail the SVPI build, keep the destination and "
                    "keep the journal",
                    result);
  }
  if (result.err.find("\n  ERR_") == std::string::npos) {
    report_and_fail("a refused SVPI build must name the validation errors", result);
  }
  std::cout << "  test_cli_svpi_build_refuses_an_invalid_draft passed\n";
}

}  // namespace

int main(int argc, char** argv) {
  const bool real_media = argc == 4 && argv[3] == svp::builder::test::kRealMediaFlag;
  if (argc != 3 && !real_media) {
    std::cerr << "usage: svp-builder-output-format-tests <publishing-builder> "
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
      test_cli_quiet_svpi_build_prints_only_json_progress(builder, root, inputs);
      test_cli_svpi_build_refuses_an_invalid_draft(strict_builder, root, inputs);
      std::cout << "All output format real-media tests passed!\n";
    }
    fs::remove_all(root);
    return 0;
  }

  std::cout << "Running output format build tests...\n";
  test_svpi_failing_strict_validation_fails_the_build();
  test_cli_recombine_fails_when_the_package_fails_validation(builder, root, inputs);
  test_embedded_preflight_defers_missing_source(root);
  test_cli_embedded_build_refuses_before_analysis(builder, root, inputs);
  test_cli_embedded_build_protects_unowned_workspace(builder, root, inputs);
  test_embed_step_journal_lifecycle(root);
  test_fresh_replaces_a_kept_journal(root);
  test_resume_refuses_a_journal_of_another_build(root);
  test_cancel_stops_the_build_before_the_embedding(root);
  fs::remove_all(root);
  std::cout << "All output format build tests passed!\n";
  return 0;
}
