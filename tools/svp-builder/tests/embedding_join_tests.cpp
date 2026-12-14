// The package embedding join's policy: which categories a capability switch
// controls, what the coverage record says, when a producer's vectors cover
// their required sources, and that a failed join leaves nothing behind.

#include "embedding_coverage_category.hpp"
#include "embedding_coverage_check.hpp"
#include "embedding_coverage_record.hpp"
#include "embedding_required_sources.hpp"
#include "engine/produced_embeddings_codec.hpp"
#include "package_embedding_stage.hpp"

#include "svp/package/embedding_block_writer.hpp"
#include "svp/package/embedding_input_kind.hpp"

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
using svp::package::EmbeddingInputKind;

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

struct NullSink : BuildProgressSink {
  void emit(const ProgressEvent&) override {}
};

// No input kind is in two categories, and each category lists only kinds
// that map back to it (embedding_coverage_category_of is an exhaustive switch
// over the registered kinds).
void test_categories_partition_input_kinds() {
  std::set<EmbeddingInputKind> seen;
  for (const EmbeddingCoverageCategory category : embedding_coverage_categories()) {
    require(!embedding_coverage_input_kinds(category).empty(),
            std::string(embedding_coverage_category_name(category)) + " has input kinds");
    for (const EmbeddingInputKind kind : embedding_coverage_input_kinds(category)) {
      require(seen.insert(kind).second, "an input kind is in two categories");
      require(embedding_coverage_category_of(kind) == category, "kind maps back to category");
    }
  }
}

// Turning one switch off disables exactly the categories it names; a
// category without a switch is always enabled.
void test_switches_control_their_categories() {
  for (const CapabilitySwitchField& field : capability_switch_fields()) {
    CapabilitySwitches switches;
    switches.*field.member = false;
    bool controls_any = false;
    for (const EmbeddingCoverageCategory category : embedding_coverage_categories()) {
      const std::optional<CapabilitySwitchField> owner = embedding_coverage_switch(category);
      const bool controlled = owner.has_value() && owner->member == field.member;
      controls_any = controls_any || controlled;
      require(embedding_coverage_category_enabled(category, switches) == !controlled,
              std::string(field.name) + " decides exactly its own categories");
    }
    require(controls_any, std::string(field.name) + " controls a coverage category");
  }
}

void test_coverage_record_states() {
  const std::span<const EmbeddingCoverageCategory> all = embedding_coverage_categories();
  CapabilitySwitches off;
  for (const CapabilitySwitchField& field : capability_switch_fields()) off.*field.member = false;
  for (const CapabilitySwitches& switches : {CapabilitySwitches{}, off}) {
    const nlohmann::json record = make_embedding_coverage_record(all, switches);
    require(record.at("schema_version") == kEmbeddingCoverageSchemaVersion, "schema version");
    require(record.at("categories").size() == all.size(), "one entry per listed category");
    for (const EmbeddingCoverageCategory category : all) {
      const nlohmann::json& entry =
          record.at("categories").at(std::string(embedding_coverage_category_name(category)));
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
  write_lines(staging / "timeline" / "shots.jsonl", {{{"id", "shot_1"}}});
  for (const std::string_view path :
       {svp::package::kEmbeddingSetsPath, svp::package::kEmbeddingIndexPath,
        svp::package::kEmbeddingBlocksPath, kEmbeddingCoverageRecordPath}) {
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
        svp::package::kEmbeddingBlocksPath, kEmbeddingCoverageRecordPath}) {
    require(!fs::exists(staging / std::string(path)),
            std::string(path) + " is removed after a failed join");
  }
  fs::remove_all(staging);
}

// With no required sources the join succeeds without vectors and records
// every category it covers as enabled.
void test_zero_input_join_is_covered() {
  const fs::path staging = make_staging();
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
  require(record.at("categories") ==
              nlohmann::json{{"visible_text", {{"state", "enabled"}}},
                             {"shot_keyframe", {{"state", "enabled"}}}},
          "the vision lane's categories are always enabled");
  fs::remove_all(staging);
}

}  // namespace

int main() {
  test_categories_partition_input_kinds();
  test_switches_control_their_categories();
  test_coverage_record_states();
  test_coverage_gaps();
  test_required_sources();
  test_produced_embeddings_round_trip();
  test_failed_join_leaves_nothing();
  test_zero_input_join_is_covered();
  return 0;
}
