#include "package_embedding_stage.hpp"

#include "embedding_coverage_check.hpp"
#include "embedding_coverage_record.hpp"
#include "embedding_join_measure.hpp"
#include "embedding_model_hashes.hpp"
#include "embedding_required_sources.hpp"

#include "svp/package/embedding_block_writer.hpp"
#include "svp/package/embedding_input_kind.hpp"
#include "svp/package/vision_lane_stages.hpp"

#include <algorithm>
#include <exception>
#include <optional>
#include <stdexcept>
#include <string>
#include <system_error>
#include <vector>

namespace svp::builder {

using svp::package::EmbeddingCoverageCategory;
namespace {

// Everything the join stages: a retry or a failure must leave none of it.
void remove_join_outputs(const std::filesystem::path& staging_dir) {
  std::error_code ignored;
  for (const std::string_view path :
       {svp::package::kEmbeddingSetsPath, svp::package::kEmbeddingIndexPath,
        svp::package::kEmbeddingBlocksPath, kModelHashesPath, kEmbeddingCoverageRecordPath}) {
    std::filesystem::remove(staging_dir / std::string(path), ignored);
  }
}

// The source IDs of `produced`'s rows that cover `category`, in produced order.
std::vector<std::string> produced_sources(
    const svp::vision::EmbeddingGenerationResult& produced,
    EmbeddingCoverageCategory category) {
  std::vector<std::string> sources;
  for (const svp::vision::ProducedEmbedding& embedding : produced.embeddings) {
    const std::optional<svp::package::EmbeddingInputKind> kind =
        svp::package::parse_embedding_input_kind(embedding.input_kind);
    if (kind.has_value() && svp::package::embedding_coverage_category_of(*kind) == category) {
      sources.push_back(embedding.source_id);
    }
  }
  return sources;
}

// Throws std::runtime_error for a row whose kind belongs to none of the
// `covered` categories: the join would commit a vector nothing checked.
void require_covered_kinds(const svp::vision::EmbeddingGenerationResult& produced,
                           std::span<const EmbeddingCoverageCategory> covered) {
  for (const svp::vision::ProducedEmbedding& embedding : produced.embeddings) {
    const std::optional<svp::package::EmbeddingInputKind> kind =
        svp::package::parse_embedding_input_kind(embedding.input_kind);
    if (!kind.has_value() ||
        std::find(covered.begin(), covered.end(), svp::package::embedding_coverage_category_of(*kind)) ==
            covered.end()) {
      throw std::runtime_error("an embedding producer returned a '" + embedding.input_kind +
                               "' vector for " + embedding.source_id +
                               ", which is not a category it covers");
    }
  }
}

// The categories this version builds (the shared table's active ones).
// Throws std::logic_error for one no producer covers: its coverage would
// never be checked.
std::vector<EmbeddingCoverageCategory> built_categories() {
  std::vector<EmbeddingCoverageCategory> built;
  for (const svp::package::EmbeddingCoverageCategoryInfo& info :
       svp::package::embedding_coverage_categories()) {
    if (!info.active) continue;
    if (std::find(kVisionLaneEmbeddingCategories.begin(), kVisionLaneEmbeddingCategories.end(),
                  info.category) == kVisionLaneEmbeddingCategories.end()) {
      throw std::logic_error("embedding coverage category " + std::string(info.key) +
                             " is built but no producer covers it");
    }
    built.push_back(info.category);
  }
  return built;
}

}  // namespace

PackageEmbeddingSettings make_package_embedding_settings(const BuildPipelineOptions& options) {
  return PackageEmbeddingSettings{.capability_switches = options.capability_switches,
                                  .model_cache_dir = options.model_cache_dir};
}

PackageEmbeddingStageResult run_package_embedding_stage(
    BuildPipelineContext& context, const PackageEmbeddingSettings& settings,
    const svp::vision::EmbeddingGenerationResult& vision_lane) {
  const std::filesystem::path& staging_dir = context.staging_dir;
  emit_stage_started(context, ProgressStageId::embeddings);
  EmbeddingJoinMeasure measure;
  PackageEmbeddingStageResult result;
  try {
    remove_join_outputs(staging_dir);
    const std::vector<EmbeddingCoverageCategory> built = built_categories();

    require_covered_kinds(vision_lane, kVisionLaneEmbeddingCategories);
    for (const EmbeddingCoverageCategory category : kVisionLaneEmbeddingCategories) {
      const std::vector<std::string> required = required_embedding_sources(category, staging_dir);
      const std::vector<std::string> produced = produced_sources(vision_lane, category);
      if (const std::optional<EmbeddingCoverageGap> gap =
              find_embedding_coverage_gap(category, required, produced)) {
        throw EmbeddingCoverageError(*gap, vision_lane.blocker);
      }
      measure.mark("producer", svp::package::embedding_coverage_category_info(category).key,
                   produced.size());
    }

    const svp::package::EmbeddingCommitSummary committed =
        svp::package::commit_package_embeddings(staging_dir, vision_lane);
    result.embedding_count = committed.embedding_count;
    result.set_count = committed.set_count;
    measure.mark("writer", {}, committed.embedding_count);

    const std::vector<nlohmann::json> model_hashes =
        embedding_model_hash_records(vision_lane.sets, settings.model_cache_dir);
    write_model_hash_records(staging_dir, model_hashes);
    result.model_hash_count = model_hashes.size();
    measure.mark("model_hashes", {}, model_hashes.size());

    result.coverage_record =
        make_embedding_coverage_record(built, settings.capability_switches);
    write_embedding_coverage_record(staging_dir, result.coverage_record);
    measure.mark("coverage_record", {}, 0);
  } catch (const std::exception& error) {
    remove_join_outputs(staging_dir);
    emit_stage_failed(context, ProgressStageId::embeddings, error.what());
    throw;
  }
  emit_stage_completed(context, ProgressStageId::embeddings);
  return result;
}

nlohmann::json package_embedding_stage_result_to_json(const PackageEmbeddingStageResult& result) {
  return {{"embedding_count", result.embedding_count},
          {"set_count", result.set_count},
          {"model_hash_count", result.model_hash_count},
          {"coverage_record", result.coverage_record}};
}

}  // namespace svp::builder
