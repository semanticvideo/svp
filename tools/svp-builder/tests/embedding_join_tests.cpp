// The package embedding join's policy: which categories a capability switch
// controls, what the coverage record says, when a producer's vectors cover
// their required sources, and that a failed join leaves nothing behind.

#include "embedding_coverage_check.hpp"
#include "embedding_coverage_record.hpp"
#include "embedding_coverage_switches.hpp"
#include "embedding_model_hashes.hpp"
#include "embedding_required_sources.hpp"
#include "engine/embedding_build_identity.hpp"
#include "engine/produced_embeddings_codec.hpp"
#include "face_model_hashes.hpp"
#include "fake_embedding_generator.hpp"
#include "model_cache_test_fixture.hpp"
#include "package_embedding_stage.hpp"
#include "processor_provenance.hpp"
#include "staging_entry_snapshot.hpp"

#include "svp/models/reference_model_set.hpp"
#include "svp/package/embedding_block_writer.hpp"
#include "svp/package/embedding_coverage_category.hpp"
#include "svp/package/embedding_input_kind.hpp"
#include "svp/package/entity_primary_crop_policy.hpp"
#include "svp/package/scene_transcript_window_policy.hpp"
#include "svp/package/transcript_chunk_policy.hpp"
#include "svp/package/vision_lane_stages.hpp"
#include "svp/validation/runtime_resources.hpp"
#include "svp/vision/face_capture/face_record_names.hpp"
#include "svp/vision/scene_visual_embedding.hpp"

#include <array>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <set>
#include <string>
#include <unistd.h>
#include <vector>

namespace {
namespace fs = std::filesystem;
using namespace svp::builder;
namespace test = svp::builder::test;
using svp::package::EmbeddingCoverageCategory;
using svp::package::EmbeddingInputKind;

std::span<const svp::package::EmbeddingCoverageCategoryInfo> categories() {
  return svp::package::embedding_coverage_categories();
}

std::string_view category_key(EmbeddingCoverageCategory category) {
  return svp::package::embedding_coverage_category_info(category).key;
}

void require(bool condition, const std::string& what) {
  if (!condition) {
    std::cerr << "FAILED: " << what << '\n';
    std::abort();
  }
}

fs::path make_staging() {
  auto pattern = (fs::temp_directory_path() / "embedding-join-XXXXXX").string();
  require(::mkdtemp(pattern.data()) != nullptr, "temporary staging directory");
  return fs::path(pattern);
}

void write_lines(const fs::path& path, const std::vector<nlohmann::json>& records) {
  fs::create_directories(path.parent_path());
  std::ofstream file(path);
  for (const nlohmann::json& record : records) file << record.dump() << '\n';
}

// A completed transcript without words (RC2 §16.2.5 item 7): zero
// transcript chunks are required.
void write_completed_empty_transcript(const fs::path& staging) {
  write_lines(staging / "transcript" / "transcript.json", {{{"asr_status", "ran"}}});
  write_lines(staging / "transcript" / "words.jsonl", {});
}

struct NullSink : BuildProgressSink {
  void emit(const ProgressEvent&) override {}
};

// Every category's omission switch is a builder capability switch with the
// same option and name, and turning one off disables exactly the categories it
// names. Face capture is the one switch that names none.
void test_switches_control_their_categories() {
  for (const svp::package::EmbeddingCoverageCategoryInfo& info : categories()) {
    const std::optional<CapabilitySwitchField> field = embedding_coverage_switch(info.category);
    require(field.has_value() == info.omission_switch.has_value(),
            std::string(info.key) + ": the switch resolves");
    if (field) {
      require(field->flag == info.omission_switch->flag &&
                  field->name == info.omission_switch->name,
              std::string(info.key) + ": the builder names the table's switch");
    }
  }
  for (const CapabilitySwitchField& field : capability_switch_fields()) {
    CapabilitySwitches switches;
    switches.*field.member = false;
    bool controls_any = false;
    for (const svp::package::EmbeddingCoverageCategoryInfo& info : categories()) {
      const std::optional<CapabilitySwitchField> owner = embedding_coverage_switch(info.category);
      const bool controlled = owner.has_value() && owner->member == field.member;
      controls_any = controls_any || controlled;
      require(embedding_coverage_category_enabled(info.category, switches) == !controlled,
              std::string(field.name) + " decides exactly its own categories");
    }
    require(controls_any == (field.member != &CapabilitySwitches::face_capture),
            std::string(field.name) + " controls a coverage category");
  }
}

void test_coverage_record_states() {
  std::vector<EmbeddingCoverageCategory> all;
  for (const svp::package::EmbeddingCoverageCategoryInfo& info : categories()) {
    all.push_back(info.category);
  }
  CapabilitySwitches off;
  for (const CapabilitySwitchField& field : capability_switch_fields()) off.*field.member = false;
  for (const CapabilitySwitches& switches : {CapabilitySwitches{}, off}) {
    const nlohmann::json record = make_embedding_coverage_record(all, switches);
    require(record.at("schema_version") == kEmbeddingCoverageSchemaVersion, "schema version");
    require(record.at("categories").size() == all.size(), "one entry per listed category");
    for (const EmbeddingCoverageCategory category : all) {
      const nlohmann::json& entry =
          record.at("categories").at(std::string(category_key(category)));
      const std::optional<CapabilitySwitchField> owner = embedding_coverage_switch(category);
      if (embedding_coverage_category_enabled(category, switches)) {
        require(entry == nlohmann::json{{"state", "enabled"}}, "enabled carries no switch");
      } else {
        require(entry.at("state") == "omitted_by_request" &&
                    entry.at("switch") == std::string(owner->flag),
                "an omission names the switch that requested it");
      }
    }
  }
  // Categories left out of the list are absent, never omitted by request.
  const std::array listed{EmbeddingCoverageCategory::visible_text};
  const nlohmann::json partial = make_embedding_coverage_record(listed, off);
  require(partial.at("categories").size() == 1, "unlisted categories are absent");
}

void test_coverage_gaps() {
  using Strings = std::vector<std::string>;
  const auto gap = [](const Strings& required, const Strings& produced) {
    return find_embedding_coverage_gap(EmbeddingCoverageCategory::shot_keyframe, required,
                                       produced);
  };
  require(!gap({}, {}).has_value(), "no inputs and no vectors is covered");
  require(!gap({"a", "b"}, {"b", "a"}).has_value(), "order does not matter");
  const auto missing = gap({"a", "b", "c"}, {"b"});
  require(missing && missing->required_count == 3 && missing->missing_count == 2 &&
              missing->first_missing == "a" && missing->unexpected_count == 0,
          "missing vectors are counted in source order");
  const auto all_missing = gap({"a"}, {});
  require(all_missing && all_missing->missing_count == 1, "no vectors for a source is a gap");
  const auto duplicate = gap({"a"}, {"a", "a"});
  require(duplicate && duplicate->missing_count == 0 && duplicate->unexpected_count == 1 &&
              duplicate->first_unexpected == "a",
          "a second vector for one source is unexpected");
  const auto stray = gap({}, {"z"});
  require(stray && stray->unexpected_count == 1, "a vector without a source is unexpected");
}

void test_required_sources() {
  const fs::path staging = make_staging();
  require(required_embedding_sources(EmbeddingCoverageCategory::visible_text, staging).empty() &&
              required_embedding_sources(EmbeddingCoverageCategory::shot_keyframe, staging)
                  .empty(),
          "absent source files require nothing");
  write_lines(staging / "text" / "text_observations.jsonl",
              {{{"text_observation_id", "obs_1"}, {"normalized_text", "a"}},
               {{"text_observation_id", "obs_2"}, {"normalized_text", ""}, {"raw_text", "b"}},
               {{"text_observation_id", "obs_3"}, {"normalized_text", ""}}});
  write_lines(staging / "timeline" / "shots.jsonl", {{{"id", "shot_1"}}, {{"id", "shot_2"}}});
  require(required_embedding_sources(EmbeddingCoverageCategory::visible_text, staging) ==
              std::vector<std::string>{"obs_1", "obs_2"},
          "only observations with text need a vector");
  require(required_embedding_sources(EmbeddingCoverageCategory::shot_keyframe, staging) ==
              std::vector<std::string>{"shot_1", "shot_2"},
          "every shot needs a keyframe vector");
  write_lines(staging / "timeline" / "shots.jsonl", {{{"start_us", 0}}});
  bool threw = false;
  try {
    (void)required_embedding_sources(EmbeddingCoverageCategory::shot_keyframe, staging);
  } catch (const EmbeddingSourceRecordError&) {
    threw = true;
  }
  require(threw, "a source record without an ID fails");
  fs::remove_all(staging);
}

void test_produced_embeddings_round_trip() {
  svp::vision::EmbeddingGenerationResult produced;
  produced.blocker = "reason";
  produced.sets.push_back({.id = "set_1", .modality = "text", .dimension = 3});
  produced.embeddings.push_back({.source_id = "obs_1", .set_id = "set_1",
                                 .input_kind = "text_observation", .input_ref = "tr_1",
                                 .source_order = 4, .start_us = 10, .end_us = 20,
                                 .vector = {1.0F, -2.5F, 3.25F}});
  produced.embeddings.push_back({.source_id = "shot_1", .set_id = "set_1",
                                 .input_kind = "shot_keyframe", .input_ref = "shot_1",
                                 .sample_time_us = 7, .source_frame_ref = "frame_1",
                                 .vector = {0.0F, 0.5F, -1.0F}});
  const engine::ProducedEmbeddingStates states = engine::encode_produced_embeddings(produced);
  require(states.vectors.size() == 6 * sizeof(float), "vectors are packed float32");
  const svp::vision::EmbeddingGenerationResult decoded =
      engine::decode_produced_embeddings(states.metadata, states.vectors);
  require(decoded.blocker == produced.blocker && decoded.sets == produced.sets &&
              decoded.embeddings == produced.embeddings,
          "produced embeddings survive the task state round trip");
  for (const std::size_t size : {states.vectors.size() - 1, states.vectors.size() + 4}) {
    std::vector<std::byte> wrong(size);
    bool threw = false;
    try {
      (void)engine::decode_produced_embeddings(states.metadata, wrong);
    } catch (const std::runtime_error&) {
      threw = true;
    }
    require(threw, "vector bytes that do not match the rows are refused");
  }
}

// A required source without a vector fails the join and leaves no embedding
// file or coverage record, including ones an earlier attempt staged.
void test_failed_join_leaves_nothing() {
  const fs::path staging = make_staging();
  write_completed_empty_transcript(staging);
  write_lines(staging / "timeline" / "shots.jsonl", {{{"id", "shot_1"}}});
  for (const std::string_view path :
       {svp::package::kEmbeddingSetsPath, svp::package::kEmbeddingIndexPath,
        svp::package::kEmbeddingBlocksPath, kModelHashesPath, kEmbeddingCoverageRecordPath}) {
    fs::create_directories((staging / std::string(path)).parent_path());
    std::ofstream(staging / std::string(path)) << "stale";
  }
  BuildPipelineOptions options;
  nlohmann::json output;
  NullSink sink;
  BuildPipelineContext context{options, {}, {}, staging, {}, false, output, {}, sink};
  svp::vision::EmbeddingGenerationResult produced;
  produced.blocker = "no runtime";
  bool threw = false;
  try {
    (void)run_package_embedding_stage(context, make_package_embedding_settings(options),
                                      produced);
  } catch (const EmbeddingCoverageError& error) {
    threw = error.gap().category == EmbeddingCoverageCategory::shot_keyframe &&
            error.gap().missing_count == 1 && error.producer_blocker() == "no runtime";
  }
  require(threw, "a shot without a keyframe vector fails the join");
  for (const std::string_view path :
       {svp::package::kEmbeddingSetsPath, svp::package::kEmbeddingIndexPath,
        svp::package::kEmbeddingBlocksPath, kModelHashesPath, kEmbeddingCoverageRecordPath}) {
    require(!fs::exists(staging / std::string(path)),
            std::string(path) + " is removed after a failed join");
  }
  fs::remove_all(staging);
}

// With no required sources the join succeeds without vectors and records
// every category it covers as enabled.
void test_zero_input_join_is_covered() {
  const fs::path staging = make_staging();
  write_completed_empty_transcript(staging);
  BuildPipelineOptions options;
  for (const CapabilitySwitchField& field : capability_switch_fields()) {
    options.capability_switches.*field.member = false;
  }
  nlohmann::json output;
  NullSink sink;
  BuildPipelineContext context{options, {}, {}, staging, {}, false, output, {}, sink};
  const PackageEmbeddingStageResult result = run_package_embedding_stage(
      context, make_package_embedding_settings(options), svp::vision::EmbeddingGenerationResult{});
  require(result.embedding_count == 0, "no vectors are committed");
  std::ifstream file(staging / std::string(kEmbeddingCoverageRecordPath));
  const nlohmann::json record = nlohmann::json::parse(file);
  require(record == result.coverage_record, "the staged record is the result's record");
  std::vector<EmbeddingCoverageCategory> built;
  for (const svp::package::EmbeddingCoverageCategoryInfo& info : categories()) {
    if (info.active) built.push_back(info.category);
  }
  require(!built.empty() &&
              record == make_embedding_coverage_record(built, options.capability_switches),
          "the record lists exactly the categories this version builds");
  fs::remove_all(staging);
}

// Staging with a completed transcript without words, one text observation
// over a text region and two shots whose first frames have analysis
// dimensions.
void write_embedding_sources(const fs::path& staging) {
  write_completed_empty_transcript(staging);
  write_lines(staging / "text" / "text_regions.jsonl",
              {{{"text_region_id", "text_region_000001"}, {"start_us", 1000}, {"end_us", 5000}}});
  write_lines(staging / "text" / "text_observations.jsonl",
              {{{"text_observation_id", "text_obs_000001"},
                {"text_region_id", "text_region_000001"},
                {"normalized_text", "a"}}});
  write_lines(staging / "timeline" / "frames.jsonl",
              {{{"id", "frame_000001"}, {"pts_us", 0}, {"analysis_width", 64},
                {"analysis_height", 36}},
               {{"id", "frame_000002"}, {"pts_us", 40000}, {"analysis_width", 64},
                {"analysis_height", 36}}});
  write_lines(staging / "timeline" / "shots.jsonl",
              {{{"id", "shot_000001"}, {"start_frame_id", "frame_000001"}},
               {{"id", "shot_000002"}, {"start_frame_id", "frame_000002"}}});
}

std::vector<nlohmann::json> read_lines(const fs::path& path) {
  std::vector<nlohmann::json> records;
  std::ifstream file(path);
  std::string line;
  while (std::getline(file, line)) {
    if (!line.empty()) records.push_back(nlohmann::json::parse(line));
  }
  return records;
}

// Every committed embedding set has the model hash record of its bundle,
// with equal model fields, and a set that is not its locked bundle fails the
// join.
void test_model_hash_records_match_committed_sets() {
  const fs::path staging = make_staging();
  write_embedding_sources(staging);
  const fs::path cache = test::write_embedding_model_cache(staging.parent_path() /
                                                           (staging.filename().string() + "-models"));
  BuildPipelineOptions options;
  options.model_cache_dir = cache;
  nlohmann::json output;
  NullSink sink;
  BuildPipelineContext context{options, {}, {}, staging, {}, false, output, {}, sink};
  svp::vision::EmbeddingGenerationOptions generation;
  generation.model_cache_root = cache;
  const svp::vision::EmbeddingGenerationResult produced =
      test::generate_fake_embeddings(generation, staging);

  const PackageEmbeddingStageResult result =
      run_package_embedding_stage(context, make_package_embedding_settings(options), produced);
  std::ifstream sets_file(staging / std::string(svp::package::kEmbeddingSetsPath));
  const nlohmann::json sets = nlohmann::json::parse(sets_file).at("sets");
  const std::vector<nlohmann::json> records =
      read_lines(staging / std::string(kModelHashesPath));
  require(sets.size() == produced.sets.size() && sets.size() > 1, "both lanes committed a set");
  require(records.size() == result.model_hash_count && records.size() == sets.size(),
          "one record per committed bundle");
  for (const nlohmann::json& set : sets) {
    std::size_t matches = 0;
    for (const nlohmann::json& record : records) {
      if (record.at("model_bundle_id") == set.at("model_bundle_id")) {
        ++matches;
        require(record.at("id") == set.at("model_id") &&
                    record.at("bundle_blake3") == set.at("model_blake3") &&
                    record.at("blake3") == set.at("model_file_blake3"),
                "the record's model fields equal the set's");
      }
    }
    require(matches == 1, "each committed set has exactly one model hash record");
  }

  // A package whose faces were captured also names the models that ran for
  // them, after the embedding models. Any two locked bundles stand in here.
  write_lines(staging / std::string(kProcessorsJsonl),
              {{{"id", svp::vision::face_capture::kFaceCaptureProcessorId},
                {"models",
                 {{"detector", {{"model_bundle_id", sets.at(1).at("model_bundle_id")}}},
                  {"matcher", {{"model_bundle_id", sets.at(0).at("model_bundle_id")}}}}}}});
  const std::vector<nlohmann::json> face_records = face_model_hash_records(staging, cache);
  require(face_records.size() == 2 && face_records.at(0) == records.at(1) &&
              face_records.at(1) == records.at(0),
          "the face models' records come from the lock, the detector's first");
  write_lines(staging / std::string(kProcessorsJsonl), {});

  svp::vision::EmbeddingGenerationResult wrong = produced;
  wrong.sets.front().model_blake3 = wrong.sets.back().model_blake3;
  bool threw = false;
  try {
    (void)run_package_embedding_stage(context, make_package_embedding_settings(options), wrong);
  } catch (const EmbeddingModelHashError&) {
    threw = true;
  }
  require(threw, "a set that is not its locked bundle fails the join");
  require(!fs::exists(staging / std::string(kModelHashesPath)) &&
              !fs::exists(staging / std::string(svp::package::kEmbeddingSetsPath)),
          "the failed join leaves no model hashes or embeddings");
  fs::remove_all(staging);
  fs::remove_all(cache);
}

// A journal is refused once any embedding is made another way: the build
// identity names every preprocessing contract of the reference model set and
// every rule that chooses what is embedded.
void test_build_identity_names_every_embedding_policy() {
  const fs::path cache = make_staging();
  const nlohmann::json policies =
      engine::describe_embedding_build_identity(cache).at("policies");
  std::set<std::string> named;
  for (const auto& [policy, id] : policies.items()) {
    require(!id.get<std::string>().empty(), policy + " names its version");
    named.insert(id.get<std::string>());
  }
  const svp::models::ReferenceModelSet models =
      svp::models::load_reference_model_set(svp::validation::reference_model_set_path(
          svp::validation::resolve_default_runtime_resource_paths()));
  std::size_t contracts = 0;
  for (const svp::models::ReferenceModel& model : models.models) {
    for (const svp::models::EmbeddingContract& contract : model.embedding_contracts) {
      ++contracts;
      require(named.contains(contract.preprocessing_id),
              "the build identity names " + contract.preprocessing_id);
    }
  }
  require(contracts > 0, "the reference model set holds embedding contracts");
  using CropEvidence = svp::package::EntityCropEvidenceKind;
  for (const std::string_view id :
       {std::string_view(svp::package::kTranscriptChunkPolicyId),
        std::string_view(svp::package::kSceneTranscriptWindowPolicyId),
        std::string_view(svp::vision::kSceneVisualAggregationPolicyId),
        std::string_view(svp::package::kEntityPrimaryCropSelectionPolicyId),
        std::string_view(
            svp::package::entity_crop_sampling_policy_id(CropEvidence::spatial_region)),
        std::string_view(svp::package::entity_crop_sampling_policy_id(CropEvidence::text_region))}) {
    require(named.contains(std::string(id)), "the build identity names " + std::string(id));
  }
  fs::remove_all(cache);
}

// The default, real producer with no embedding models in the cache produces
// no vectors, and the join fails with the coverage gap.
void test_real_producer_without_models_fails_at_join() {
  const fs::path staging = make_staging();
  write_embedding_sources(staging);
  const fs::path cache = test::write_valid_model_cache(staging.parent_path() /
                                                       (staging.filename().string() + "-models"));
  svp::package::VisionLaneSettings settings;
  settings.staging_dir = staging;
  settings.model_runtime_available = true;
  settings.model_cache_root = cache;
  const svp::package::VisionTextEmbeddingStageResult stage =
      svp::package::run_vision_text_embedding_stage(settings, {});
  require(stage.produced.embeddings.empty() && !stage.produced.blocker.empty(),
          "without model bundles the real producer infers nothing and says why");

  BuildPipelineOptions options;
  options.model_cache_dir = cache;
  nlohmann::json output;
  NullSink sink;
  BuildPipelineContext context{options, {}, {}, staging, {}, false, output, {}, sink};
  std::optional<EmbeddingCoverageGap> gap;
  std::string blocker;
  try {
    (void)run_package_embedding_stage(context, make_package_embedding_settings(options),
                                      stage.produced);
  } catch (const EmbeddingCoverageError& error) {
    gap = error.gap();
    blocker = error.producer_blocker();
  }
  require(gap.has_value() && gap->required_count > 0 &&
              gap->missing_count == gap->required_count && gap->unexpected_count == 0,
          "the join fails with every required source missing");
  require(blocker == stage.produced.blocker, "the failure carries the producer's reason");
  fs::remove_all(staging);
  fs::remove_all(cache);
}

std::string file_bytes(const fs::path& path) {
  std::ifstream input(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
}

// Restoring a snapshot replaces only the files that changed, and each whole:
// in a directory that takes no new file nothing is replaced, so an untouched
// file is still restored while a changed one is reported and left intact.
void test_snapshot_restore_replaces_only_changed_files() {
  const fs::path staging = make_staging();
  std::ofstream(staging / "untouched") << "kept\n";
  std::ofstream(staging / "changed") << "before\n";
  StagingEntrySnapshot snapshot(staging);
  snapshot.add("untouched");
  snapshot.add("changed");
  snapshot.add("started");
  std::ofstream(staging / "changed") << "after\n";
  std::ofstream(staging / "started") << "new\n";

  const fs::perms writable = fs::status(staging).permissions();
  fs::permissions(staging, fs::perms::owner_read | fs::perms::owner_exec);
  const std::string failed = snapshot.restore();
  fs::permissions(staging, writable);
  require(failed == "changed, started", "only the entries that had to change are reported");
  require(file_bytes(staging / "changed") == "after\n" &&
              file_bytes(staging / "untouched") == "kept\n",
          "a file that cannot be replaced is left whole");

  require(snapshot.restore().empty(), "every entry is restored");
  require(file_bytes(staging / "changed") == "before\n" && !fs::exists(staging / "started") &&
              std::distance(fs::directory_iterator(staging), fs::directory_iterator()) == 2,
          "the changed file is back, the started one is gone and no temporary is left");
  fs::remove_all(staging);
}

// An entry whose bytes cannot be read, here a directory, which opens like a
// file and then reads nothing, fails the snapshot instead of being recorded
// as empty.
void test_snapshot_refuses_unreadable_entry() {
  const fs::path staging = make_staging();
  fs::create_directories(staging / "entry");
  StagingEntrySnapshot snapshot(staging);
  bool threw = false;
  try {
    snapshot.add("entry");
  } catch (const std::runtime_error&) {
    threw = true;
  }
  require(threw, "an entry that cannot be read fails the snapshot");
  fs::remove_all(staging);
}

}  // namespace

int main() {
  test_switches_control_their_categories();
  test_coverage_record_states();
  test_coverage_gaps();
  test_required_sources();
  test_produced_embeddings_round_trip();
  test_failed_join_leaves_nothing();
  test_zero_input_join_is_covered();
  test_model_hash_records_match_committed_sets();
  test_build_identity_names_every_embedding_policy();
  test_real_producer_without_models_fails_at_join();
  test_snapshot_restore_replaces_only_changed_files();
  test_snapshot_refuses_unreadable_entry();
  return 0;
}
