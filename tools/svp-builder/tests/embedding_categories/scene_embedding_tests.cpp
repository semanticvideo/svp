// Owned by Wave 2 area B (scenes and shot coverage): the area's tests.
//
// The scene_text, scene_visual and shot_keyframe categories through the
// package embedding join and strict validation: which scenes require which
// vectors, that their owning references resolve, that a lost shot or a
// switched-off category is reported as RC2 §16.2.3 and §16.2.4 require, and
// that phantom and contradictory scene records are findings. Assertions use
// codes, paths and structured fields only.

#include "embedding_categories/embedding_category_producers.hpp"
#include "embedding_category_validations.hpp"
#include "embedding_coverage_check.hpp"
#include "embedding_coverage_record.hpp"
#include "embedding_test_package.hpp"
#include "fake_embedding_generator.hpp"
#include "model_cache_test_fixture.hpp"
#include "package_embedding_stage.hpp"

#include "svp/models/cache.hpp"
#include "svp/package/embedding_block_writer.hpp"
#include "svp/package/embedding_input_kind.hpp"
#include "svp/package/embedding_record_id.hpp"
#include "svp/package/embedding_reference_writer.hpp"
#include "svp/package/scene_embedding_references.hpp"
#include "svp/package/scene_transcript_window_policy.hpp"
#include "svp/package/transcript_chunk_records.hpp"
#include "svp/validation/code_registry.hpp"
#include "svp/vision/scene_text_input.hpp"
#include "svp/vision/scene_visual_embedding.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <map>
#include <optional>
#include <string>
#include <unistd.h>
#include <vector>

namespace {

namespace fs = std::filesystem;
namespace vt = svp::validation::test;
using Category = svp::package::EmbeddingCoverageCategory;
using Kind = svp::package::EmbeddingInputKind;

void require(bool condition, const std::string& what) {
  if (!condition) {
    std::cerr << "FAILED: " << what << '\n';
    std::abort();
  }
}

constexpr std::string_view kSceneId = "scene_000001";
constexpr std::string_view kSilentSceneId = "scene_000002";
// The shot keyframe's position in the fixture's complete_rows().
constexpr std::size_t kShotKeyframeRow = 1;
constexpr std::string_view kSceneVisualPath = "/embeddings/embeddings.index.jsonl#scene_visual";
constexpr std::string_view kSceneTextPath = "/embeddings/embeddings.index.jsonl#scene_text";
constexpr std::string_view kCoveragePrefix = "/provenance/embedding_coverage.json#/categories/";

std::string text_ref(std::string_view scene) {
  return svp::package::embedding_record_id(Kind::scene_transcript_window, scene);
}

std::string visual_ref(std::string_view scene) {
  return svp::package::embedding_record_id(Kind::scene_visual, scene);
}

// ---------------------------------------------------------------------------
// Validation fixtures: the shared embedding test package (one shot, one
// visible-text observation) plus a spoken scene holding that shot.

// The spoken scene covers the fixture's shot; its one word starts inside it.
nlohmann::json spoken_scene() {
  return {{"id", kSceneId}, {"start_us", 0}, {"end_us", vt::kTextRegionEndUs},
          {"shot_ids", {vt::kShotId}}};
}

void write_transcript(const fs::path& staging, const std::string& asr_status,
                      const std::vector<nlohmann::json>& words) {
  vt::write_jsonl(staging / "transcript" / "words.jsonl", words);
  std::ofstream(staging / "transcript" / "transcript.json")
      << nlohmann::json{{"asr_status", asr_status}}.dump();
}

std::vector<nlohmann::json> one_word() {
  return {{{"id", "word_000001"}, {"text", "hello"}, {"start_us", 100'000}, {"end_us", 200'000}}};
}

// Writes `scenes` and a completed transcript, then sets each scene's
// references as `refs` lists them. The package has no chunk layer, because
// scene_coverage() omits transcript chunks.
std::function<void(const fs::path&)> scene_layers(
    std::vector<nlohmann::json> scenes, std::vector<nlohmann::json> words,
    std::map<std::string, std::map<std::string, std::string>> refs,
    std::string asr_status = std::string(svp::package::kTranscriptCompletedAsrStatus)) {
  return [scenes = std::move(scenes), words = std::move(words), refs = std::move(refs),
          asr_status](const fs::path& staging) mutable {
    for (nlohmann::json& scene : scenes) {
      if (const auto found = refs.find(scene.at("id").get<std::string>()); found != refs.end()) {
        for (const auto& [field, id] : found->second) scene[field] = id;
      }
    }
    vt::write_jsonl(staging / "timeline" / "scenes.jsonl", scenes);
    write_transcript(staging, asr_status, words);
    fs::remove(staging / svp::package::kTranscriptChunksPath);
  };
}

vt::FixtureRow scene_row(Kind kind, std::string_view scene, std::vector<float> vector,
                         std::int64_t start_us, std::int64_t end_us) {
  vt::FixtureRow fixture;
  fixture.row.id = svp::package::embedding_record_id(kind, scene);
  fixture.row.set_id = kind == Kind::scene_visual ? vt::vision_set().id : vt::text_set().id;
  fixture.row.input_kind = kind;
  fixture.row.input_ref = std::string{scene};
  fixture.row.time = svp::package::EmbeddingInterval{.start_us = start_us, .end_us = end_us};
  fixture.vector = std::move(vector);
  return fixture;
}

// The spoken scene's text and visual rows: its visual vector is its one
// shot's keyframe vector (RC2 §16.2.6 item 2).
std::vector<vt::FixtureRow> spoken_scene_rows() {
  std::vector<vt::FixtureRow> rows = vt::complete_rows();
  rows.push_back(scene_row(Kind::scene_transcript_window, kSceneId,
                           vt::unit_vector(vt::text_set().dimension, 31), 0, vt::kTextRegionEndUs));
  rows.push_back(scene_row(Kind::scene_visual, kSceneId, vt::shot_keyframe_row().vector, 0,
                           vt::kTextRegionEndUs));
  return rows;
}

std::map<std::string, std::map<std::string, std::string>> both_refs() {
  return {{std::string{kSceneId},
           {{"text_embedding_ref", text_ref(kSceneId)},
            {"visual_embedding_ref", visual_ref(kSceneId)}}}};
}

// Every category enabled except `omitted` and transcript chunks, which the
// spoken word would otherwise require.
nlohmann::json scene_coverage(std::map<std::string, std::string> omitted = {}) {
  omitted.emplace("transcript_chunk", svp::package::kTranscriptChunkEmbeddingsSwitch.flag);
  return vt::coverage_record(omitted);
}

vt::PackageSpec spoken_scene_package() {
  vt::PackageSpec spec;
  spec.rows = spoken_scene_rows();
  spec.coverage = scene_coverage();
  spec.edit_staging = scene_layers({spoken_scene()}, one_word(), both_refs());
  return spec;
}

// The embedding findings of `spec`'s package, without the notice that
// scene_coverage() omits transcript chunks.
std::vector<svp::validation::ValidationFinding> scene_findings(const std::string& name,
                                                               const vt::PackageSpec& spec) {
  auto findings = vt::embedding_findings(vt::build_and_validate(name, spec));
  std::erase_if(findings, [](const auto& finding) {
    return finding.code == svp::validation::kCodeEmbeddingOmittedByRequest &&
           finding.path == std::string{kCoveragePrefix} + "transcript_chunk";
  });
  return findings;
}

void require_no_findings(const std::vector<svp::validation::ValidationFinding>& findings,
                         const std::string& what) {
  for (const auto& finding : findings) {
    std::cerr << finding.code << ' ' << finding.path << ' ' << finding.message << '\n';
  }
  require(findings.empty(), what);
}

bool path_starts_with(const std::vector<svp::validation::ValidationFinding>& findings,
                      std::string_view code, std::string_view prefix) {
  return std::any_of(findings.begin(), findings.end(), [&](const auto& finding) {
    return finding.code == code && finding.path.starts_with(prefix);
  });
}

// ---------------------------------------------------------------------------
// Policy

// The window holds the units whose owning word starts in the half-open scene
// interval, attached records included; a boundary word belongs where it
// starts.
void test_scene_window_policy() {
  using svp::package::TranscriptChunkWord;
  const std::vector<TranscriptChunkWord> words{
      {.id = "word_000001", .text = "one", .start_us = 0, .end_us = 900},
      {.id = "word_000002", .text = "two", .start_us = 900, .end_us = 1'200},
      {.id = "word_000003", .text = ",", .start_us = 1'000, .end_us = 1'200,
       .attached_to_word_id = "word_000002"},
      {.id = "word_000004", .text = "three", .start_us = 1'000, .end_us = 1'500},
  };
  const std::vector<svp::package::SceneInterval> scenes{
      {.id = "scene_a", .start_us = 0, .end_us = 1'000},
      {.id = "scene_b", .start_us = 1'000, .end_us = 2'000},
      {.id = "scene_c", .start_us = 2'000, .end_us = 3'000}};
  const auto windows = svp::package::plan_scene_transcript_windows(
      svp::package::kTranscriptCompletedAsrStatus, words, scenes);
  require(windows.size() == 3, "one window per scene");
  require(windows[0].records.has_value() && windows[0].records->first_record == 0 &&
              windows[0].records->last_record == 2,
          "a straddling word and its attachment belong to the scene where the word starts");
  require(windows[1].records.has_value() && windows[1].records->first_record == 3 &&
              windows[1].records->last_record == 3,
          "a word starting on the shared edge belongs to the later scene");
  require(windows[0].has_text && windows[1].has_text && !windows[2].has_text &&
              !windows[2].records.has_value(),
          "a scene with no words has an empty window");
  require(svp::package::render_scene_transcript_window(words, windows[0]) == "one two,",
          "the window renders with the transcript chunk rendering");

  bool blocked = false;
  try {
    (void)svp::package::plan_scene_transcript_windows("blocked", words, scenes);
  } catch (const svp::package::TranscriptChunkPolicyError& error) {
    blocked = error.kind() == svp::package::TranscriptChunkPolicyError::Kind::transcript_not_completed;
  }
  require(blocked, "a blocked transcript never establishes empty windows");
}

// Member keyframes sum in keyframe-time order; one member is used directly; a
// sum with no direction has no aggregate.
void test_scene_visual_aggregate() {
  const std::vector<float> x{1.0F, 0.0F};
  const std::vector<float> y{0.0F, 1.0F};
  const std::vector<float> minus_x{-1.0F, 0.0F};
  const auto two = svp::vision::aggregate_scene_visual(
      {{.shot_id = "shot_b", .sample_time_us = 5, .vector = y},
       {.shot_id = "shot_a", .sample_time_us = 5, .vector = x}});
  const auto inverse = static_cast<float>(1.0 / std::sqrt(2.0));
  require(two.has_value() && (*two)[0] == inverse && (*two)[1] == inverse,
          "two members are summed with equal weight and L2-normalized");
  const auto one = svp::vision::aggregate_scene_visual(
      {{.shot_id = "shot_a", .sample_time_us = 0, .vector = x}});
  require(one.has_value() && *one == x, "a one-shot scene uses its shot vector");
  require(!svp::vision::aggregate_scene_visual(
               {{.shot_id = "shot_a", .sample_time_us = 0, .vector = x},
                {.shot_id = "shot_b", .sample_time_us = 1, .vector = minus_x}})
               .has_value(),
          "a zero aggregate is not a vector");
  require(!svp::vision::aggregate_scene_visual({}).has_value(), "no members, no vector");
}

// ---------------------------------------------------------------------------
// Validation

void test_categories_are_registered() {
  for (const Category category : std::array{Category::scene_text, Category::scene_visual,
                                            Category::shot_keyframe}) {
    const std::string key(svp::package::embedding_coverage_category_info(category).key);
    (void)svp::builder::embedding_category_producer_of(category);
    require(svp::validation::embedding_category_validation(category).category == category,
            key + " has its validation unit");
    require(svp::package::embedding_coverage_category_info(category).active,
            key + " is built and enforced");
  }
}

// Both eligible scene references resolve to their rows.
void test_both_scene_refs_resolve() {
  require_no_findings(scene_findings("scene-refs", spoken_scene_package()),
                      "a spoken scene with both rows and references validates");
}

// A scene with an empty window carries no text reference and still has
// visual coverage; without its visual row, visual coverage is missing.
void test_empty_window_keeps_visual_coverage() {
  vt::PackageSpec spec;
  spec.rows = vt::complete_rows();
  spec.rows.push_back(scene_row(Kind::scene_visual, kSceneId, vt::shot_keyframe_row().vector, 0,
                                vt::kTextRegionEndUs));
  spec.coverage = scene_coverage();
  spec.edit_staging =
      scene_layers({spoken_scene()}, {}, {{std::string{kSceneId},
                                           {{"visual_embedding_ref", visual_ref(kSceneId)}}}});
  require_no_findings(scene_findings("scene-silent", spec),
                      "a silent scene with only its visual row validates");

  spec.rows = vt::complete_rows();
  spec.edit_staging = scene_layers({spoken_scene()}, {}, {});
  const auto missing = scene_findings("scene-silent-missing", spec);
  require(vt::has_finding(missing, svp::validation::kCodeEmbeddingRequiredCoverageMissing,
                          kSceneVisualPath) &&
              !path_starts_with(missing, svp::validation::kCodeEmbeddingRequiredCoverageMissing,
                                kSceneTextPath),
          "a silent scene needs its visual row and no text row");
}

// A two-shot scene's visual vector is the aggregate of both keyframes: the
// vector of either shot alone is not.
void test_multi_shot_scene_membership() {
  static constexpr std::string_view kSecondShot = "shot_000002";
  static constexpr std::string_view kSecondFrame = "frame_000007";
  static constexpr std::int64_t kSecondPtsUs = vt::kFramePtsUs + 1;
  vt::FixtureRow second = vt::shot_keyframe_row();
  second.row.id = svp::package::embedding_record_id(Kind::shot_keyframe, kSecondShot);
  second.row.input_ref = std::string{kSecondShot};
  second.row.source_order = 1;
  second.row.time = svp::package::EmbeddingSample{.sample_time_us = kSecondPtsUs,
                                                  .source_frame_ref = std::string{kSecondFrame}};
  second.vector = vt::unit_vector(vt::vision_set().dimension, 41);
  const std::vector<float> first = vt::shot_keyframe_row().vector;
  const auto aggregate = svp::vision::aggregate_scene_visual(
      {{.shot_id = std::string{vt::kShotId}, .sample_time_us = vt::kFramePtsUs, .vector = first},
       {.shot_id = std::string{kSecondShot}, .sample_time_us = kSecondPtsUs,
        .vector = second.vector}});
  require(aggregate.has_value(), "the fixture keyframes have an aggregate");

  vt::PackageSpec spec = spoken_scene_package();
  spec.rows.insert(spec.rows.begin() + kShotKeyframeRow + 1, second);
  spec.rows.back().vector = *aggregate;
  nlohmann::json scene = spoken_scene();
  scene["shot_ids"] = {vt::kShotId, kSecondShot};
  spec.edit_staging = [layers = scene_layers({scene}, one_word(), both_refs())](
                          const fs::path& staging) {
    layers(staging);
    auto frames = vt::read_jsonl(staging / "timeline" / "frames.jsonl");
    frames.push_back({{"id", kSecondFrame}, {"pts_us", kSecondPtsUs}});
    vt::write_jsonl(staging / "timeline" / "frames.jsonl", frames);
    auto shots = vt::read_jsonl(staging / "timeline" / "shots.jsonl");
    shots.push_back({{"id", kSecondShot}, {"start_frame_id", kSecondFrame},
                     {"start_us", 0}, {"end_us", vt::kTextRegionEndUs}});
    vt::write_jsonl(staging / "timeline" / "shots.jsonl", shots);
  };
  require_no_findings(scene_findings("scene-two-shots", spec),
                      "a two-shot scene with its members' aggregate validates");

  spec.rows.back().vector = first;
  require(vt::has_code(scene_findings("scene-one-of-two-shots", spec),
                       svp::validation::kCodeEmbeddingRecordInvalid),
          "a vector that leaves out a member shot is invalid");
}

// A lost shot keyframe result is missing shot coverage, and the scene that
// holds the shot is missing its visual coverage.
void test_lost_shot_fails_coverage() {
  vt::PackageSpec spec = spoken_scene_package();
  spec.rows.erase(spec.rows.begin() + kShotKeyframeRow);
  const auto findings = scene_findings("scene-lost-shot", spec);
  require(vt::has_finding(findings, svp::validation::kCodeEmbeddingRequiredCoverageMissing,
                          "/embeddings/embeddings.index.jsonl#shot_keyframe"),
          "the shot without a keyframe row is missing coverage");
  require(vt::has_finding(findings, svp::validation::kCodeEmbeddingRequiredCoverageMissing,
                          "/timeline/scenes.jsonl:1"),
          "the scene whose member shot lost its keyframe is missing visual coverage");
}

// With scene embeddings omitted by request there are no scene rows or
// references and each scene category reports the omission; the same package
// without its coverage record is missing both categories.
void test_omitted_scenes_are_recorded() {
  vt::PackageSpec spec;
  spec.rows = vt::complete_rows();
  spec.coverage = scene_coverage(
      {{"scene_text", "--scene-embeddings"}, {"scene_visual", "--scene-embeddings"}});
  spec.edit_staging = scene_layers({spoken_scene()}, one_word(), {});
  const auto omitted = scene_findings("scene-omitted", spec);
  for (const std::string_view key : {"scene_text", "scene_visual"}) {
    require(vt::has_finding(omitted, svp::validation::kCodeEmbeddingOmittedByRequest,
                            std::string{kCoveragePrefix} + std::string{key}),
            std::string{key} + " reports its omission by request");
  }
  require(omitted.size() == 2, "an honored omission has no other embedding finding");

  spec.coverage.reset();
  const auto legacy = scene_findings("scene-omission-record-removed", spec);
  require(vt::has_finding(legacy, svp::validation::kCodeEmbeddingRequiredCoverageMissing,
                          kSceneVisualPath) &&
              vt::has_finding(legacy, svp::validation::kCodeEmbeddingRequiredCoverageMissing,
                              kSceneTextPath),
          "without the coverage record the scene gaps are missing coverage");

  spec.coverage = scene_coverage(
      {{"scene_text", "--scene-embeddings"}, {"scene_visual", "--scene-embeddings"}});
  spec.edit_staging = scene_layers({spoken_scene()}, one_word(),
                                   {{std::string{kSceneId},
                                     {{"visual_embedding_ref", visual_ref(kSceneId)}}}});
  require(vt::has_finding(scene_findings("scene-omitted-with-ref", spec),
                          svp::validation::kCodeEmbeddingRecordInvalid,
                          std::string{kCoveragePrefix} + "scene_visual"),
          "a scene reference in an omitted category is a contradiction");
}

// A blocked transcript cannot establish that a scene window is empty.
void test_blocked_transcript_is_not_empty() {
  vt::PackageSpec spec = spoken_scene_package();
  spec.rows = vt::complete_rows();
  spec.rows.push_back(scene_row(Kind::scene_visual, kSceneId, vt::shot_keyframe_row().vector, 0,
                                vt::kTextRegionEndUs));
  spec.edit_staging = scene_layers(
      {spoken_scene()}, {}, {{std::string{kSceneId},
                              {{"visual_embedding_ref", visual_ref(kSceneId)}}}},
      "blocked");
  require(vt::has_finding(scene_findings("scene-blocked", spec),
                          svp::validation::kCodeEmbeddingRequiredCoverageMissing, kSceneTextPath),
          "scene text coverage is missing when the transcript is blocked");
}

// Phantom rows, a text claim for an empty window, and a visual vector that is
// not its members' aggregate are findings.
void test_phantom_and_contradictory_scene_records() {
  vt::PackageSpec phantom = spoken_scene_package();
  phantom.rows.push_back(scene_row(Kind::scene_visual, "scene_000099",
                                   vt::shot_keyframe_row().vector, 0, vt::kTextRegionEndUs));
  require(vt::has_code(scene_findings("scene-phantom", phantom),
                       svp::validation::kCodeEmbeddingUnresolvedReference),
          "a row for a scene that does not exist is unresolved");

  // The silent scene claims a text row although its window has no words.
  vt::PackageSpec claimed;
  claimed.rows = spoken_scene_rows();
  claimed.rows.push_back(scene_row(Kind::scene_transcript_window, kSilentSceneId,
                                   vt::unit_vector(vt::text_set().dimension, 32),
                                   vt::kTextRegionEndUs, vt::kTextRegionEndUs + 1'000'000));
  claimed.rows.push_back(scene_row(Kind::scene_visual, kSilentSceneId,
                                   vt::shot_keyframe_row().vector, vt::kTextRegionEndUs,
                                   vt::kTextRegionEndUs + 1'000'000));
  nlohmann::json silent = {{"id", kSilentSceneId},
                           {"start_us", vt::kTextRegionEndUs},
                           {"end_us", vt::kTextRegionEndUs + 1'000'000},
                           {"shot_ids", {vt::kShotId}}};
  auto refs = both_refs();
  refs[std::string{kSilentSceneId}] = {{"text_embedding_ref", text_ref(kSilentSceneId)},
                                       {"visual_embedding_ref", visual_ref(kSilentSceneId)}};
  claimed.coverage = scene_coverage();
  claimed.edit_staging = scene_layers({spoken_scene(), silent}, one_word(), refs);
  const auto contradictory = scene_findings("scene-empty-claim", claimed);
  require(vt::has_code(contradictory, svp::validation::kCodeEmbeddingUnresolvedReference),
          "a text row for an empty window has no expected source");

  // The spoken scene's visual vector is not its one shot's vector.
  vt::PackageSpec wrong = spoken_scene_package();
  wrong.rows.back().vector = vt::unit_vector(vt::vision_set().dimension, 77);
  require(vt::has_code(scene_findings("scene-wrong-aggregate", wrong),
                       svp::validation::kCodeEmbeddingRecordInvalid),
          "a visual vector that is not its members' aggregate is invalid");

  // A scene without shot membership is missing visual coverage.
  vt::PackageSpec no_shots = spoken_scene_package();
  nlohmann::json shotless = spoken_scene();
  shotless["shot_ids"] = nlohmann::json::array();
  no_shots.edit_staging = scene_layers({shotless}, one_word(), both_refs());
  require(vt::has_finding(scene_findings("scene-no-shots", no_shots),
                          svp::validation::kCodeEmbeddingRequiredCoverageMissing,
                          "/timeline/scenes.jsonl:1"),
          "a scene without shot membership is missing visual coverage");
}

// A shot declares one keyframe, the designated frame at its own time.
void test_shot_keyframe_is_the_designated_frame() {
  // The writer refuses a second row, so it is added to the written index.
  vt::PackageSpec twice = spoken_scene_package();
  twice.edit_after_index = [](const fs::path& staging) {
    const fs::path index = staging / std::string(svp::package::kEmbeddingIndexPath);
    auto rows = vt::read_jsonl(index);
    nlohmann::json second = rows.at(kShotKeyframeRow);
    second["id"] = second.at("id").get<std::string>() + "_other";
    rows.push_back(second);
    vt::write_jsonl(index, rows);
  };
  require(vt::has_code(scene_findings("shot-two-keyframes", twice),
                       svp::validation::kCodeEmbeddingRecordInvalid),
          "a second keyframe row for one shot is a finding");

  for (const bool wrong_frame : {true, false}) {
    vt::PackageSpec spec = spoken_scene_package();
    spec.rows[kShotKeyframeRow].row.time = svp::package::EmbeddingSample{
        .sample_time_us = wrong_frame ? vt::kFramePtsUs : vt::kFramePtsUs + 1,
        .source_frame_ref = wrong_frame ? "frame_000099" : std::string{vt::kFrameId}};
    require(vt::has_code(scene_findings("shot-wrong-frame", spec),
                         svp::validation::kCodeEmbeddingUnresolvedReference),
            "a keyframe row must use the shot's designated frame and its time");
  }
}

// ---------------------------------------------------------------------------
// Package embedding join

using namespace svp::builder;

struct NullSink : BuildProgressSink {
  void emit(const ProgressEvent&) override {}
};

fs::path make_staging() {
  auto pattern = (fs::temp_directory_path() / "scene-embedding-XXXXXX").string();
  require(::mkdtemp(pattern.data()) != nullptr, "temporary staging directory");
  return fs::path(pattern);
}

// Three shots whose first frames have analysis dimensions; scene_000001 holds
// two of them and scene_000002 one. The transcript is completed with no
// words, so every scene window is empty.
void write_join_sources(const fs::path& staging) {
  std::vector<nlohmann::json> frames;
  std::vector<nlohmann::json> shots;
  for (int index = 1; index <= 3; ++index) {
    const std::string frame = "frame_00000" + std::to_string(index);
    frames.push_back({{"id", frame}, {"pts_us", index * 40'000}, {"analysis_width", 64},
                      {"analysis_height", 36}});
    shots.push_back({{"id", "shot_00000" + std::to_string(index)}, {"start_frame_id", frame}});
  }
  vt::write_jsonl(staging / "timeline" / "frames.jsonl", frames);
  vt::write_jsonl(staging / "timeline" / "shots.jsonl", shots);
  vt::write_jsonl(staging / "timeline" / "scenes.jsonl",
                  {{{"id", kSceneId}, {"start_us", 0}, {"end_us", 80'000},
                    {"shot_ids", {"shot_000001", "shot_000002"}}},
                   {{"id", kSilentSceneId}, {"start_us", 80'000}, {"end_us", 160'000},
                    {"shot_ids", {"shot_000003"}}}});
  write_transcript(staging, std::string(svp::package::kTranscriptCompletedAsrStatus), {});
}

struct JoinFixture {
  fs::path staging = make_staging();
  fs::path cache = svp::builder::test::write_embedding_model_cache(
      staging.parent_path() / (staging.filename().string() + "-models"));
  BuildPipelineOptions options;
  nlohmann::json output;
  NullSink sink;
  svp::vision::EmbeddingGenerationResult vision_lane;

  JoinFixture() {
    write_join_sources(staging);
    options.model_cache_dir = cache;
    svp::vision::EmbeddingGenerationOptions generation;
    generation.model_cache_root = cache;
    vision_lane = svp::builder::test::generate_fake_embeddings(generation, staging);
  }
  ~JoinFixture() {
    fs::remove_all(staging);
    fs::remove_all(cache);
  }

  PackageEmbeddingStageResult run() {
    BuildPipelineContext context{options, {}, {}, staging, {}, false, output, {}, sink};
    return run_package_embedding_stage(context, make_package_embedding_settings(options),
                                       vision_lane);
  }
};

std::vector<nlohmann::json> index_rows(const fs::path& staging, Kind kind) {
  std::vector<nlohmann::json> rows;
  for (const nlohmann::json& row :
       vt::read_jsonl(staging / std::string(svp::package::kEmbeddingIndexPath))) {
    if (row.at("input_kind") == svp::package::embedding_input_kind_name(kind)) {
      rows.push_back(row);
    }
  }
  return rows;
}

// Every scene gets its visual vector and reference, aggregated from its
// member keyframes, while empty windows get no text vector or reference.
void test_join_writes_scene_visuals_for_silent_scenes() {
  JoinFixture fixture;
  const PackageEmbeddingStageResult result = fixture.run();
  const auto visuals = index_rows(fixture.staging, Kind::scene_visual);
  require(visuals.size() == 2 && index_rows(fixture.staging, Kind::scene_transcript_window).empty(),
          "silent scenes get a visual row each and no text row");
  require(result.coverage_record.at("categories").at("scene_text").at("state") == "enabled" &&
              result.coverage_record.at("categories").at("scene_visual").at("state") == "enabled",
          "both scene categories are recorded enabled");
  const auto scenes = vt::read_jsonl(fixture.staging / "timeline" / "scenes.jsonl");
  for (const nlohmann::json& scene : scenes) {
    const std::string id = scene.at("id");
    require(scene.value("visual_embedding_ref", "") == visual_ref(id) &&
                !scene.contains("text_embedding_ref"),
            id + " names its visual row and no text row");
  }
  require(visuals[0].at("input_ref") == kSceneId && visuals[0].at("start_us") == 0 &&
              visuals[0].at("end_us") == 80'000,
          "the visual row carries its scene's interval");
}

// A single lost shot keyframe fails the join, which leaves no scene
// references behind.
void test_join_fails_on_a_lost_shot() {
  JoinFixture fixture;
  auto& rows = fixture.vision_lane.embeddings;
  rows.erase(std::find_if(rows.begin(), rows.end(), [](const auto& row) {
    return row.input_kind == "shot_keyframe" && row.input_ref == "shot_000002";
  }));
  std::optional<EmbeddingCoverageGap> gap;
  try {
    (void)fixture.run();
  } catch (const EmbeddingCoverageError& error) {
    gap = error.gap();
  }
  require(gap.has_value() && gap->missing_count == 1, "one lost shot fails coverage");
  for (const nlohmann::json& scene : vt::read_jsonl(fixture.staging / "timeline" / "scenes.jsonl")) {
    require(!scene.contains("visual_embedding_ref"), "a failed join sets no scene reference");
  }
}

// A blocked transcript joins with no scene text rows, both categories still
// recorded enabled and every visual vector present; validation then reports
// scene text as missing (test_blocked_transcript_is_not_empty).
void test_join_keeps_blocked_transcript_enabled() {
  JoinFixture fixture;
  write_transcript(fixture.staging, "blocked", {});
  const PackageEmbeddingStageResult result = fixture.run();
  require(index_rows(fixture.staging, Kind::scene_transcript_window).empty() &&
              index_rows(fixture.staging, Kind::scene_visual).size() == 2,
          "a blocked transcript leaves only the visual rows");
  require(result.coverage_record.at("categories").at("scene_text").at("state") == "enabled",
          "a blocked transcript is never recorded as an omission");
}

// A scene with words and no usable text model fails the join.
void test_join_fails_without_scene_text() {
  JoinFixture fixture;
  fixture.options.capability_switches.transcript_chunk_embeddings = false;
  write_transcript(fixture.staging, std::string(svp::package::kTranscriptCompletedAsrStatus),
                   {{{"id", "word_000001"}, {"text", "hello"}, {"start_us", 10}, {"end_us", 20}}});
  std::optional<EmbeddingCoverageGap> gap;
  try {
    (void)fixture.run();
  } catch (const EmbeddingCoverageError& error) {
    gap = error.gap();
  }
  require(gap.has_value() && gap->category == Category::scene_text && gap->missing_count == 1,
          "a nonempty window that was not embedded fails coverage");
}

// A spoken scene through the whole join with the installed text model: its
// text and visual rows share the scene interval and both references name
// them, while the silent scene keeps only its visual one.
void test_join_embeds_spoken_scene(const fs::path& cache) {
  JoinFixture fixture;
  fixture.options.model_cache_dir = cache;
  svp::vision::EmbeddingGenerationOptions generation;
  generation.model_cache_root = cache;
  fixture.vision_lane = svp::builder::test::generate_fake_embeddings(generation, fixture.staging);
  write_transcript(fixture.staging, std::string(svp::package::kTranscriptCompletedAsrStatus),
                   {{{"id", "word_000001"}, {"text", "hello"}, {"start_us", 10}, {"end_us", 20}}});
  (void)fixture.run();
  const auto text = index_rows(fixture.staging, Kind::scene_transcript_window);
  require(text.size() == 1 && text[0].at("input_ref") == kSceneId && text[0].at("start_us") == 0 &&
              text[0].at("end_us") == 80'000,
          "the spoken scene has one text row over its whole interval");
  const auto scenes = vt::read_jsonl(fixture.staging / "timeline" / "scenes.jsonl");
  require(scenes.at(0).at("text_embedding_ref") == text[0].at("id") &&
              scenes.at(0).value("visual_embedding_ref", "") == visual_ref(kSceneId),
          "the spoken scene names both rows");
  require(!scenes.at(1).contains("text_embedding_ref") &&
              scenes.at(1).value("visual_embedding_ref", "") == visual_ref(kSilentSceneId),
          "the silent scene names only its visual row");
  std::cout << "spoken scene join: PASS\n";
}

// Scene windows are dispatched under their own producer, whatever the caller
// set, and the dispatched vectors become the rows.
void test_scene_text_dispatch_producer(const fs::path& cache) {
  const std::vector<float> vector = vt::unit_vector(svp::vision::kTextEmbeddingDimension, 51);
  std::string producer;
  svp::vision::SearchDocumentEmbeddingRequest request;
  request.model_cache_root = cache;
  request.threads = {.intra_op = 2, .inter_op = 1};
  request.producer = "text_observation";
  request.dispatcher = [&](const svp::vision::TextEmbeddingDispatch& dispatch, const auto&, auto,
                           const auto&) {
    producer = dispatch.producer;
    return std::vector<svp::vision::TextEmbeddingOutcome>(dispatch.items.size(),
                                                          {.vector = vector});
  };
  const std::vector<svp::vision::SceneTranscriptWindowInput> windows{
      {.scene_id = std::string{kSceneId}, .start_us = 0, .end_us = 10, .text = "hello"}};
  const auto embedded = svp::vision::embed_scene_transcript_windows(request, windows);
  require(producer == svp::vision::kSceneTranscriptWindowInputKind,
          "scene text is dispatched as scene_transcript_window");
  require(embedded.blocker.empty() && embedded.embeddings.size() == 1 &&
              embedded.embeddings[0].vector == vector,
          "the dispatched vector is the scene's row");
  std::cout << "scene text dispatch: PASS\n";
}

// Both references of every scene are written together or not at all.
void test_failed_reference_rewrite_changes_nothing() {
  const fs::path staging = make_staging();
  write_join_sources(staging);
  const auto before = vt::read_jsonl(staging / "timeline" / "scenes.jsonl");
  std::vector<svp::vision::ProducedEmbedding> committed;
  for (const std::string_view scene : {kSceneId, std::string_view{"scene_000099"}}) {
    committed.push_back({.source_id = std::string{scene}, .input_kind = "scene_visual",
                         .input_ref = std::string{scene}});
  }
  bool threw = false;
  try {
    svp::package::apply_scene_embedding_references(staging, committed);
  } catch (const svp::package::EmbeddingReferenceError&) {
    threw = true;
  }
  require(threw && vt::read_jsonl(staging / "timeline" / "scenes.jsonl") == before,
          "a reference to a missing scene leaves every scene unchanged");
  fs::remove_all(staging);
}

// With --scene-embeddings=off the join writes no scene rows or references
// and records both categories as omitted by request.
void test_join_with_scene_embeddings_off() {
  JoinFixture fixture;
  fixture.options.capability_switches.scene_embeddings = false;
  const PackageEmbeddingStageResult result = fixture.run();
  require(index_rows(fixture.staging, Kind::scene_visual).empty() &&
              index_rows(fixture.staging, Kind::scene_transcript_window).empty(),
          "no scene rows are written");
  for (const nlohmann::json& scene : vt::read_jsonl(fixture.staging / "timeline" / "scenes.jsonl")) {
    require(!scene.contains("visual_embedding_ref") && !scene.contains("text_embedding_ref"),
            "no scene reference is written");
  }
  for (const char* key : {"scene_text", "scene_visual"}) {
    const nlohmann::json& entry = result.coverage_record.at("categories").at(key);
    require(entry.at("state") == "omitted_by_request" &&
                entry.at("switch") == svp::package::kSceneEmbeddingsSwitch.flag,
            std::string(key) + " is recorded as omitted by request");
  }
  require(!index_rows(fixture.staging, Kind::shot_keyframe).empty(),
          "shot keyframes are still written");
}

}  // namespace

int main() {
  test_scene_window_policy();
  test_scene_visual_aggregate();
  test_categories_are_registered();
  test_both_scene_refs_resolve();
  test_empty_window_keeps_visual_coverage();
  test_multi_shot_scene_membership();
  test_lost_shot_fails_coverage();
  test_omitted_scenes_are_recorded();
  test_blocked_transcript_is_not_empty();
  test_phantom_and_contradictory_scene_records();
  test_shot_keyframe_is_the_designated_frame();
  test_join_writes_scene_visuals_for_silent_scenes();
  test_join_fails_on_a_lost_shot();
  test_join_keeps_blocked_transcript_enabled();
  test_join_fails_without_scene_text();
  test_join_with_scene_embeddings_off();
  test_failed_reference_rewrite_changes_nothing();
  const fs::path cache = svp::models::model_cache_root();
  if (fs::exists(cache / svp::models::kNomicEmbedTextV15ModelId) &&
      fs::exists(cache / svp::models::kNomicEmbedVisionV15ModelId)) {
    test_join_embeds_spoken_scene(cache);
    test_scene_text_dispatch_producer(cache);
  } else {
    std::cout << "Skipping the spoken scene join: embedding models not installed in " << cache
              << '\n';
  }
  return 0;
}
