// One package with every embedding category, staged from a real clip and
// joined by the real package embedding join, for the strict validator: it
// passes whole, a vector of any input kind that goes missing fails the
// category it covers, and the chunk, crop and scene processor records name what
// RC2 §18.1 requires. Text and crops are embedded by tiny models that run, voices
// by the controlled sherpa-onnx; only the vision lane's vectors, which the
// join takes ready-made, are the test fake's.
//
// Needs ffmpeg and ffprobe; skips without them.

#include "controlled_sherpa.hpp"
#include "embedding_categories/speaker_voice_embedding_producer.hpp"
#include "embedding_test_package.hpp"
#include "engine/produced_embeddings_codec.hpp"
#include "engine/stage_task_environment.hpp"
#include "engine/stage_task_plan.hpp"
#include "fake_embedding_generator.hpp"
#include "model_cache_test_fixture.hpp"
#include "package_embedding_stage.hpp"
#include "processor_provenance.hpp"
#include "real_media_fixture.hpp"
#include "speaker_voice/voice_package_contents.hpp"
#include "speaker_voice/voice_scenarios.hpp"
#include "speaker_voice/voice_staging.hpp"
#include "tiny_text_model.hpp"

#include "svp/media/media_ingest_plan.hpp"
#include "svp/media/media_probe.hpp"
#include "svp/models/reference_processor_model_ids.hpp"
#include "svp/package/binary_blocks_manifest.hpp"
#include "svp/package/embedding_coverage_category.hpp"
#include "svp/package/embedding_input_kind.hpp"
#include "svp/package/embedding_processor_ids.hpp"
#include "svp/package/entity_primary_crop_policy.hpp"
#include "svp/package/scene_embedding_provenance.hpp"
#include "svp/package/scene_embedding_references.hpp"
#include "svp/package/transcript_chunk_records.hpp"
#include "svp/validation/code_registry.hpp"
#include "svp/vision/visual_entity_sampling.hpp"
#include "svp/vision/visual_entity_window_ownership.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace {

namespace fs = std::filesystem;
namespace vt = svp::validation::test;
using namespace svp::builder;
using namespace svp::builder::test;
using Json = nlohmann::json;
using Kind = svp::package::EmbeddingInputKind;
using vt::require;

constexpr std::int64_t kMicrosecondsPerSecond = 1'000'000;
constexpr std::int64_t kClipEndUs = kRealClipSeconds * kMicrosecondsPerSecond;
constexpr std::int64_t kSceneCutUs = kClipEndUs / 2;

constexpr Kind kEveryKind[] = {Kind::text_observation,        Kind::shot_keyframe,
                               Kind::transcript_chunk,        Kind::scene_transcript_window,
                               Kind::scene_visual,            Kind::entity_primary_crop,
                               Kind::speaker_voice,           Kind::speaker_voice_observation};

struct NullSink : BuildProgressSink {
  void emit(const ProgressEvent&) override {}
};

void write_text_file(const fs::path& path, const std::string& bytes) {
  fs::create_directories(path.parent_path());
  std::ofstream(path, std::ios::binary | std::ios::trunc) << bytes;
}

// The voice bundle beside runnable text and vision bundles, all locked.
void write_model_cache(const fs::path& cache) {
  (void)write_embedding_model_cache(cache);
  const std::string text = svp::models::kNomicEmbedTextV15ModelId;
  (void)write_valid_model_bundle(cache / text, text, "1.0", tiny_text_model_bytes(),
                                 std::string(kTinyTextVocabulary));
  // A bundle is found by what its manifest says, not by its folder's name.
  fs::rename(cache / svp::models::kNomicEmbedVisionV15ModelId, cache / "renamed-vision-bundle");
  std::vector<Json> manifests;
  for (const auto& entry : fs::directory_iterator(cache)) {
    if (!entry.is_directory()) continue;
    std::ifstream input(entry.path() / "model.svpmodel.json");
    manifests.push_back(Json::parse(input));
  }
  write_model_lock(cache, manifests);
}

// Two speakers, one after the other, and words in the first scene only.
void stage_transcript(VoiceStaging& staging) {
  staging.write_audio(kAnalysisRef, {{kLongSpeech, kLevelOne}, {kLongSpeech, kLevelTwo}});
  staging.diarize({word_at(0, kSecond / 2), word_at(kSecond / 2, kSecond)});
}

// The tracker's record of one tracked window over the clip.
Json tracker_processor(const svp::vision::VisualEntitySamplingOptions& sampling) {
  const std::vector<std::size_t> assembled{0};
  return {{"id", "proc_visual_entity_tracker_0001"},
          {"parameters",
           {{std::string(svp::vision::kVisualEntitySamplingKey),
             {{"sample_interval_us", sampling.sample_interval_us},
              {"window_duration_us", sampling.window_duration_us},
              {"window_overlap_us", sampling.window_overlap_us}}},
            {std::string(svp::vision::kVisualEntityWindowOwnershipKey),
             svp::vision::visual_entity_window_ownership_record(kClipEndUs, assembled)}}}};
}

// Two scenes of one shot each, one visible text, and an entity of each crop
// evidence kind: one tracked, one read from the text.
void stage_vision(const fs::path& staging, const svp::media::MediaIngestPlan& plan,
                  std::int64_t tracked_pts_us) {
  const auto frame = [&plan](const char* id, std::int64_t pts_us) {
    return Json{{"id", id},
                {"pts_us", pts_us},
                {"analysis_width", plan.canonical_raster.width},
                {"analysis_height", plan.canonical_raster.height}};
  };
  vt::write_jsonl(staging / "timeline" / "frames.jsonl",
                  {frame("frame_000001", 0), frame("frame_000002", tracked_pts_us),
                   frame("frame_000003", kSceneCutUs)});
  vt::write_jsonl(staging / "timeline" / "shots.jsonl",
                  {{{"id", "shot_000001"},
                    {"start_frame_id", "frame_000001"},
                    {"start_us", 0},
                    {"end_us", kSceneCutUs}},
                   {{"id", "shot_000002"},
                    {"start_frame_id", "frame_000003"},
                    {"start_us", kSceneCutUs},
                    {"end_us", kClipEndUs}}});
  vt::write_jsonl(staging / "timeline" / "scenes.jsonl",
                  {{{"id", "scene_000001"},
                    {"start_us", 0},
                    {"end_us", kSceneCutUs},
                    {"shot_ids", {"shot_000001"}}},
                   {{"id", "scene_000002"},
                    {"start_us", kSceneCutUs},
                    {"end_us", kClipEndUs},
                    {"shot_ids", {"shot_000002"}}}});
  vt::write_jsonl(staging / "text" / "text_regions.jsonl",
                  {{{"text_region_id", "text_region_000001"},
                    {"start_us", 0},
                    {"end_us", kSceneCutUs},
                    {"bbox_px", {8, 8, 72, 40}}}});
  vt::write_jsonl(staging / "text" / "text_observations.jsonl",
                  {{{"text_observation_id", "text_obs_000001"},
                    {"text_region_id", "text_region_000001"},
                    {"raw_text", "Total 42"},
                    {"normalized_text", "total 42"},
                    {"source_frame_ids", {"frame_000001"}}}});
  vt::write_jsonl(staging / svp::package::kSpatialRegionsEntry,
                  {{{"id", "region_000001"},
                    {"entity_id", "entity_000001"},
                    {"frame_id", "frame_000002"},
                    {"box_px", {20, 10, 120, 90}}}});
  vt::write_jsonl(
      staging / svp::package::kEntitiesEntry,
      {{{"id", "entity_000001"}},
       {{"id", "entity_000002"},
        {"evidence",
         {{"evidence_type", std::string(svp::package::kOcrTextRegionEvidenceType)},
          {"region_ids", {"text_region_000001"}}}}}});
  write_text_file(staging / svp::package::kDepthIndexRecordPath, "");
  write_text_file(staging / svp::package::kMaskIndexRecordPath, "");
}

// Commits the voice vectors as the audio transcription task does.
void commit_voice(const svp::audio::SpeakerVoiceEmbeddingRun& run, const VoiceStaging& staging,
                  engine::CommittedStageResults& results) {
  const VoicePackageContents contents = voice_package(staging, run);
  const auto& set = contents.voice_set;
  svp::vision::EmbeddingGenerationResult voice;
  voice.sets.push_back({.id = set.id,
                        .modality = set.modality,
                        .model_id = set.model_id,
                        .model_bundle_id = set.model_bundle_id,
                        .model_blake3 = set.model_blake3,
                        .model_file_blake3 = set.model_file_blake3,
                        .preprocessing_id = set.preprocessing_id,
                        .dimension = set.dimension});
  voice.embeddings = produced_embeddings(contents.voice_rows);
  engine::ProducedEmbeddingStates produced = engine::encode_produced_embeddings(voice);
  engine::StageTaskProducts products;
  products.states[kSpeakerVoiceEmbeddingsState] = engine::json_state_bytes(produced.metadata);
  products.states[kSpeakerVoiceEmbeddingVectorsState] = std::move(produced.vectors);
  results.record(std::string(engine::stage_task_id(engine::StageTaskKind::audio_transcribe)),
                 products);
}

// Stages everything and runs the join; leaves the package's files in
// `staging`, index included.
void build_complete_staging(VoiceStaging& staging, const RealMedia& media) {
  const svp::audio::test::ControlledSherpa sherpa(
      static_cast<std::int32_t>(svp::audio::kVoiceEmbeddingDimension));
  const svp::media::MediaIngestPlan plan = svp::media::build_media_ingest_plan(
      media.clip, svp::media::probe_media_with_ffprobe(media.clip, media.ffprobe));
  const svp::vision::VisualEntitySamplingOptions sampling{.sample_interval_us = 333'333,
                                                          .window_duration_us = 20'000'000,
                                                          .window_overlap_us = 1'000'000};
  const auto windows = svp::vision::make_visual_entity_sampling_plan(kClipEndUs, sampling);
  write_model_cache(staging.model_cache());
  stage_transcript(staging);
  stage_vision(staging.dir(), plan, windows.at(0).timestamps_us.at(1));
  const svp::audio::SpeakerVoiceEmbeddingRun voice = staging.embed();
  vt::write_jsonl(staging.dir() / std::string(kProcessorsJsonl),
                  {tracker_processor(sampling), voice.processor_record});
  engine::CommittedStageResults results;
  commit_voice(voice, staging, results);

  BuildPipelineOptions options;
  options.ffmpeg_path = media.ffmpeg.string();
  options.model_cache_dir = staging.model_cache();
  svp::vision::EmbeddingGenerationOptions generation;
  generation.model_cache_root = staging.model_cache();
  const svp::vision::EmbeddingGenerationResult vision_lane =
      generate_fake_embeddings(generation, staging.dir());

  const fs::path staging_dir = staging.dir();
  const BuildStageExecutionPlan stage_plan{};
  const svp::models::ThreadPlan threads{};
  const svp::vision::FrameCatalog catalog{};
  const Json plan_json = Json::object();
  Json output;
  NullSink sink;
  PackageDraft draft(staging.scratch());
  const engine::StageTaskEnvironment environment{.options = options,
                                                 .stage_plan = stage_plan,
                                                 .plan = plan,
                                                 .plan_json = plan_json,
                                                 .staging_dir = staging_dir,
                                                 .thread_plan = threads,
                                                 .planned_catalog = catalog,
                                                 .progress_sink = sink,
                                                 .results = results,
                                                 .package_draft = draft};
  BuildPipelineContext context{options, stage_plan, plan,    staging_dir, threads,
                               false,   output,     catalog, sink};
  (void)run_package_embedding_stage(context, make_package_embedding_settings(options),
                                    vision_lane, &environment);
  vt::write_test_index(staging_dir);
}

// The embedding and voice findings of the staged package after `edit`.
std::vector<svp::validation::ValidationFinding> findings_after(
    const VoiceStaging& staging, const std::function<void(const fs::path&)>& edit) {
  const fs::path edited = staging.scratch() / "edited";
  const fs::path package = staging.scratch() / "edited.svp";
  fs::remove_all(edited);
  fs::remove(package);
  fs::copy(staging.dir(), edited, fs::copy_options::recursive);
  edit(edited);
  vt::write_test_package(package, edited);
  return voice_findings_of(vt::validate_test_package(package));
}

void edit_jsonl(const fs::path& path, const std::function<void(std::vector<Json>&)>& edit) {
  std::vector<Json> records = vt::read_jsonl(path);
  edit(records);
  vt::write_jsonl(path, records);
}

void test_the_package_is_complete_and_valid(const VoiceStaging& staging) {
  const auto rows = vt::read_jsonl(staging.dir() / std::string(svp::package::kEmbeddingIndexPath));
  for (const Kind kind : kEveryKind) {
    const std::string_view name = svp::package::embedding_input_kind_name(kind);
    require(std::any_of(rows.begin(), rows.end(),
                        [&](const Json& row) { return row.at("input_kind") == name; }),
            std::string(name) + " has a row");
  }
  std::ifstream input(staging.dir() / "provenance" / "embedding_coverage.json");
  const Json coverage = Json::parse(input).at("categories");
  for (const auto& info : svp::package::embedding_coverage_categories()) {
    require(coverage.at(std::string(info.key)).at("state") == "enabled",
            std::string(info.key) + " is recorded enabled");
  }
  const auto findings = findings_after(staging, [](const fs::path&) {});
  require(findings.empty(), "the joined package has no finding:" + describe(findings));
}

// Whatever its kind, a required vector that goes missing fails its category.
void test_every_missing_kind_fails_its_category(const VoiceStaging& staging) {
  for (const Kind kind : kEveryKind) {
    const std::string name{svp::package::embedding_input_kind_name(kind)};
    const auto findings = findings_after(staging, [&](const fs::path& edited) {
      edit_jsonl(edited / std::string(svp::package::kEmbeddingIndexPath),
                 [&](std::vector<Json>& rows) {
                   std::erase_if(rows,
                                 [&](const Json& row) { return row.at("input_kind") == name; });
                 });
    });
    const std::string_view category =
        svp::package::embedding_coverage_category_info(
            svp::package::embedding_coverage_category_of(kind))
            .key;
    require(vt::has_finding(findings,
                            svp::validation::kCodeEmbeddingRequiredCoverageMissing,
                            "/" + std::string(svp::package::kEmbeddingIndexPath) + "#" +
                                std::string(category)),
            "without " + name + " rows " + std::string(category) + " coverage is missing:" +
                describe(findings));
  }
}

struct ProcessorCase {
  std::string_view id;
  // In byte order, as the record lists them.
  std::vector<std::string> model_ids;
  // The parameters the record must carry.
  std::map<std::string, std::string> parameters;
  std::vector<std::string> input_refs;
  std::string_view owner_entry;
};

Json processor_record(const std::vector<Json>& records, std::string_view id) {
  const auto found = std::find_if(records.begin(), records.end(),
                                  [id](const Json& record) { return record.at("id") == id; });
  require(found != records.end(), std::string(id) + " is recorded");
  return *found;
}

// Each record identifies its inputs, outputs and models, and one that leaves
// out a field RC2 §18.1 lists, leaves a name in it blank, names another model,
// or repeats the ID is a finding.
void test_embedding_processors_are_recorded(const VoiceStaging& staging) {
  const std::vector<ProcessorCase> cases{
      {.id = svp::package::kTranscriptChunkEmbeddingProcessorId,
       .model_ids = {svp::models::kNomicEmbedTextV15ModelId},
       .parameters = {{"preprocessing_id", "nomic_text_v1_5_search_v1"}},
       .input_refs = {std::string(svp::package::kTranscriptMetadataPath),
                      std::string(svp::package::kTranscriptWordsPath)},
       .owner_entry = svp::package::kTranscriptChunksPath},
      {.id = svp::package::kEntityPrimaryCropEmbeddingProcessorId,
       .model_ids = {svp::models::kNomicEmbedVisionV15ModelId},
       .parameters = {{"preprocessing_id", "nomic_vision_v1_5_crop_fit_v1"}},
       .input_refs = {std::string(svp::package::kEntitiesEntry),
                      std::string(svp::package::kSpatialRegionsEntry),
                      std::string(svp::package::kTextRegionsEntry),
                      std::string(svp::package::kTextObservationsEntry),
                      std::string(svp::package::kFramesEntry),
                      std::string(svp::package::kProcessorsEntry),
                      "canonical_analysis_raster_frames"},
       .owner_entry = svp::package::kEntitiesEntry},
      // Its two kinds of rows come from two models.
      {.id = svp::package::kSceneEmbeddingProcessorId,
       .model_ids = {svp::models::kNomicEmbedTextV15ModelId,
                     svp::models::kNomicEmbedVisionV15ModelId},
       .parameters = {},
       .input_refs = {std::string(svp::package::kSceneRecordsEntry),
                      std::string(svp::package::kTranscriptMetadataPath),
                      std::string(svp::package::kTranscriptWordsPath),
                      std::string(svp::package::kEmbeddingIndexPath),
                      std::string(svp::package::kEmbeddingBlocksPath)},
       .owner_entry = svp::package::kSceneRecordsEntry}};
  const fs::path processors_entry{kProcessorsJsonl};
  const std::string processors_path = "/" + processors_entry.string();
  for (const ProcessorCase& expected : cases) {
    const Json record =
        processor_record(vt::read_jsonl(staging.dir() / processors_entry), expected.id);
    require(record.at("input_refs") == Json(expected.input_refs),
            std::string(expected.id) + " names exactly what it read: " +
                record.at("input_refs").dump());
    const auto outputs = record.at("output_refs").get<std::set<std::string>>();
    require(outputs.contains(std::string(svp::package::kEmbeddingIndexPath)) &&
                outputs.contains(std::string(expected.owner_entry)),
            std::string(expected.id) + " names its vectors and the records that refer to them");
    require(record.at("model_refs") == Json(expected.model_ids),
            std::string(expected.id) + " names its models");
    for (const auto& [name, value] : expected.parameters) {
      require(record.at("parameters").at(name) == value,
              std::string(expected.id) + " names its " + name);
    }

    const auto rejected = [&](const std::string& what, const std::function<void(Json&)>& edit) {
      const auto findings = findings_after(staging, [&](const fs::path& edited) {
        edit_jsonl(edited / processors_entry, [&](std::vector<Json>& records) {
          for (Json& candidate : records) {
            if (candidate.at("id") == expected.id) edit(candidate);
          }
        });
      });
      require(findings.size() == 1 &&
                  findings.front().code == svp::validation::kCodeEmbeddingRecordInvalid &&
                  findings.front().path.starts_with(processors_path + ":"),
              std::string(expected.id) + " " + what + " is one finding:" + describe(findings));
    };
    for (const std::string field :
         {"version", "input_refs", "output_refs", "model_refs", "model_bundle_ids", "parameters",
          "runtime", "execution_provider", "task_ids"}) {
      rejected("without " + field, [&](Json& candidate) { candidate.erase(field); });
    }
    for (const std::string field : {"model_refs", "model_bundle_ids"}) {
      rejected("of another model in " + field,
               [&](Json& candidate) { candidate[field] = {"model_other"}; });
      rejected("of one more model in " + field,
               [&](Json& candidate) { candidate[field].push_back("model_other"); });
    }
    for (const std::string field :
         {"input_refs", "output_refs", "task_ids", "model_refs", "model_bundle_ids"}) {
      for (const std::string blank : {"", " "}) {
        rejected("with only a blank name in " + field,
                 [&](Json& candidate) { candidate[field] = Json::array({blank}); });
        rejected("with a blank name beside those in " + field,
                 [&](Json& candidate) { candidate[field].push_back(blank); });
      }
    }
    // IDs are unique within the package (RC2 §8). However often the ID
    // repeats and whatever the later records hold, it is one finding.
    for (const bool identified : {true, false}) {
      const auto repeated = findings_after(staging, [&](const fs::path& edited) {
        edit_jsonl(edited / processors_entry, [&](std::vector<Json>& records) {
          Json again = record;
          if (!identified) again.erase("version");
          records.insert(records.end(), 2, again);
        });
      });
      require(repeated.size() == 1 &&
                  repeated.front().code == svp::validation::kCodeEmbeddingRecordInvalid &&
                  repeated.front().path.starts_with(processors_path + ":"),
              std::string(expected.id) + " recorded again is one finding:" + describe(repeated));
    }
    // RC2 fixes no processor ID, so a package without this one is conforming.
    const auto unrecorded = findings_after(staging, [&](const fs::path& edited) {
      edit_jsonl(edited / processors_entry, [&](std::vector<Json>& records) {
        std::erase_if(records,
                      [&](const Json& candidate) { return candidate.at("id") == expected.id; });
      });
    });
    require(unrecorded.empty(),
            std::string(expected.id) + " under another ID is no finding:" + describe(unrecorded));
  }
}

}  // namespace

int main() {
  VoiceStaging staging("complete");
  const std::optional<RealMedia> media = write_real_media(staging.scratch());
  if (!media.has_value()) return 0;
  build_complete_staging(staging, *media);
  test_the_package_is_complete_and_valid(staging);
  test_every_missing_kind_fails_its_category(staging);
  test_embedding_processors_are_recorded(staging);
  std::cout << "complete package embedding tests: PASS\n";
  return 0;
}
