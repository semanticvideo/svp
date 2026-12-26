// The builder's task-engine pieces that decide resume correctness without
// running a build: the stage task plan (dependencies, staging scopes, width),
// staging capture and restore, the stage output encoding, frame catalog
// deltas, and the canonical frames codec.

#include "engine/build_assembly.hpp"
#include "engine/canonical_frames_codec.hpp"
#include "engine/committed_stage_results.hpp"
#include "engine/frame_catalog_delta.hpp"
#include "engine/stage_task_plan.hpp"
#include "engine/stage_task_products.hpp"
#include "engine/stage_tasks.hpp"
#include "engine/staging_scope.hpp"
#include "processor_provenance.hpp"

#include "svp/exec/task_graph.hpp"
#include "svp/validation/report_json.hpp"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <random>
#include <string>
#include <vector>

namespace {

namespace fs = std::filesystem;
using namespace svp::builder::engine;

int g_failures = 0;

void require(bool condition, const std::string& message) {
  if (!condition) {
    std::cerr << "FAIL: " << message << "\n";
    ++g_failures;
  }
}

fs::path scratch_dir(const std::string& name) {
  std::random_device random;
  const fs::path path =
      fs::temp_directory_path() / ("svp-task-engine-" + name + "-" + std::to_string(random()));
  fs::remove_all(path);
  fs::create_directories(path);
  return path;
}

void write_text(const fs::path& path, const std::string& text) {
  fs::create_directories(path.parent_path());
  std::ofstream(path, std::ios::binary) << text;
}

std::string read_text(const fs::path& path) {
  std::ifstream input(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
}

StageTaskPlanInputs package_inputs() {
  StageTaskPlanInputs inputs;
  inputs.stage_plan =
      svp::builder::execution_plan_for_stage(svp::builder::BuildStage::package_skeleton);
  inputs.single_video_heavy_lanes = 2;
  return inputs;
}

std::size_t position(const std::vector<PlannedStageTask>& tasks, StageTaskKind kind) {
  for (std::size_t i = 0; i < tasks.size(); ++i) {
    if (tasks[i].kind == kind) return i;
  }
  return tasks.size();
}

bool depends_on(const std::vector<PlannedStageTask>& tasks, StageTaskKind task,
                StageTaskKind dependency) {
  const auto& deps = tasks[position(tasks, task)].depends_on;
  return std::find(deps.begin(), deps.end(), dependency) != deps.end();
}

void test_package_plan_overlaps_lanes() {
  const auto tasks = plan_stage_tasks(package_inputs());
  require(tasks.size() == 17, "package build plans 17 stage tasks");
  require(tasks.front().kind == StageTaskKind::inventory, "inventory runs first");
  require(tasks.back().kind == StageTaskKind::package_write, "package write runs last");
  // Audio lane, depth beside OCR, and the frame scan: four tasks can run at once.
  require(stage_task_graph_width(tasks) == 4, "overlapping lanes give width 4");
  require(depends_on(tasks, StageTaskKind::frame_scan, StageTaskKind::color) &&
              depends_on(tasks, StageTaskKind::entities, StageTaskKind::frame_scan),
          "the frame scan runs beside both lanes and joins before entities");
  require(depends_on(tasks, StageTaskKind::timeline, StageTaskKind::frame_scan) &&
              depends_on(tasks, StageTaskKind::text_embeddings, StageTaskKind::timeline) &&
              depends_on(tasks, StageTaskKind::tracking, StageTaskKind::timeline),
          "the timeline reads the frame scan's shots; the shot keyframe embeddings and "
          "tracking read the timeline");
  require(!depends_on(tasks, StageTaskKind::tracking, StageTaskKind::audio_extract),
          "tracking does not wait for audio extraction: no lane writes processors.jsonl");
  require(!depends_on(tasks, StageTaskKind::canonical_frames,
                      StageTaskKind::audio_transcribe),
          "vision lane does not wait for audio when lanes overlap");
}

void test_serial_plan_is_one_chain() {
  StageTaskPlanInputs inputs = package_inputs();
  inputs.serial_pipeline = true;
  const auto tasks = plan_stage_tasks(inputs);
  require(stage_task_graph_width(tasks) == 1, "--serial plans a single chain");
  require(position(tasks, StageTaskKind::tracking) <
              position(tasks, StageTaskKind::audio_extract),
          "--serial keeps today's order: vision lane before audio lane");
  require(depends_on(tasks, StageTaskKind::ocr, StageTaskKind::depth),
          "--serial runs depth before OCR");
}

void test_single_heavy_lane_runs_audio_first() {
  StageTaskPlanInputs inputs = package_inputs();
  inputs.single_video_heavy_lanes = 1;
  const auto tasks = plan_stage_tasks(inputs);
  require(depends_on(tasks, StageTaskKind::canonical_frames,
                     StageTaskKind::audio_transcribe),
          "one heavy lane: the vision lane waits for the audio lane");
  require(stage_task_graph_width(tasks) == 2, "one heavy lane keeps depth beside OCR");
}

// processors.jsonl is composed by entities alone; every lane task that emits
// processor records owns its own fragment, which entities reads and removes.
void test_only_entities_composes_processors_jsonl() {
  for (const bool microphone : {false, true}) {
    StageTaskPlanInputs inputs = package_inputs();
    inputs.microphone_stream_mode = microphone;
    const auto tasks = plan_stage_tasks(inputs);
    const auto scope_of = [&](StageTaskKind kind) -> const StagingScope& {
      return tasks[position(tasks, kind)].scope;
    };
    for (const PlannedStageTask& task : tasks) {
      const bool lane_task =
          position(tasks, task.kind) < position(tasks, StageTaskKind::entities);
      require(!lane_task || !scope_covers(task.scope, "provenance/processors.jsonl"),
              std::string(stage_task_id(task.kind)) +
                  " is a lane task but writes provenance/processors.jsonl");
    }
    require(!depends_on(tasks, StageTaskKind::tracking, StageTaskKind::audio_transcribe),
            "tracking does not wait for transcription");

    const StagingScope& entities = scope_of(StageTaskKind::entities);
    require(scope_covers(entities, "provenance/processors.jsonl"),
            "entities composes processors.jsonl");
    const std::vector<std::pair<StageTaskKind, std::string_view>> writers{
        {StageTaskKind::timeline, svp::builder::processor_fragment::kColor},
        {StageTaskKind::frame_scan, svp::builder::processor_fragment::kPictureHealth},
        {StageTaskKind::audio_extract, svp::builder::processor_fragment::kAudioExtract}};
    for (const auto& [kind, stage] : writers) {
      const std::string fragment = svp::builder::stage_processor_fragment_ref(stage);
      require(scope_covers(scope_of(kind), fragment),
              std::string(stage_task_id(kind)) + " owns its processor fragment");
      require(scope_covers(entities, fragment), "entities removes the " +
                                                    std::string(stage) + " fragment");
    }
    const std::string microphone_fragment = svp::builder::stage_processor_fragment_ref(
        svp::builder::processor_fragment::kAudioTranscribe);
    require(scope_covers(scope_of(StageTaskKind::audio_transcribe), microphone_fragment) ==
                microphone,
            "transcription owns a processor fragment only on the microphone path");
    require(scope_covers(scope_of(StageTaskKind::audio_transcribe),
                         svp::builder::stage_processor_fragment_ref(
                             svp::builder::processor_fragment::kSpeechRegions)),
            "transcription owns the speech detection record in every mode");
  }
}

// The package embedding join commits every embedding after both lanes have
// joined and before relationships number their support edges; the upstream
// embedding.text task only infers and stages nothing.
void test_embedding_join_follows_lanes() {
  for (const bool serial : {false, true}) {
    StageTaskPlanInputs inputs = package_inputs();
    inputs.serial_pipeline = serial;
    const auto tasks = plan_stage_tasks(inputs);
    const auto scope_of = [&](StageTaskKind kind) -> const StagingScope& {
      return tasks[position(tasks, kind)].scope;
    };
    require(position(tasks, StageTaskKind::embeddings) < tasks.size(),
            "the package plan has an embedding join");
    require(depends_on(tasks, StageTaskKind::embeddings, StageTaskKind::entities) &&
                depends_on(tasks, StageTaskKind::embeddings, StageTaskKind::text_embeddings),
            "the join waits for the joined lanes and the vision producer");
    require(depends_on(tasks, StageTaskKind::relationships, StageTaskKind::embeddings) &&
                depends_on(tasks, StageTaskKind::index, StageTaskKind::embeddings),
            "relationships and the index read the committed embeddings");
    for (const PlannedStageTask& task : tasks) {
      const bool join = task.kind == StageTaskKind::embeddings;
      require(scope_covers(task.scope, "embeddings/embedding_sets.json") == join,
              std::string(stage_task_id(task.kind)) + ": only the join stages embeddings/");
      // Overlapping scopes are legal only along a dependency path.
      require(!scope_covers(task.scope, "provenance/embedding_coverage.json") || join ||
                  depends_on(tasks, task.kind, StageTaskKind::embeddings),
              std::string(stage_task_id(task.kind)) + ": coverage is written by the join");
    }
    require(scope_covers(scope_of(StageTaskKind::embeddings),
                         "provenance/embedding_coverage.json"),
            "the join writes the coverage record");
    require(scope_covers(scope_of(StageTaskKind::embeddings), "provenance/processors.jsonl"),
            "the join adds its units' processor records");
    require(scope_of(StageTaskKind::text_embeddings).prefixes.empty(),
            "the vision producer stages nothing");
  }
}

void test_svpi_and_stop_after_plans() {
  StageTaskPlanInputs inputs = package_inputs();
  inputs.svpi_publication = true;
  const auto svpi = plan_stage_tasks(inputs);
  require(svpi.size() == 19 && svpi.back().kind == StageTaskKind::svpi_write,
          "interlace create adds binding and SVPI write");

  StageTaskPlanInputs audio;
  audio.stage_plan = svp::builder::execution_plan_for_stage(svp::builder::BuildStage::audio);
  require(plan_stage_tasks(audio).size() == 3, "--stop-after audio: inventory + audio lane");
  StageTaskPlanInputs ingest;
  ingest.stage_plan =
      svp::builder::execution_plan_for_stage(svp::builder::BuildStage::media_ingest);
  require(plan_stage_tasks(ingest).size() == 1, "--stop-after media-ingest: inventory only");
}

void test_graph_cache_keys_follow_build_inputs() {
  const auto tasks = plan_stage_tasks(package_inputs());
  const svp::exec::TaskGraph a = make_stage_task_graph(tasks, "bs_test", std::string(64, 'a'));
  const svp::exec::TaskGraph b = make_stage_task_graph(tasks, "bs_test", std::string(64, 'a'));
  const svp::exec::TaskGraph c = make_stage_task_graph(tasks, "bs_test", std::string(64, 'b'));
  require(a.size() == tasks.size(), "graph has a node per task");
  for (std::size_t i = 0; i < a.size(); ++i) {
    require(a.node(i).spec.cache_key == b.node(i).spec.cache_key,
            "same build inputs give the same cache key");
    require(a.node(i).spec.cache_key != c.node(i).spec.cache_key,
            "different build inputs give a different cache key");
  }
}

void test_staging_capture_and_restore() {
  const fs::path source = scratch_dir("capture");
  write_text(source / "text" / "a.jsonl", "a\n");
  write_text(source / "text" / "crops" / "c.jpg", "jpeg");
  fs::create_directories(source / "text" / "empty");
  write_text(source / "spatial" / "depth.index.jsonl", "d\n");
  write_text(source / "spatial" / "masks.index.jsonl", "m\n");
  const StagingScope text{{"text/"}};
  const StagingScope depth{{"spatial/depth."}};

  const auto captured = capture_staging_scope(source, text);
  require(captured.size() == 5, "text/ capture holds 3 directories and 2 files");

  // Restore into a staging directory that holds stale and foreign entries.
  const fs::path target = scratch_dir("restore");
  write_text(target / "text" / "stale.jsonl", "old");
  write_text(target / "spatial" / "masks.index.jsonl", "foreign");
  restore_staging_scope(target, text, captured);
  require(!fs::exists(target / "text" / "stale.jsonl"), "restore removes stale scope files");
  require(fs::is_directory(target / "text" / "empty"), "restore recreates empty directories");
  require(read_text(target / "text" / "crops" / "c.jpg") == "jpeg", "restore writes files");
  require(read_text(target / "spatial" / "masks.index.jsonl") == "foreign",
          "restore leaves entries outside the scope alone");

  require(scopes_overlap(StagingScope{{"provenance/"}},
                         StagingScope{{"provenance/processors.jsonl"}}),
          "a directory scope overlaps a file inside it");
  require(!scopes_overlap(depth, StagingScope{{"spatial/masks."}}),
          "file-prefix scopes in one directory are disjoint");
  fs::remove_all(source);
  fs::remove_all(target);
}

void test_stage_products_round_trip() {
  StageTaskProducts products;
  products.staging.push_back({.relative_path = "text/", .kind = StagedEntryKind::directory});
  products.staging.push_back(
      {.relative_path = "text/a.jsonl", .kind = StagedEntryKind::file,
       .bytes = json_state_bytes(nlohmann::json{{"a", 1}})});
  products.staging.push_back(
      {.relative_path = "text/empty.jsonl", .kind = StagedEntryKind::file, .bytes = {}});
  products.states["foundation"] = json_state_bytes({{"key", "value"}});
  const StageTaskProducts copy = products;

  const EncodedStageProducts encoded = encode_stage_products(products);
  require(encoded.outputs.size() == 4, "manifest, two files, one state");
  require(encoded.outputs.front().role == "stage_manifest", "manifest comes first");
  const StageTaskProducts decoded = decode_stage_products(encoded.outputs, encoded.payloads);
  require(decoded.staging.size() == copy.staging.size(), "staging entries survive");
  for (std::size_t i = 0; i < decoded.staging.size(); ++i) {
    require(decoded.staging[i].relative_path == copy.staging[i].relative_path &&
                decoded.staging[i].bytes == copy.staging[i].bytes,
            "staging entry " + copy.staging[i].relative_path + " round-trips");
  }
  require(parse_json_state(decoded.states.at("foundation")) ==
              nlohmann::json{{"key", "value"}},
          "states round-trip");
}

svp::vision::FrameCatalog planned_catalog() {
  svp::vision::FrameCatalog catalog;
  catalog.register_frame(1000, "color");
  catalog.register_frame(2000, "canonical");
  catalog.register_frame(3000, "ocr");
  catalog.lock_to_plan();
  return catalog;
}

void test_frame_catalog_deltas_replay_in_any_order() {
  // Two stages that got different source frames for one sampling time.
  const svp::vision::SourceFrameId color_time{.stream_index = 0, .pts = 1, .timebase = {1, 30}};
  const svp::vision::SourceFrameId ocr_time{.stream_index = 0, .pts = -2, .timebase = {1, 30}};
  svp::vision::FrameCatalog color = planned_catalog();
  color.register_frame(1000, "color", true, color_time);
  svp::vision::FrameCatalog ocr = planned_catalog();
  ocr.register_frame(3000, "ocr");
  ocr.register_frame(1000, "ocr", false, ocr_time);

  svp::vision::FrameCatalog direct = planned_catalog();
  direct.register_frame(1000, "color", true, color_time);
  direct.register_frame(3000, "ocr");
  direct.register_frame(1000, "ocr", false, ocr_time);

  const auto same = [](const svp::vision::FrameCatalog& left,
                       const svp::vision::FrameCatalog& right) {
    const auto a = left.planned_entries();
    const auto b = right.planned_entries();
    if (a.size() != b.size()) return false;
    for (std::size_t i = 0; i < a.size(); ++i) {
      if (a[i].frame_id != b[i].frame_id || a[i].decoded != b[i].decoded ||
          a[i].keyframe != b[i].keyframe || a[i].purposes != b[i].purposes ||
          a[i].sources != b[i].sources) {
        return false;
      }
    }
    return true;
  };
  svp::vision::FrameCatalog forward = planned_catalog();
  apply_frame_catalog_delta(forward, frame_catalog_delta(color));
  apply_frame_catalog_delta(forward, frame_catalog_delta(ocr));
  svp::vision::FrameCatalog backward = planned_catalog();
  apply_frame_catalog_delta(backward, frame_catalog_delta(ocr));
  apply_frame_catalog_delta(backward, frame_catalog_delta(color));
  require(same(forward, direct), "replayed deltas equal direct registration");
  require(same(backward, direct), "delta replay order does not matter");
  require(direct.entries().size() == 2, "the undecoded planned frame stays undecoded");
}

void test_canonical_frames_round_trip() {
  svp::vision::DecodedCanonicalFrames frames;
  frames.decoding_attempted = true;
  frames.decoding_succeeded = true;
  frames.frames_attempted = 2;
  frames.frames_decoded = 1;
  frames.frames_missed = 1;
  frames.skipped_reason = "one miss";
  svp::vision::ColorRasterFrame frame;
  frame.frame_id = "frame_000002";
  frame.timestamp_us = 2000;
  frame.width = 2;
  frame.height = 1;
  frame.keyframe = true;
  frame.frame_index = 1;
  frame.pixels = {{1, 2, 3}, {4, 5, 6}};
  frames.frames.push_back(frame);

  const EncodedCanonicalFrames encoded = encode_canonical_frames(frames);
  const auto decoded = decode_canonical_frames_state(
      parse_json_state(json_state_bytes(encoded.index)), encoded.pixels);
  require(decoded.frames.size() == 1 && decoded.frames[0].pixels.size() == 2 &&
              decoded.frames[0].pixels[1].b == 6 && decoded.frames[0].keyframe &&
              decoded.frames[0].frame_id == "frame_000002" &&
              decoded.skipped_reason == "one miss" && decoded.frames_missed == 1,
          "canonical frames round-trip");
}

void test_journal_deleted_only_after_validated_publication() {
  const auto package_plan =
      svp::builder::execution_plan_for_stage(svp::builder::BuildStage::package_skeleton);
  svp::builder::PackageSkeletonStageResult package;
  package.package_written = true;
  package.validator_passes = true;
  require(!unfinished_publication(package_plan, package, std::nullopt),
          "a written, validated package lets the journal go");
  package.validator_passes = false;
  require(unfinished_publication(package_plan, package, std::nullopt).has_value(),
          "a package that fails strict validation keeps the journal");
  package.package_written = false;
  require(unfinished_publication(package_plan, package, std::nullopt).has_value(),
          "an unwritten package keeps the journal");

  svp::builder::SvpiPublicationResult svpi{.success = true, .validator_passed = false};
  package.package_written = true;
  package.validator_passes = true;
  require(unfinished_publication(package_plan, package, svpi).has_value(),
          "an SVPI that fails strict validation keeps the journal");
  svpi.validator_passed = true;
  require(!unfinished_publication(package_plan, package, svpi),
          "a written, validated SVPI lets the journal go");
  svpi.success = false;
  require(unfinished_publication(package_plan, package, svpi).has_value(),
          "an unwritten SVPI keeps the journal");

  const auto ingest_plan =
      svp::builder::execution_plan_for_stage(svp::builder::BuildStage::media_ingest);
  require(!unfinished_publication(ingest_plan, {}, std::nullopt),
          "--stop-after builds publish no package");
  require(kept_journal_note("x", "/tmp/out.svp-journal").find("--fresh") != std::string::npos,
          "the kept-journal note names --resume and --fresh");
}

// Every outcome of the SVPI write's decision to publish semantic sections.
void test_svpi_publishes_semantic_sections_only_from_a_valid_draft() {
  svp::builder::PackageSkeletonStageResult package;
  package.draft_validator_passes = true;
  require(!svpi_refusal_reason(/*semantic_content=*/true, package),
          "sections of a draft that passed strict validation are published");

  package.draft_validator_passes = false;
  const auto never_validated = svpi_refusal_reason(/*semantic_content=*/true, package);
  require(never_validated.has_value(), "sections of a draft never validated are refused");
  package.publication_refused = true;
  const auto failed_validation = svpi_refusal_reason(/*semantic_content=*/true, package);
  require(failed_validation.has_value(), "sections of a draft that failed validation are refused");
  require(never_validated != failed_validation, "the two refusals are told apart");

  require(!svpi_refusal_reason(/*semantic_content=*/false, package),
          "a sidecar without semantic sections needs no package draft");
}

// A journal written before the SVPI write recorded its validation errors
// still resumes.
void test_svpi_result_without_validation_errors_is_read() {
  nlohmann::json state = {{"success", false},
                          {"validator_passed", false},
                          {"error_message", "refused"},
                          {"blake3_state", "verified"},
                          {"binding_state", "bound"}};
  const auto read_back = [&state] {
    StageTaskProducts products;
    products.states["svpi_result"] = json_state_bytes(state);
    CommittedStageResults results;
    results.record(std::string{stage_task_id(StageTaskKind::svpi_write)}, products);
    return svpi_publication_result(results);
  };
  const auto older = read_back();
  require(older.validation_errors.empty(), "a missing list of errors reads as an empty one");
  require(older.error_message == "refused", "the older journal's other fields are read");

  svp::validation::ValidationFinding finding;
  finding.code = "ERR_EXAMPLE";
  state["validation_errors"] = nlohmann::json::array({finding});
  const auto current = read_back();
  require(current.validation_errors.size() == 1 &&
              current.validation_errors.front().code == finding.code,
          "recorded errors are read back");
}

}  // namespace

int main() {
  test_package_plan_overlaps_lanes();
  test_serial_plan_is_one_chain();
  test_single_heavy_lane_runs_audio_first();
  test_only_entities_composes_processors_jsonl();
  test_embedding_join_follows_lanes();
  test_svpi_and_stop_after_plans();
  test_graph_cache_keys_follow_build_inputs();
  test_staging_capture_and_restore();
  test_stage_products_round_trip();
  test_frame_catalog_deltas_replay_in_any_order();
  test_canonical_frames_round_trip();
  test_journal_deleted_only_after_validated_publication();
  test_svpi_publishes_semantic_sections_only_from_a_valid_draft();
  test_svpi_result_without_validation_errors_is_read();
  if (g_failures != 0) {
    std::cerr << g_failures << " task engine check(s) failed\n";
    return 1;
  }
  std::cout << "svp-builder task engine tests passed\n";
  return 0;
}
