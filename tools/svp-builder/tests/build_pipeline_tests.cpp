#include "accepting_draft_verdict.hpp"
#include "damaged_journal_resume_checks.hpp"
#include "fake_embedding_generator.hpp"
#include "svp/builder/build_pipeline.hpp"
#include "svp/validation/report.hpp"
#include "svp/builder/build_progress.hpp"
#include "svp/builder/progress_renderer.hpp"
#include "model_cache_test_fixture.hpp"
#include "no_frames_ffmpeg.hpp"
#include "pipeline_input_fixture.hpp"
#include "real_media_fixture.hpp"
#include "staging_cleanup.hpp"

#include <nlohmann/json.hpp>

#include <cassert>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <memory>
#include <optional>
#include <sstream>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace svp::package {
void merge_processor_records(const std::filesystem::path& processors_path,
                             const std::vector<nlohmann::json>& new_processors);
}

namespace {

void test_supported_stage_names_are_stable_and_ordered() {
  const std::vector<std::string_view> names =
      svp::builder::supported_build_stage_names();

  assert((names == std::vector<std::string_view>{
                       "media-ingest",
                       "audio",
                       "vision-plan",
                       "foundation-color",
                       "foundation-ocr",
                       "package",
                   }));
}

void test_stage_name_round_trip() {
  for (std::string_view name : svp::builder::supported_build_stage_names()) {
    const std::optional<svp::builder::BuildStage> stage =
        svp::builder::parse_build_stage(name);
    assert(stage.has_value());
    assert(svp::builder::build_stage_name(*stage) == name);
  }

  assert(!svp::builder::parse_build_stage(""));
  assert(!svp::builder::parse_build_stage("foundation-audio"));
}

void test_package_skeleton_alias_is_temporarily_supported() {
  const std::optional<svp::builder::BuildStage> canonical =
      svp::builder::parse_build_stage("package");
  const std::optional<svp::builder::BuildStage> alias =
      svp::builder::parse_build_stage("package-skeleton");

  assert(canonical.has_value());
  assert(alias.has_value());
  assert(*canonical == *alias);
  assert(svp::builder::build_stage_name(*alias) == "package");
}

void test_execution_plan_preserves_existing_stage_conditions() {
  using svp::builder::BuildStage;
  using svp::builder::execution_plan_for_stage;

  auto media_ingest = execution_plan_for_stage(BuildStage::media_ingest);
  assert(!media_ingest.run_audio);
  assert(!media_ingest.run_vision_plan);
  assert(!media_ingest.run_foundation_color);
  assert(!media_ingest.run_foundation_ocr);
  assert(!media_ingest.run_package_skeleton);

  auto audio = execution_plan_for_stage(BuildStage::audio);
  assert(audio.run_audio);
  assert(!audio.run_vision_plan);
  assert(!audio.run_foundation_color);
  assert(!audio.run_foundation_ocr);
  assert(!audio.run_package_skeleton);

  auto vision_plan = execution_plan_for_stage(BuildStage::vision_plan);
  assert(!vision_plan.run_audio);
  assert(vision_plan.run_vision_plan);
  assert(!vision_plan.run_foundation_color);
  assert(!vision_plan.run_foundation_ocr);
  assert(!vision_plan.run_package_skeleton);

  auto foundation_color = execution_plan_for_stage(BuildStage::foundation_color);
  assert(!foundation_color.run_audio);
  assert(!foundation_color.run_vision_plan);
  assert(foundation_color.run_foundation_color);
  assert(!foundation_color.run_foundation_ocr);
  assert(!foundation_color.run_package_skeleton);

  auto foundation_ocr = execution_plan_for_stage(BuildStage::foundation_ocr);
  assert(!foundation_ocr.run_audio);
  assert(!foundation_ocr.run_vision_plan);
  assert(!foundation_ocr.run_foundation_color);
  assert(foundation_ocr.run_foundation_ocr);
  assert(!foundation_ocr.run_package_skeleton);

  auto package_skeleton = execution_plan_for_stage(BuildStage::package_skeleton);
  assert(package_skeleton.run_audio);
  assert(!package_skeleton.run_vision_plan);
  assert(package_skeleton.run_foundation_color);
  assert(!package_skeleton.run_foundation_ocr);
  assert(package_skeleton.run_package_skeleton);
}

void test_default_staging_dir_is_under_temp_not_sibling() {
  const std::filesystem::path output_path = "out/example.foundation.json";
  const auto staging = svp::builder::default_staging_dir_for_output(output_path);
  const auto temp_base = std::filesystem::temp_directory_path();

  const auto staging_parent = staging.parent_path().string();
  const auto temp_str = temp_base.string();
  assert(staging_parent == temp_str ||
         staging_parent + "/" == temp_str ||
         staging_parent == temp_str + "/");

  assert(staging.filename().string().find("svp-builder-") == 0);
  assert(staging.string() != output_path.string() + ".staging");
}

void test_package_skeleton_output_path_resolution() {
  auto svp_output =
      svp::builder::resolve_package_skeleton_output_paths("out/video.svp");
  assert(svp_output.package_path == std::filesystem::path("out/video.svp"));
  assert(svp_output.json_output_path == std::filesystem::path("out/video.svp.json"));

  auto json_output =
      svp::builder::resolve_package_skeleton_output_paths("out/video.json");
  assert(json_output.package_path == std::filesystem::path("out/video.svp"));
  assert(json_output.json_output_path == std::filesystem::path("out/video.json"));

  auto extensionless_output =
      svp::builder::resolve_package_skeleton_output_paths("out/video");
  assert(extensionless_output.package_path == std::filesystem::path("out/video.svp"));
  assert(extensionless_output.json_output_path == std::filesystem::path("out/video"));
}

}  // namespace

// --- Progress event tests ---

namespace {

class CapturingProgressSink : public svp::builder::BuildProgressSink {
 public:
  void emit(const svp::builder::ProgressEvent& event) override {
    events.push_back(event);
  }

  std::vector<svp::builder::ProgressEvent> events;
};

using svp::builder::test::write_minimal_probe_json;
using svp::builder::test::write_mock_media_file;
using svp::builder::test::RealMedia;

void test_stage_catalog_ids_and_labels_from_one_source() {
  const std::vector<svp::builder::ProgressStageId> stages =
      svp::builder::all_progress_stages();

  assert(!stages.empty());

  for (svp::builder::ProgressStageId stage : stages) {
    const std::string_view id = svp::builder::progress_stage_id(stage);
    const std::string_view label = svp::builder::progress_stage_label(stage);
    assert(!id.empty());
    assert(!label.empty());
  }

  assert(svp::builder::progress_stage_id(
             svp::builder::ProgressStageId::media_probe) == "media_probe");
  assert(svp::builder::progress_stage_label(
             svp::builder::ProgressStageId::media_probe) == "Media Probe");

  assert(svp::builder::progress_stage_id(
             svp::builder::ProgressStageId::package_write) == "package_write");
  assert(svp::builder::progress_stage_label(
             svp::builder::ProgressStageId::package_write) == "Package Write");

  assert(svp::builder::progress_stage_id(
             svp::builder::ProgressStageId::validate) == "validate");

  assert(svp::builder::progress_stage_id(
             svp::builder::ProgressStageId::ocr_evidence_crops) ==
         "ocr_evidence_crops");
  assert(svp::builder::progress_stage_label(
             svp::builder::ProgressStageId::ocr_evidence_crops) ==
         "OCR Evidence Crops");
}

void test_event_kind_names() {
  assert(svp::builder::progress_event_kind_name(
             svp::builder::ProgressEventKind::stage_started) == "stage_started");
  assert(svp::builder::progress_event_kind_name(
             svp::builder::ProgressEventKind::stage_completed) ==
             "stage_completed");
  assert(svp::builder::progress_event_kind_name(
             svp::builder::ProgressEventKind::stage_failed) == "stage_failed");
  assert(svp::builder::progress_event_kind_name(
             svp::builder::ProgressEventKind::stage_progress) ==
             "stage_progress");
  assert(svp::builder::progress_event_kind_name(
             svp::builder::ProgressEventKind::warning) == "warning");
  assert(svp::builder::progress_event_kind_name(
             svp::builder::ProgressEventKind::artifact_written) ==
             "artifact_written");
}

void test_make_event_helpers() {
  const svp::builder::ProgressEvent started =
      svp::builder::make_stage_started(
          svp::builder::ProgressStageId::media_probe, "probing");
  assert(started.kind == svp::builder::ProgressEventKind::stage_started);
  assert(started.stage_id == svp::builder::ProgressStageId::media_probe);
  assert(started.message == "probing");

  const svp::builder::ProgressEvent completed =
      svp::builder::make_stage_completed(
          svp::builder::ProgressStageId::media_probe);
  assert(completed.kind == svp::builder::ProgressEventKind::stage_completed);

  const svp::builder::ProgressEvent failed =
      svp::builder::make_stage_failed(
          svp::builder::ProgressStageId::validate, "validator exit 1");
  assert(failed.kind == svp::builder::ProgressEventKind::stage_failed);
  assert(failed.message == "validator exit 1");

  const svp::builder::ProgressEvent warning =
      svp::builder::make_warning(
          svp::builder::ProgressStageId::diarization, "fallback used");
  assert(warning.kind == svp::builder::ProgressEventKind::warning);
  assert(warning.message == "fallback used");

  const svp::builder::ProgressEvent artifact =
      svp::builder::make_artifact_written(
          svp::builder::ProgressStageId::package_write,
          "out/video.svp", "package");
  assert(artifact.kind == svp::builder::ProgressEventKind::artifact_written);
  assert(artifact.artifact_path == std::filesystem::path("out/video.svp"));
  assert(artifact.message == "package");

  const svp::builder::ProgressEvent progress =
      svp::builder::make_stage_progress(
          svp::builder::ProgressStageId::asr, 3, 10, "chunks");
  assert(progress.kind == svp::builder::ProgressEventKind::stage_progress);
  assert(progress.stage_id == svp::builder::ProgressStageId::asr);
  assert(progress.current.has_value());
  assert(progress.total.has_value());
  assert(progress.fraction.has_value());
  assert(*progress.current == 3);
  assert(*progress.total == 10);
  assert(*progress.fraction == 0.3);
  assert(progress.unit == "chunks");
}

void test_null_sink_is_no_op() {
  svp::builder::NullBuildProgressSink sink;
  sink.emit(svp::builder::make_stage_started(
      svp::builder::ProgressStageId::media_probe));
  sink.emit(svp::builder::make_stage_completed(
      svp::builder::ProgressStageId::media_probe));
}

void test_default_progress_sink_returns_null() {
  std::shared_ptr<svp::builder::BuildProgressSink> sink =
      svp::builder::default_progress_sink();
  assert(sink != nullptr);
  sink->emit(svp::builder::make_stage_started(
      svp::builder::ProgressStageId::media_probe));
}

void test_pipeline_with_capturing_sink_emits_ordered_events() {
  const std::filesystem::path tmp_dir =
      std::filesystem::temp_directory_path() / "svp_progress_test";
  std::filesystem::create_directories(tmp_dir);
  const std::filesystem::path probe_path = write_minimal_probe_json(tmp_dir);
  const std::filesystem::path output_path = tmp_dir / "output.json";

  auto capturing_sink = std::make_shared<CapturingProgressSink>();

  svp::builder::BuildPipelineOptions options;
  options.source_path = "test_video.mp4";
  options.probe_json_path = probe_path.string();
  options.output_path = output_path;
  options.stop_after = svp::builder::BuildStage::media_ingest;
  options.progress_sink = capturing_sink;

  svp::builder::BuildPipeline pipeline;
  const svp::builder::BuildPipelineResult result = pipeline.run(options);

  assert(result.exit_code == 0);
  assert(!capturing_sink->events.empty());

  const auto& events = capturing_sink->events;
  assert(events.size() >= 2);
  assert(events[0].kind ==
         svp::builder::ProgressEventKind::stage_started);
  assert(events[0].stage_id ==
         svp::builder::ProgressStageId::media_probe);
  assert(events[1].kind ==
         svp::builder::ProgressEventKind::stage_completed);
  assert(events[1].stage_id ==
         svp::builder::ProgressStageId::media_probe);

  bool found_artifact = false;
  for (const auto& event : events) {
    if (event.kind ==
        svp::builder::ProgressEventKind::artifact_written) {
      found_artifact = true;
      assert(event.artifact_path == output_path);
      break;
    }
  }
  assert(found_artifact);

  bool found_package_write = false;
  bool found_validate = false;
  for (const auto& event : events) {
    if (event.stage_id == svp::builder::ProgressStageId::package_write)
      found_package_write = true;
    if (event.stage_id == svp::builder::ProgressStageId::validate)
      found_validate = true;
  }
  assert(!found_package_write);
  assert(!found_validate);

  // The source file is absent: it is fingerprinted as zero bytes, with no
  // source_fingerprint stage.
  for (const auto& event : events) {
    assert(event.stage_id != svp::builder::ProgressStageId::source_fingerprint);
  }

  std::filesystem::remove_all(tmp_dir);
}

// A source file is hashed as the source_fingerprint stage, after the media
// probe: started, byte progress ending at the source's size, completed, and
// no other stage started meanwhile.
void test_pipeline_reports_source_fingerprint_stage() {
  const std::filesystem::path tmp_dir =
      std::filesystem::temp_directory_path() / "svp_source_fingerprint_progress_test";
  std::filesystem::remove_all(tmp_dir);
  std::filesystem::create_directories(tmp_dir);
  const std::filesystem::path probe_path = write_minimal_probe_json(tmp_dir);
  const std::filesystem::path media_path =
      svp::builder::test::write_mock_media_file(tmp_dir);
  const std::uint64_t source_bytes = std::filesystem::file_size(media_path);

  auto capturing_sink = std::make_shared<CapturingProgressSink>();
  svp::builder::BuildPipelineOptions options;
  options.source_path = media_path.string();
  options.probe_json_path = probe_path.string();
  options.output_path = tmp_dir / "output.json";
  options.staging_dir = tmp_dir / "staging";
  options.stop_after = svp::builder::BuildStage::media_ingest;
  options.progress_sink = capturing_sink;

  svp::builder::BuildPipeline pipeline;
  const svp::builder::BuildPipelineResult result = pipeline.run(options);
  assert(result.exit_code == 0);

  const auto& events = capturing_sink->events;
  std::optional<std::size_t> probe_completed;
  std::optional<std::size_t> started;
  std::optional<std::size_t> completed;
  std::optional<svp::builder::ProgressEvent> last_progress;
  for (std::size_t i = 0; i < events.size(); ++i) {
    const auto& event = events[i];
    if (event.stage_id == svp::builder::ProgressStageId::media_probe &&
        event.kind == svp::builder::ProgressEventKind::stage_completed) {
      probe_completed = i;
    }
    if (event.stage_id != svp::builder::ProgressStageId::source_fingerprint) {
      // Nothing else starts while the source is hashed.
      assert(!started || completed || event.kind != svp::builder::ProgressEventKind::stage_started);
      continue;
    }
    assert(event.kind != svp::builder::ProgressEventKind::stage_failed);
    if (event.kind == svp::builder::ProgressEventKind::stage_started) {
      assert(!started);
      started = i;
    } else if (event.kind == svp::builder::ProgressEventKind::stage_completed) {
      assert(!completed);
      completed = i;
    } else if (event.kind == svp::builder::ProgressEventKind::stage_progress) {
      assert(started && !completed);
      assert(event.unit == "bytes");
      assert(event.total == source_bytes);
      assert(!last_progress || *event.current >= *last_progress->current);
      last_progress = event;
    }
  }
  assert(probe_completed && started && completed);
  assert(*probe_completed < *started && *started < *completed);
  assert(last_progress && last_progress->current == source_bytes);

  std::filesystem::remove_all(tmp_dir);
}

// An ISO BMFF file whose file-level `meta` box carries Sony NonRealTimeMeta
// with a made-up camera, as a build's source.
void write_isobmff_with_sony_xml(const std::filesystem::path& path) {
  const auto box = [](const std::string& type, const std::string& payload) {
    const auto size = static_cast<std::uint32_t>(8 + payload.size());
    std::string out;
    for (int shift = 24; shift >= 0; shift -= 8) {
      out.push_back(static_cast<char>((size >> shift) & 0xFF));
    }
    return out + type + payload;
  };
  const std::string full_box(4, '\0');
  const std::string xml =
      R"(<NonRealTimeMeta><Device manufacturer="Sony" modelName="TEST-CAM"/></NonRealTimeMeta>)";
  std::ofstream out(path, std::ios::binary);
  out << box("ftyp", "XAVC") << box("meta", full_box + box("xml ", full_box + xml));
}

void test_inventory_writes_capture_provenance() {
  const std::filesystem::path tmp_dir =
      std::filesystem::temp_directory_path() / "svp_capture_provenance_test";
  std::filesystem::remove_all(tmp_dir);
  std::filesystem::create_directories(tmp_dir);
  const std::filesystem::path camera_source = tmp_dir / "camera.mp4";
  write_isobmff_with_sony_xml(camera_source);
  const std::filesystem::path plain_source = tmp_dir / "plain.mp4";
  {
    std::ofstream out(plain_source, std::ios::binary);
    out << "not a container";
  }

  const auto build = [&](const std::string& name, const std::filesystem::path& source,
                         const std::filesystem::path& capture_source,
                         std::optional<svp::media::CaptureMetadata> capture = std::nullopt) {
    svp::builder::BuildPipelineOptions options;
    options.source_path = source.string();
    options.capture_source_path = capture_source.string();
    options.capture = std::move(capture);
    options.probe_json_path = write_minimal_probe_json(tmp_dir).string();
    options.ffprobe_path = (tmp_dir / "no-such-ffprobe").string();
    options.output_path = tmp_dir / (name + ".json");
    options.staging_dir = tmp_dir / ("staging-" + name);
    options.stop_after = svp::builder::BuildStage::media_ingest;
    options.quiet = true;
    svp::builder::BuildPipeline pipeline;
    assert(pipeline.run(options).exit_code == 0);
    return options.staging_dir / "provenance" / "capture.json";
  };

  const auto camera = build("camera", camera_source, {});
  assert(std::filesystem::exists(camera));
  std::ifstream camera_json(camera);
  const nlohmann::json written = nlohmann::json::parse(camera_json);
  assert(written.at("camera").at("model") == "TEST-CAM");
  assert(written.at("sources") == nlohmann::json::array({"sony_nonrealtime_meta"}));

  assert(!std::filesystem::exists(build("plain", plain_source, {})));
  // Its staging directory reused for a source with none: the earlier file goes.
  assert(!std::filesystem::exists(build("camera", plain_source, {})));

  // A build from a resized copy reads the camera's metadata from the source as given.
  assert(std::filesystem::exists(build("resized", plain_source, camera_source)));
  assert(!std::filesystem::exists(build("gone", plain_source, tmp_dir / "missing.mp4")));

  // Another Mac's resized copy: what the sending Mac read, and no file read here.
  svp::media::CaptureMetadata sent;
  sent.model = "SENT-CAM";
  sent.serial_number = "0000001";
  sent.sources = {"sony_nonrealtime_meta"};
  const auto remote = build("remote", camera_source, {}, sent);
  std::ifstream remote_json(remote);
  const nlohmann::json recorded = nlohmann::json::parse(remote_json);
  assert(recorded.at("camera") ==
         nlohmann::json({{"model", "SENT-CAM"}, {"serial_number", "0000001"}}));
  assert(!std::filesystem::exists(
      build("remote-none", camera_source, {}, svp::media::CaptureMetadata{})));

  std::filesystem::remove_all(tmp_dir);
}

void test_pipeline_with_default_sink_preserves_behavior() {
  const std::filesystem::path tmp_dir =
      std::filesystem::temp_directory_path() / "svp_progress_default_test";
  std::filesystem::create_directories(tmp_dir);
  const std::filesystem::path probe_path = write_minimal_probe_json(tmp_dir);
  const std::filesystem::path output_path = tmp_dir / "output.json";

  svp::builder::BuildPipelineOptions options;
  options.source_path = "test_video.mp4";
  options.probe_json_path = probe_path.string();
  options.output_path = output_path;
  options.stop_after = svp::builder::BuildStage::media_ingest;

  svp::builder::BuildPipeline pipeline;
  const svp::builder::BuildPipelineResult result = pipeline.run(options);

  assert(result.exit_code == 0);
  assert(std::filesystem::exists(output_path));

  std::filesystem::remove_all(tmp_dir);
}

void test_pipeline_package_write_failure_emits_stage_failed_no_validate(const RealMedia& media) {
  const std::filesystem::path tmp_dir =
      std::filesystem::temp_directory_path() / "svp_progress_pkg_fail";
  std::filesystem::remove_all(tmp_dir);
  std::filesystem::create_directories(tmp_dir);
  const std::filesystem::path staging_dir = tmp_dir / "staging";

  const std::filesystem::path pkg_blocker = tmp_dir / "output.svp";
  std::filesystem::create_directories(pkg_blocker);

  const std::filesystem::path output_path = tmp_dir / "output.json";

  auto capturing_sink = std::make_shared<CapturingProgressSink>();

  svp::builder::BuildPipelineOptions options;
  options.source_path = media.clip.string();
  options.ffprobe_path = media.ffprobe.string();
  options.ffmpeg_path = media.ffmpeg.string();
  options.output_path = output_path;
  options.staging_dir = staging_dir;
  options.model_cache_dir =
      svp::builder::test::write_embedding_model_cache(tmp_dir / "model-cache");
  // Synthetic media has no model bundles: deterministic inference.
  options.embedding_generator = svp::builder::test::generate_fake_embeddings;
  options.stop_after = svp::builder::BuildStage::package_skeleton;
  options.force_single_speaker = true;
  options.allow_fallback_diarization = true;
  options.progress_sink = capturing_sink;

  svp::builder::BuildPipeline pipeline;
  const svp::builder::BuildPipelineResult result = pipeline.run(options);

  bool found_pkg_started = false;
  bool found_pkg_failed = false;
  bool found_pkg_completed = false;
  bool found_validate = false;
  for (const auto& event : capturing_sink->events) {
    if (event.stage_id == svp::builder::ProgressStageId::package_write) {
      if (event.kind == svp::builder::ProgressEventKind::stage_started)
        found_pkg_started = true;
      if (event.kind == svp::builder::ProgressEventKind::stage_failed)
        found_pkg_failed = true;
      if (event.kind == svp::builder::ProgressEventKind::stage_completed)
        found_pkg_completed = true;
    }
    if (event.stage_id == svp::builder::ProgressStageId::validate)
      found_validate = true;
  }

  assert(found_pkg_started);
  assert(found_pkg_failed);
  assert(!found_pkg_completed);
  assert(!found_validate);
  // A package that was never written must fail the build, not exit 0.
  assert(result.exit_code == svp::builder::kBuildFailedExitCode);
  assert(result.failure == svp::builder::BuildPipelineFailure::package_write);

  std::filesystem::remove_all(tmp_dir);
}

std::string read_text(const std::filesystem::path& path) {
  std::ifstream file(path);
  return std::string(std::istreambuf_iterator<char>(file), {});
}

// A video no frame of which decodes leaves the required timeline and color
// sections without an observation (RC2 §20): the color stage fails and stops
// the build before any package, even one whose draft would be published
// whatever the validator says.
void test_undecodable_video_fails_the_build() {
  const std::filesystem::path tmp_dir =
      std::filesystem::temp_directory_path() / "svp_undecodable_video";
  std::filesystem::remove_all(tmp_dir);
  std::filesystem::create_directories(tmp_dir);
  const std::filesystem::path source_path = write_mock_media_file(tmp_dir);
  const std::filesystem::path package_path = tmp_dir / "output.svp";
  const std::string previous_package = "previous package";
  std::ofstream(package_path) << previous_package;
  auto capturing_sink = std::make_shared<CapturingProgressSink>();

  svp::builder::BuildPipelineOptions options;
  options.source_path = source_path.string();
  options.probe_json_path = write_minimal_probe_json(tmp_dir).string();
  options.ffmpeg_path = svp::builder::test::write_no_frames_ffmpeg(tmp_dir).string();
  options.output_path = package_path;
  options.staging_dir = tmp_dir / "staging";
  options.model_cache_dir =
      svp::builder::test::write_embedding_model_cache(tmp_dir / "model-cache");
  options.embedding_generator = svp::builder::test::generate_fake_embeddings;
  options.draft_verdict = svp::builder::test::accept_every_draft;
  options.stop_after = svp::builder::BuildStage::package_skeleton;
  options.force_single_speaker = true;
  options.progress_sink = capturing_sink;

  const auto result = svp::builder::BuildPipeline{}.run(options);

  assert(result.exit_code == svp::builder::kBuildFailedExitCode);
  assert(result.failure == svp::builder::BuildPipelineFailure::processing);
  assert(result.error_message.find(source_path.string()) != std::string::npos);
  bool color_failed = false;
  for (const auto& event : capturing_sink->events) {
    if (event.stage_id == svp::builder::ProgressStageId::color) {
      assert(event.kind != svp::builder::ProgressEventKind::stage_completed);
      color_failed = color_failed ||
                     event.kind == svp::builder::ProgressEventKind::stage_failed;
    }
    assert(event.stage_id != svp::builder::ProgressStageId::package_write);
  }
  assert(color_failed);
  assert(read_text(package_path) == previous_package);
  assert(!std::filesystem::exists(options.staging_dir / "timeline"));

  std::filesystem::remove_all(tmp_dir);
  std::cout << "  test_undecodable_video_fails_the_build passed\n";
}

// The exit code the strict validator gave a refused draft, from the report
// the build keeps in staging.
int stored_validator_exit_code(const std::filesystem::path& staging_dir) {
  std::ifstream file(staging_dir / "provenance" / "validation.json");
  const nlohmann::json stored = nlohmann::json::parse(file);
  const auto status_named = [](const nlohmann::json& name) {
    for (const svp::validation::ValidationStatus status :
         {svp::validation::ValidationStatus::valid,
          svp::validation::ValidationStatus::valid_with_warnings,
          svp::validation::ValidationStatus::invalid,
          svp::validation::ValidationStatus::unreadable}) {
      if (name == svp::validation::to_string(status)) return status;
    }
    std::cerr << "unknown validation status " << name << "\n";
    std::abort();
  };
  svp::validation::ValidationReport report;
  report.status = status_named(stored.at("status"));
  report.core_status = status_named(stored.at("core_status"));
  return svp::validation::exit_code(report);
}

// RC2 §20.5.1: the journal is deleted only after the package was finalized
// and passed strict validation. A failed publication keeps it, says so, and
// the next build of the output must choose --resume or --fresh. A draft the
// strict validator refuses (synthetic media never yields a strictly valid
// one) is a failed publication too.
void test_failed_publication_keeps_recovery_journal(const RealMedia& media) {
  const std::filesystem::path tmp_dir =
      std::filesystem::temp_directory_path() / "svp_journal_kept_on_failure";
  std::filesystem::remove_all(tmp_dir);
  std::filesystem::create_directories(tmp_dir);
  const std::filesystem::path pkg_blocker = tmp_dir / "output.svp";
  std::filesystem::create_directories(pkg_blocker);
  const std::filesystem::path output_path = tmp_dir / "output.json";
  const std::filesystem::path journal = tmp_dir / "output.json-journal";

  svp::builder::BuildPipelineOptions options;
  options.source_path = media.clip.string();
  options.ffprobe_path = media.ffprobe.string();
  options.ffmpeg_path = media.ffmpeg.string();
  options.output_path = output_path;
  options.staging_dir = tmp_dir / "staging";
  options.model_cache_dir =
      svp::builder::test::write_embedding_model_cache(tmp_dir / "model-cache");
  // Synthetic media has no model bundles: deterministic inference.
  options.embedding_generator = svp::builder::test::generate_fake_embeddings;
  options.stop_after = svp::builder::BuildStage::package_skeleton;
  options.force_single_speaker = true;
  options.allow_fallback_diarization = true;
  options.progress_sink = std::make_shared<CapturingProgressSink>();

  const auto failed = svp::builder::BuildPipeline{}.run(options);
  assert(failed.failure == svp::builder::BuildPipelineFailure::package_write);
  assert(std::filesystem::is_directory(journal));
  assert(failed.error_message.find("recovery journal is kept") != std::string::npos);
  assert(failed.error_message.find("--resume") != std::string::npos);
  assert(failed.error_message.find("--fresh") != std::string::npos);

  // Without --resume or --fresh the kept journal blocks the next build.
  std::filesystem::remove_all(pkg_blocker);
  const auto blocked = svp::builder::BuildPipeline{}.run(options);
  assert(blocked.failure == svp::builder::BuildPipelineFailure::recovery_journal);
  assert(std::filesystem::is_directory(journal));

  // --fresh rebuilds the draft, which the strict validator refuses: the
  // build ends with the validator's exit code, the destination (the package
  // and the requested JSON) keeps what it held, and the journal stays.
  const std::string previous_package = "previous package";
  const std::string previous_json = "previous builder JSON";
  std::ofstream(pkg_blocker) << previous_package;
  std::ofstream(output_path) << previous_json;
  options.journal_mode = svp::builder::RecoveryJournalMode::fresh;
  const auto refused = svp::builder::BuildPipeline{}.run(options);
  assert(refused.failure == svp::builder::BuildPipelineFailure::none);
  assert(refused.exit_code != 0);
  assert(refused.exit_code == stored_validator_exit_code(options.staging_dir));
  assert(read_text(pkg_blocker) == previous_package);
  assert(read_text(output_path) == previous_json);
  assert(std::filesystem::is_directory(journal));

  std::filesystem::remove_all(tmp_dir);
  std::cout << "  test_failed_publication_keeps_recovery_journal passed\n";
}

// A refused draft leaves the package's JSON sidecar as it was: a default
// build does not delete an existing one, and a verbose build writes none.
void test_refused_draft_leaves_the_json_sidecar_untouched(const RealMedia& media) {
  for (const bool verbose : {false, true}) {
    const std::filesystem::path tmp_dir =
        std::filesystem::temp_directory_path() /
        (verbose ? "svp_refused_verbose_sidecar" : "svp_refused_default_sidecar");
    std::filesystem::remove_all(tmp_dir);
    std::filesystem::create_directories(tmp_dir);
    const std::filesystem::path package_path = tmp_dir / "output.svp";
    const std::filesystem::path json_sidecar =
        std::filesystem::path(package_path.string() + ".json");
    const std::string previous_sidecar = "previous sidecar";
    if (!verbose) {
      std::ofstream(json_sidecar) << previous_sidecar;
    }

    svp::builder::BuildPipelineOptions options;
    options.source_path = media.clip.string();
    options.ffprobe_path = media.ffprobe.string();
    options.ffmpeg_path = media.ffmpeg.string();
    options.output_path = package_path;
    options.staging_dir = tmp_dir / "staging";
    options.model_cache_dir =
        svp::builder::test::write_embedding_model_cache(tmp_dir / "model-cache");
    // Synthetic media has no model bundles: deterministic inference.
    options.embedding_generator = svp::builder::test::generate_fake_embeddings;
    options.stop_after = svp::builder::BuildStage::package_skeleton;
    options.force_single_speaker = true;
    options.verbose = verbose;

    std::ostringstream captured_stdout;
    std::streambuf* old_cout = std::cout.rdbuf();
    std::cout.rdbuf(captured_stdout.rdbuf());
    const auto refused = svp::builder::BuildPipeline{}.run(options);
    std::cout.rdbuf(old_cout);

    assert(refused.failure == svp::builder::BuildPipelineFailure::none);
    assert(refused.exit_code != 0);
    assert(refused.exit_code == stored_validator_exit_code(options.staging_dir));
    assert(!std::filesystem::exists(package_path));
    if (verbose) {
      assert(!std::filesystem::exists(json_sidecar));
    } else {
      assert(read_text(json_sidecar) == previous_sidecar);
    }
    std::filesystem::remove_all(tmp_dir);
  }
  std::cout << "  test_refused_draft_leaves_the_json_sidecar_untouched passed\n";
}

// Every frame a package's shots and frame-based color records name is a record
// of its final timeline/frames.jsonl.
void require_named_frames_exist(const std::filesystem::path& staging_dir) {
  const auto records = [&](const char* path) {
    std::ifstream file(staging_dir / path);
    std::vector<nlohmann::json> parsed;
    for (std::string line; std::getline(file, line);) {
      parsed.push_back(nlohmann::json::parse(line));
    }
    return parsed;
  };
  std::set<std::string> frames;
  for (const auto& frame : records("timeline/frames.jsonl")) frames.insert(frame.at("id"));
  const auto shots = records("timeline/shots.jsonl");
  assert(!frames.empty() && !shots.empty());
  for (const auto& shot : shots) {
    assert(frames.contains(shot.at("start_frame_id")));
    assert(frames.contains(shot.at("end_frame_id")));
  }
  for (const auto& color : records("colors/color_observations.jsonl")) {
    for (const auto& frame_id : color.at("frame_ids")) assert(frames.contains(frame_id));
  }
}

// A probe that claims twice the clip's length: samples past the real end read
// no frame. The build goes on with the frames it read, and its frames, shots
// and color records name only those.
void test_partly_decoded_video_names_only_real_frames(const RealMedia& media) {
  const std::filesystem::path tmp_dir =
      std::filesystem::temp_directory_path() / "svp_partly_decoded_video";
  std::filesystem::remove_all(tmp_dir);
  std::filesystem::create_directories(tmp_dir);

  nlohmann::json probe = nlohmann::json::parse(read_text(write_minimal_probe_json(tmp_dir)));
  auto& video = probe.at("video_streams").at(0);
  video["width"] = svp::builder::test::kRealClipWidth;
  video["height"] = svp::builder::test::kRealClipHeight;
  constexpr int kClaimedSeconds = 2 * svp::builder::test::kRealClipSeconds;
  video["timing"]["timebase"] = "1/1000000";
  video["timing"]["duration_pts"] = kClaimedSeconds * 1'000'000;
  const std::filesystem::path probe_path = tmp_dir / "long_probe.json";
  std::ofstream(probe_path) << probe;

  svp::builder::BuildPipelineOptions options;
  options.source_path = media.clip.string();
  options.probe_json_path = probe_path.string();
  options.ffmpeg_path = media.ffmpeg.string();
  options.output_path = tmp_dir / "output.svp";
  options.staging_dir = tmp_dir / "staging";
  options.model_cache_dir =
      svp::builder::test::write_embedding_model_cache(tmp_dir / "model-cache");
  options.embedding_generator = svp::builder::test::generate_fake_embeddings;
  options.draft_verdict = svp::builder::test::accept_every_draft;
  options.stop_after = svp::builder::BuildStage::package_skeleton;
  options.force_single_speaker = true;
  options.verbose = true;

  const auto result = svp::builder::BuildPipeline{}.run(options);

  // Fake models never yield a strictly valid draft, so the exit code says
  // nothing here: no stage failed, and the package is published.
  assert(result.failure == svp::builder::BuildPipelineFailure::none);
  assert(std::filesystem::exists(options.output_path));
  const nlohmann::json foundation = nlohmann::json::parse(
      read_text(std::filesystem::path(options.output_path.string() + ".json")));
  const nlohmann::json& manifest = foundation.at("foundation_color_staging").at("manifest");
  assert(manifest.at("frames_decoded") > 0);
  assert(manifest.at("frames_missed") > 0);

  require_named_frames_exist(options.staging_dir);
  std::ifstream frames(options.staging_dir / "timeline" / "frames.jsonl");
  for (std::string line; std::getline(frames, line);) {
    assert(nlohmann::json::parse(line).at("pts_us") <
           svp::builder::test::kRealClipSeconds * 1'000'000);
  }

  std::filesystem::remove_all(tmp_dir);
  std::cout << "  test_partly_decoded_video_names_only_real_frames passed\n";
}

void test_package_build_removes_default_foundation_json_sidecar(const RealMedia& media) {
  const std::filesystem::path tmp_dir =
      std::filesystem::temp_directory_path() / "svp_package_no_json_sidecar";
  std::filesystem::remove_all(tmp_dir);
  std::filesystem::create_directories(tmp_dir);
  const std::filesystem::path package_path = tmp_dir / "output.svp";
  const std::filesystem::path json_sidecar =
      std::filesystem::path(package_path.string() + ".json");

  {
    std::ofstream stale(json_sidecar);
    stale << R"({"stale":true})";
  }

  svp::builder::BuildPipelineOptions options;
  options.source_path = media.clip.string();
  options.ffprobe_path = media.ffprobe.string();
  options.ffmpeg_path = media.ffmpeg.string();
  options.output_path = package_path;
  options.staging_dir = tmp_dir / "staging";
  options.model_cache_dir =
      svp::builder::test::write_embedding_model_cache(tmp_dir / "model-cache");
  // Synthetic media has no model bundles: deterministic inference.
  options.embedding_generator = svp::builder::test::generate_fake_embeddings;
  options.stop_after = svp::builder::BuildStage::package_skeleton;
  options.force_single_speaker = true;
  // Synthetic media never yields a strictly valid draft: publish it, so the
  // sidecar policy is what this checks.
  options.draft_verdict = svp::builder::test::accept_every_draft;

  svp::builder::BuildPipeline pipeline;
  const svp::builder::BuildPipelineResult result = pipeline.run(options);

  (void)result;
  assert(std::filesystem::exists(package_path));
  require_named_frames_exist(options.staging_dir);
  assert(!std::filesystem::exists(json_sidecar));

  std::filesystem::remove_all(tmp_dir);
}

void test_verbose_package_build_writes_foundation_json_sidecar(const RealMedia& media) {
  const std::filesystem::path tmp_dir =
      std::filesystem::temp_directory_path() / "svp_package_verbose_json_sidecar";
  std::filesystem::remove_all(tmp_dir);
  std::filesystem::create_directories(tmp_dir);
  const std::filesystem::path package_path = tmp_dir / "output.svp";
  const std::filesystem::path json_sidecar =
      std::filesystem::path(package_path.string() + ".json");

  svp::builder::BuildPipelineOptions options;
  options.source_path = media.clip.string();
  options.ffprobe_path = media.ffprobe.string();
  options.ffmpeg_path = media.ffmpeg.string();
  options.output_path = package_path;
  options.staging_dir = tmp_dir / "staging";
  options.model_cache_dir =
      svp::builder::test::write_embedding_model_cache(tmp_dir / "model-cache");
  // Synthetic media has no model bundles: deterministic inference.
  options.embedding_generator = svp::builder::test::generate_fake_embeddings;
  options.stop_after = svp::builder::BuildStage::package_skeleton;
  options.force_single_speaker = true;
  // Synthetic media never yields a strictly valid draft: publish it, so the
  // sidecar policy is what this checks.
  options.draft_verdict = svp::builder::test::accept_every_draft;
  options.verbose = true;

  std::ostringstream captured_stdout;
  std::streambuf* old_cout = std::cout.rdbuf();
  std::cout.rdbuf(captured_stdout.rdbuf());

  svp::builder::BuildPipeline pipeline;
  const svp::builder::BuildPipelineResult result = pipeline.run(options);

  std::cout.rdbuf(old_cout);

  (void)result;
  assert(std::filesystem::exists(package_path));
  assert(std::filesystem::exists(json_sidecar));

  std::filesystem::remove_all(tmp_dir);
}

void test_serial_package_pipeline_runs_audio_before_package_write(const RealMedia& media) {
  const std::filesystem::path tmp_dir =
      std::filesystem::temp_directory_path() / "svp_serial_package_order";
  std::filesystem::remove_all(tmp_dir);
  std::filesystem::create_directories(tmp_dir);
  const std::filesystem::path package_path = tmp_dir / "output.svp";

  auto capturing_sink = std::make_shared<CapturingProgressSink>();

  svp::builder::BuildPipelineOptions options;
  options.source_path = media.clip.string();
  options.ffprobe_path = media.ffprobe.string();
  options.ffmpeg_path = media.ffmpeg.string();
  options.output_path = package_path;
  options.staging_dir = tmp_dir / "staging";
  options.model_cache_dir =
      svp::builder::test::write_embedding_model_cache(tmp_dir / "model-cache");
  // Synthetic media has no model bundles: deterministic inference.
  options.embedding_generator = svp::builder::test::generate_fake_embeddings;
  options.stop_after = svp::builder::BuildStage::package_skeleton;
  options.force_single_speaker = true;
  options.serial_pipeline = true;
  options.progress_sink = capturing_sink;

  svp::builder::BuildPipeline pipeline;
  const svp::builder::BuildPipelineResult result = pipeline.run(options);

  (void)result;
  std::optional<std::size_t> audio_completed;
  std::optional<std::size_t> asr_completed;
  std::optional<std::size_t> package_write_started;
  for (std::size_t i = 0; i < capturing_sink->events.size(); ++i) {
    const auto& event = capturing_sink->events[i];
    if (event.kind == svp::builder::ProgressEventKind::stage_completed &&
        event.stage_id == svp::builder::ProgressStageId::audio_extract) {
      audio_completed = i;
    }
    if (event.kind == svp::builder::ProgressEventKind::stage_completed &&
        event.stage_id == svp::builder::ProgressStageId::asr) {
      asr_completed = i;
    }
    if (event.kind == svp::builder::ProgressEventKind::stage_started &&
        event.stage_id == svp::builder::ProgressStageId::package_write) {
      package_write_started = i;
      break;
    }
  }

  assert(audio_completed.has_value());
  assert(asr_completed.has_value());
  assert(package_write_started.has_value());
  assert(*audio_completed < *package_write_started);
  assert(*asr_completed < *package_write_started);

  std::filesystem::remove_all(tmp_dir);
}

void test_warning_event_factory_for_diarization_and_index() {
  const svp::builder::ProgressEvent diarization_warning =
      svp::builder::make_warning(
          svp::builder::ProgressStageId::diarization,
          "Fallback diarization active; sherpa-onnx not available.");
  assert(diarization_warning.kind == svp::builder::ProgressEventKind::warning);
  assert(diarization_warning.stage_id ==
         svp::builder::ProgressStageId::diarization);
  assert(diarization_warning.message ==
         "Fallback diarization active; sherpa-onnx not available.");

  const svp::builder::ProgressEvent index_warning =
      svp::builder::make_warning(
          svp::builder::ProgressStageId::index,
          "Failed to write SQLite index foundation.");
  assert(index_warning.kind == svp::builder::ProgressEventKind::warning);
  assert(index_warning.stage_id ==
         svp::builder::ProgressStageId::index);
  assert(index_warning.message ==
         "Failed to write SQLite index foundation.");
}

void test_stage_progress_event_has_progress_fields() {
  const svp::builder::ProgressEvent event =
      svp::builder::make_stage_progress(
          svp::builder::ProgressStageId::color, 7, 15, "frames", "sampling");
  assert(event.kind == svp::builder::ProgressEventKind::stage_progress);
  assert(event.current.has_value());
  assert(event.total.has_value());
  assert(event.fraction.has_value());
  assert(*event.current == 7);
  assert(*event.total == 15);
  assert(event.unit == "frames");
  assert(event.message == "sampling");
}

void test_stage_progress_zero_total_no_fraction() {
  const svp::builder::ProgressEvent event =
      svp::builder::make_stage_progress(
          svp::builder::ProgressStageId::asr, 0, 0, "chunks");
  assert(event.current.has_value());
  assert(event.total.has_value());
  assert(!event.fraction.has_value());
}

void test_pipeline_quiet_suppresses_summary() {
  const std::filesystem::path tmp_dir =
      std::filesystem::temp_directory_path() / "svp_quiet_test";
  std::filesystem::remove_all(tmp_dir);
  std::filesystem::create_directories(tmp_dir);
  const std::filesystem::path probe_path = write_minimal_probe_json(tmp_dir);
  const std::filesystem::path output_path = tmp_dir / "output.json";

  auto capturing_sink = std::make_shared<CapturingProgressSink>();

  svp::builder::BuildPipelineOptions options;
  options.source_path = "test_video.mp4";
  options.probe_json_path = probe_path.string();
  options.output_path = output_path;
  options.stop_after = svp::builder::BuildStage::media_ingest;
  options.progress_sink = capturing_sink;
  options.quiet = true;

  std::ostringstream captured_stdout;
  std::streambuf* old_cout = std::cout.rdbuf();
  std::cout.rdbuf(captured_stdout.rdbuf());

  svp::builder::BuildPipeline pipeline;
  const svp::builder::BuildPipelineResult result = pipeline.run(options);

  std::cout.rdbuf(old_cout);

  assert(result.exit_code == 0);
  assert(std::filesystem::exists(output_path));
  assert(captured_stdout.str().empty());

  std::filesystem::remove_all(tmp_dir);
}

void test_pipeline_verbose_emits_events() {
  const std::filesystem::path tmp_dir =
      std::filesystem::temp_directory_path() / "svp_verbose_test";
  std::filesystem::remove_all(tmp_dir);
  std::filesystem::create_directories(tmp_dir);
  const std::filesystem::path probe_path = write_minimal_probe_json(tmp_dir);
  const std::filesystem::path output_path = tmp_dir / "output.json";

  auto capturing_sink = std::make_shared<CapturingProgressSink>();

  svp::builder::BuildPipelineOptions options;
  options.source_path = "test_video.mp4";
  options.probe_json_path = probe_path.string();
  options.output_path = output_path;
  options.stop_after = svp::builder::BuildStage::media_ingest;
  options.progress_sink = capturing_sink;
  options.verbose = true;

  std::ostringstream captured_stdout;
  std::streambuf* old_cout = std::cout.rdbuf();
  std::cout.rdbuf(captured_stdout.rdbuf());

  svp::builder::BuildPipeline pipeline;
  const svp::builder::BuildPipelineResult result = pipeline.run(options);

  std::cout.rdbuf(old_cout);

  assert(result.exit_code == 0);
  assert(!capturing_sink->events.empty());

  std::filesystem::remove_all(tmp_dir);
}

void test_plain_renderer_no_raw_event_names() {
  std::ostringstream oss;
  auto sink = svp::builder::make_progress_sink(
      svp::builder::ProgressMode::plain, oss, false);

  sink->emit(svp::builder::make_stage_started(
      svp::builder::ProgressStageId::media_probe, "probing"));
  sink->emit(svp::builder::make_stage_completed(
      svp::builder::ProgressStageId::media_probe));
  sink->emit(svp::builder::make_stage_progress(
      svp::builder::ProgressStageId::asr, 3, 10, "chunks"));

  const std::string output = oss.str();
  assert(output.find("[stage_started]") == std::string::npos);
  assert(output.find("[stage_completed]") == std::string::npos);
  assert(output.find("[stage_progress]") == std::string::npos);
  assert(output.find("Media Probe") != std::string::npos);
  assert(output.find("ASR") != std::string::npos);
}

void test_plain_renderer_no_ffmpeg_noise_strings() {
  std::ostringstream oss;
  auto sink = svp::builder::make_progress_sink(
      svp::builder::ProgressMode::plain, oss, false);

  sink->emit(svp::builder::make_stage_started(
      svp::builder::ProgressStageId::audio_extract, "extracting"));
  sink->emit(svp::builder::make_stage_completed(
      svp::builder::ProgressStageId::audio_extract));

  const std::string output = oss.str();
  assert(output.find("Input #0") == std::string::npos);
  assert(output.find("Stream mapping:") == std::string::npos);
  assert(output.find("Schema error") == std::string::npos);
}

void test_plain_renderer_no_noise_categories() {
  std::ostringstream oss;
  auto sink = svp::builder::make_progress_sink(
      svp::builder::ProgressMode::plain, oss, false);

  sink->emit(svp::builder::make_stage_started(
      svp::builder::ProgressStageId::media_probe, "probing"));
  sink->emit(svp::builder::make_stage_completed(
      svp::builder::ProgressStageId::media_probe));
  sink->emit(svp::builder::make_stage_started(
      svp::builder::ProgressStageId::asr, "transcribing"));
  sink->emit(svp::builder::make_stage_progress(
      svp::builder::ProgressStageId::asr, 1, 3, "chunks"));
  sink->emit(svp::builder::make_stage_completed(
      svp::builder::ProgressStageId::asr));
  sink->emit(svp::builder::make_stage_started(
      svp::builder::ProgressStageId::color, "sampling"));
  sink->emit(svp::builder::make_stage_completed(
      svp::builder::ProgressStageId::color));

  const std::string output = oss.str();

  assert(output.find("Schema error") == std::string::npos);
  assert(output.find("Trying to register schema") == std::string::npos);
  assert(output.find("Debug (cpuinfo)") == std::string::npos);
  assert(output.find("Note (cpuinfo)") == std::string::npos);
  assert(output.find("ParallelBackendRegistry") == std::string::npos);
  assert(output.find("OpenCV(") == std::string::npos);
  assert(output.find("Input #0") == std::string::npos);
  assert(output.find("Stream mapping:") == std::string::npos);
  assert(output.find("[stage_started]") == std::string::npos);
  assert(output.find("[stage_completed]") == std::string::npos);
  assert(output.find("[stage_progress]") == std::string::npos);
}

void test_json_sink_no_noise_categories() {
  std::ostringstream oss;
  auto sink = svp::builder::make_progress_sink(
      svp::builder::ProgressMode::json, oss, false);

  sink->emit(svp::builder::make_stage_started(
      svp::builder::ProgressStageId::asr, "transcribing"));
  sink->emit(svp::builder::make_stage_progress(
      svp::builder::ProgressStageId::asr, 1, 3, "chunks"));
  sink->emit(svp::builder::make_stage_completed(
      svp::builder::ProgressStageId::asr));

  const std::string output = oss.str();

  assert(output.find("Schema error") == std::string::npos);
  assert(output.find("Trying to register schema") == std::string::npos);
  assert(output.find("Debug (cpuinfo)") == std::string::npos);
  assert(output.find("Note (cpuinfo)") == std::string::npos);
  assert(output.find("ParallelBackendRegistry") == std::string::npos);
  assert(output.find("OpenCV(") == std::string::npos);
  assert(output.find("Input #0") == std::string::npos);
  assert(output.find("Stream mapping:") == std::string::npos);
  assert(output.find("[stage_started]") == std::string::npos);
}

void test_quiet_produces_no_stdout() {
  const std::filesystem::path tmp_dir =
      std::filesystem::temp_directory_path() / "svp_quiet_stdout_test";
  std::filesystem::remove_all(tmp_dir);
  std::filesystem::create_directories(tmp_dir);
  const std::filesystem::path probe_path = write_minimal_probe_json(tmp_dir);
  const std::filesystem::path output_path = tmp_dir / "output.json";

  svp::builder::BuildPipelineOptions options;
  options.source_path = "test_video.mp4";
  options.probe_json_path = probe_path.string();
  options.output_path = output_path;
  options.stop_after = svp::builder::BuildStage::media_ingest;
  options.quiet = true;

  std::ostringstream captured_stdout;
  std::streambuf* old_cout = std::cout.rdbuf();
  std::cout.rdbuf(captured_stdout.rdbuf());

  svp::builder::BuildPipeline pipeline;
  const svp::builder::BuildPipelineResult result = pipeline.run(options);

  std::cout.rdbuf(old_cout);

  assert(result.exit_code == 0);
  assert(captured_stdout.str().empty());
  assert(std::filesystem::exists(output_path));

  std::filesystem::remove_all(tmp_dir);
}

void test_noise_regression_forbidden_strings_absent() {
  // Render a full set of events through plain mode and verify
  // no forbidden noise strings appear in the output.
  std::ostringstream oss;
  auto sink = svp::builder::make_progress_sink(
      svp::builder::ProgressMode::plain, oss, false);

  const svp::builder::ProgressEvent events[] = {
      svp::builder::make_stage_started(
          svp::builder::ProgressStageId::media_probe, "probing"),
      svp::builder::make_stage_completed(
          svp::builder::ProgressStageId::media_probe),
      svp::builder::make_stage_started(
          svp::builder::ProgressStageId::audio_extract, "extracting"),
      svp::builder::make_stage_completed(
          svp::builder::ProgressStageId::audio_extract),
      svp::builder::make_stage_started(
          svp::builder::ProgressStageId::asr, "transcribing"),
      svp::builder::make_stage_progress(
          svp::builder::ProgressStageId::asr, 1, 3, "chunks"),
      svp::builder::make_stage_completed(
          svp::builder::ProgressStageId::asr),
      svp::builder::make_stage_started(
          svp::builder::ProgressStageId::diarization),
      svp::builder::make_stage_completed(
          svp::builder::ProgressStageId::diarization),
      svp::builder::make_stage_started(
          svp::builder::ProgressStageId::color, "sampling"),
      svp::builder::make_stage_progress(
          svp::builder::ProgressStageId::color, 5, 15, "frames"),
      svp::builder::make_stage_completed(
          svp::builder::ProgressStageId::color),
      svp::builder::make_stage_started(
          svp::builder::ProgressStageId::ocr, "detecting"),
      svp::builder::make_stage_progress(
          svp::builder::ProgressStageId::ocr, 10, 34, "items"),
      svp::builder::make_stage_completed(
          svp::builder::ProgressStageId::ocr),
      svp::builder::make_stage_started(
          svp::builder::ProgressStageId::ocr_evidence_crops),
      svp::builder::make_stage_progress(
          svp::builder::ProgressStageId::ocr_evidence_crops, 10, 20, "steps"),
      svp::builder::make_stage_completed(
          svp::builder::ProgressStageId::ocr_evidence_crops),
      svp::builder::make_stage_started(
          svp::builder::ProgressStageId::depth),
      svp::builder::make_stage_progress(
          svp::builder::ProgressStageId::depth, 3, 5, "items"),
      svp::builder::make_stage_completed(
          svp::builder::ProgressStageId::depth),
      svp::builder::make_stage_started(
          svp::builder::ProgressStageId::text_embeddings),
      svp::builder::make_stage_progress(
          svp::builder::ProgressStageId::text_embeddings, 10, 23, "items"),
      svp::builder::make_stage_completed(
          svp::builder::ProgressStageId::text_embeddings),
      svp::builder::make_stage_started(
          svp::builder::ProgressStageId::visual_tracking),
      svp::builder::make_stage_progress(
          svp::builder::ProgressStageId::visual_tracking, 1, 1, "items"),
      svp::builder::make_stage_completed(
          svp::builder::ProgressStageId::visual_tracking),
      svp::builder::make_stage_started(
          svp::builder::ProgressStageId::entities),
      svp::builder::make_stage_completed(
          svp::builder::ProgressStageId::entities),
      svp::builder::make_stage_started(
          svp::builder::ProgressStageId::relationships),
      svp::builder::make_stage_completed(
          svp::builder::ProgressStageId::relationships),
      svp::builder::make_stage_started(
          svp::builder::ProgressStageId::index),
      svp::builder::make_stage_completed(
          svp::builder::ProgressStageId::index),
      svp::builder::make_stage_started(
          svp::builder::ProgressStageId::package_write),
      svp::builder::make_stage_completed(
          svp::builder::ProgressStageId::package_write),
      svp::builder::make_stage_started(
          svp::builder::ProgressStageId::validate),
      svp::builder::make_stage_completed(
          svp::builder::ProgressStageId::validate),
      svp::builder::make_stage_started(
          svp::builder::ProgressStageId::validation_report),
      svp::builder::make_stage_completed(
          svp::builder::ProgressStageId::validation_report),
      svp::builder::make_stage_started(
          svp::builder::ProgressStageId::repackage),
      svp::builder::make_stage_completed(
          svp::builder::ProgressStageId::repackage),
      svp::builder::make_artifact_written(
          svp::builder::ProgressStageId::package_write,
          "out/video.svp", "package"),
  };

  for (const auto& event : events) {
    sink->emit(event);
  }

  const std::string output = oss.str();

  // Forbidden strings must not appear
  const std::string forbidden[] = {
      "Schema error",
      "Trying to register schema",
      "ffmpeg version",
      "Input #0",
      "Output #0",
      "Wrote:",
      "Validation: PASSED",
      "+ Package Write:",
      "[stage_started]",
      "[stage_progress]",
      "[stage_completed]",
      "OpenCV(",
      "onnxruntime",
  };

  for (const auto& s : forbidden) {
    assert(output.find(s) == std::string::npos);
  }

  // Required stage labels must appear
  assert(output.find("Media Probe") != std::string::npos);
  assert(output.find("Audio Extraction") != std::string::npos);
  assert(output.find("ASR") != std::string::npos);
  assert(output.find("Diarization") != std::string::npos);
  assert(output.find("Color Observations") != std::string::npos);
  assert(output.find("OCR") != std::string::npos);
  assert(output.find("OCR Evidence Crops") != std::string::npos);
  assert(output.find("Depth") != std::string::npos);
  assert(output.find("Text Embeddings") != std::string::npos);
  assert(output.find("Visual Tracking") != std::string::npos);
  assert(output.find("Entities") != std::string::npos);
  assert(output.find("Relationships") != std::string::npos);
  assert(output.find("Index") != std::string::npos);
  assert(output.find("Package Write") != std::string::npos);
  assert(output.find("Validation Report") != std::string::npos);
  assert(output.find("Repackage") != std::string::npos);
  assert(output.find("Validation") != std::string::npos);
}

void test_json_progress_preserves_all_event_types() {
  std::ostringstream oss;
  auto sink = svp::builder::make_progress_sink(
      svp::builder::ProgressMode::json, oss, false);

  sink->emit(svp::builder::make_stage_started(
      svp::builder::ProgressStageId::ocr, "detecting"));
  sink->emit(svp::builder::make_stage_progress(
      svp::builder::ProgressStageId::ocr, 10, 34, "items"));
  sink->emit(svp::builder::make_stage_completed(
      svp::builder::ProgressStageId::ocr));
  sink->emit(svp::builder::make_artifact_written(
      svp::builder::ProgressStageId::package_write,
      "out/video.svp", "package"));

  const std::string output = oss.str();

  // JSON mode must preserve artifact_written (suppressed in human modes)
  assert(output.find("\"artifact_written\"") != std::string::npos);
  assert(output.find("\"stage_started\"") != std::string::npos);
  assert(output.find("\"stage_progress\"") != std::string::npos);
  assert(output.find("\"stage_completed\"") != std::string::npos);
  assert(output.find("\"ocr\"") != std::string::npos);
  assert(output.find("\"items\"") != std::string::npos);
}

void test_default_staging_removed_after_success() {
  const std::filesystem::path tmp_dir =
      std::filesystem::temp_directory_path() / "svp_staging_cleanup_default";
  std::filesystem::remove_all(tmp_dir);
  std::filesystem::create_directories(tmp_dir);

  svp::builder::StagingCleanupGuard guard(tmp_dir, false);
  guard.cleanup_on_success();

  assert(!std::filesystem::exists(tmp_dir));
}

void test_explicit_staging_preserved_after_success() {
  const std::filesystem::path tmp_dir =
      std::filesystem::temp_directory_path() / "svp_staging_cleanup_explicit";
  std::filesystem::remove_all(tmp_dir);
  std::filesystem::create_directories(tmp_dir);

  svp::builder::StagingCleanupGuard guard(tmp_dir, true);
  guard.cleanup_on_success();

  assert(std::filesystem::exists(tmp_dir));
  std::filesystem::remove_all(tmp_dir);
}

void test_default_staging_removed_on_failure() {
  const std::filesystem::path tmp_dir =
      std::filesystem::temp_directory_path() / "svp_staging_cleanup_fail";
  std::filesystem::remove_all(tmp_dir);
  std::filesystem::create_directories(tmp_dir);

  {
    svp::builder::StagingCleanupGuard guard(tmp_dir, false);
  }

  assert(!std::filesystem::exists(tmp_dir));
}

void test_explicit_staging_preserved_on_failure() {
  const std::filesystem::path tmp_dir =
      std::filesystem::temp_directory_path() / "svp_staging_cleanup_explicit_fail";
  std::filesystem::remove_all(tmp_dir);
  std::filesystem::create_directories(tmp_dir);

  {
    svp::builder::StagingCleanupGuard guard(tmp_dir, true);
  }

  assert(std::filesystem::exists(tmp_dir));
  std::filesystem::remove_all(tmp_dir);
}

void test_concurrency_policy_respects_ocr_profiles() {
  svp::vision::InferencePerformanceOptions serial;
  serial.ocr_performance_profile = "serial";
  svp::vision::InferencePerformanceOptions background;
  background.ocr_performance_profile = "background";
  svp::vision::InferencePerformanceOptions fast;
  fast.ocr_performance_profile = "fast";

  const auto serial_policy =
      svp::builder::builder_concurrency_policy(serial, 64);
  const auto background_policy =
      svp::builder::builder_concurrency_policy(background, 64);
  const auto fast_policy =
      svp::builder::builder_concurrency_policy(fast, 64);

  assert(serial_policy.single_video_heavy_lanes > 0);
  assert(background_policy.single_video_heavy_lanes > 0);
  assert(fast_policy.single_video_heavy_lanes > 0);
  assert(serial_policy.max_batch_jobs > 0);
  assert(background_policy.max_batch_jobs > 0);
  assert(fast_policy.max_batch_jobs > 0);
  assert(fast_policy.max_batch_jobs <= background_policy.max_batch_jobs);
}

void test_scoped_progress_wrapper_tags_events() {
  auto capturing_sink = std::make_shared<CapturingProgressSink>();
  auto scoped = svp::builder::make_scoped_progress_sink(
      capturing_sink, "scope-1", "clip1.mov");
  scoped->emit(svp::builder::make_stage_started(
      svp::builder::ProgressStageId::asr));
  assert(capturing_sink->events.size() == 1);
  assert(capturing_sink->events[0].scope_id == "scope-1");
  assert(capturing_sink->events[0].scope_label == "clip1.mov");
}

std::vector<nlohmann::json> read_jsonl_records(const std::filesystem::path& path) {
  std::vector<nlohmann::json> records;
  std::ifstream input(path);
  std::string line;
  while (std::getline(input, line)) {
    if (!line.empty()) {
      records.push_back(nlohmann::json::parse(line));
    }
  }
  return records;
}

void test_deterministic_processor_merge_orders_by_id() {
  const std::filesystem::path tmp_dir =
      std::filesystem::temp_directory_path() / "svp_processor_merge_test";
  std::filesystem::remove_all(tmp_dir);
  std::filesystem::create_directories(tmp_dir / "provenance");
  const auto processors_path = tmp_dir / "provenance" / "processors.jsonl";

  svp::package::merge_processor_records(processors_path, {
      nlohmann::json{{"id", "processor_z"}, {"name", "z"}},
      nlohmann::json{{"id", "processor_a"}, {"name", "a"}},
  });
  svp::package::merge_processor_records(processors_path, {
      nlohmann::json{{"id", "processor_m"}, {"name", "m"}},
      nlohmann::json{{"id", "processor_a"}, {"name", "a2"}},
  });

  const auto records = read_jsonl_records(processors_path);
  assert(records.size() == 3);
  assert(records[0]["id"] == "processor_a");
  assert(records[0]["name"] == "a2");
  assert(records[1]["id"] == "processor_m");
  assert(records[2]["id"] == "processor_z");

  std::filesystem::remove_all(tmp_dir);
}

}  // namespace

namespace {

int run_real_media_tests() {
  const std::filesystem::path media_dir =
      std::filesystem::temp_directory_path() / "svp_build_pipeline_media";
  std::filesystem::remove_all(media_dir);
  std::filesystem::create_directories(media_dir);
  if (const auto media = svp::builder::test::write_real_media(media_dir)) {
    test_pipeline_package_write_failure_emits_stage_failed_no_validate(*media);
    test_failed_publication_keeps_recovery_journal(*media);
    svp::builder::test::test_resume_past_damage_equals_an_uninterrupted_build(*media);
    test_refused_draft_leaves_the_json_sidecar_untouched(*media);
    test_package_build_removes_default_foundation_json_sidecar(*media);
    test_verbose_package_build_writes_foundation_json_sidecar(*media);
    test_serial_package_pipeline_runs_audio_before_package_write(*media);
    test_partly_decoded_video_names_only_real_frames(*media);
  }
  std::filesystem::remove_all(media_dir);
  return 0;
}

}  // namespace

int main(int argc, char** argv) {
  if (argc == 2 && argv[1] == svp::builder::test::kRealMediaFlag) {
    return run_real_media_tests();
  }
  test_supported_stage_names_are_stable_and_ordered();
  test_stage_name_round_trip();
  test_package_skeleton_alias_is_temporarily_supported();
  test_execution_plan_preserves_existing_stage_conditions();
  test_default_staging_dir_is_under_temp_not_sibling();
  test_package_skeleton_output_path_resolution();

  test_stage_catalog_ids_and_labels_from_one_source();
  test_event_kind_names();
  test_make_event_helpers();
  test_null_sink_is_no_op();
  test_default_progress_sink_returns_null();
  test_pipeline_with_capturing_sink_emits_ordered_events();
  test_pipeline_reports_source_fingerprint_stage();
  test_pipeline_with_default_sink_preserves_behavior();
  test_inventory_writes_capture_provenance();
  test_undecodable_video_fails_the_build();
  test_warning_event_factory_for_diarization_and_index();
  test_stage_progress_event_has_progress_fields();
  test_stage_progress_zero_total_no_fraction();
  test_pipeline_quiet_suppresses_summary();
  test_pipeline_verbose_emits_events();
  test_plain_renderer_no_raw_event_names();
  test_plain_renderer_no_ffmpeg_noise_strings();
  test_plain_renderer_no_noise_categories();
  test_json_sink_no_noise_categories();
  test_quiet_produces_no_stdout();
  test_noise_regression_forbidden_strings_absent();
  test_json_progress_preserves_all_event_types();
  test_default_staging_removed_after_success();
  test_explicit_staging_preserved_after_success();
  test_default_staging_removed_on_failure();
  test_explicit_staging_preserved_on_failure();
  test_concurrency_policy_respects_ocr_profiles();
  test_scoped_progress_wrapper_tags_events();
  test_deterministic_processor_merge_orders_by_id();

  return 0;
}
