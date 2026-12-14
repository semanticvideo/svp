#include "package_embedding_stage.hpp"

#include "embedding_coverage_check.hpp"
#include "embedding_coverage_record.hpp"
#include "embedding_join_measure.hpp"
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
namespace {

// Everything the join stages: a retry or a failure must leave none of it.
void remove_join_outputs(const std::filesystem::path& staging_dir) {
  std::error_code ignored;
  for (const std::string_view path :
       {svp::package::kEmbeddingSetsPath, svp::package::kEmbeddingIndexPath,
        svp::package::kEmbeddingBlocksPath, kEmbeddingCoverageRecordPath}) {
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
    if (kind.has_value() && embedding_coverage_category_of(*kind) == category) {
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
        std::find(covered.begin(), covered.end(), embedding_coverage_category_of(*kind)) ==
            covered.end()) {
      throw std::runtime_error("an embedding producer returned a '" + embedding.input_kind +
                               "' vector for " + embedding.source_id +
                               ", which is not a category it covers");
    }
  }
}

}  // namespace

PackageEmbeddingSettings make_package_embedding_settings(const BuildPipelineOptions& options) {
  return PackageEmbeddingSettings{.capability_switches = options.capability_switches};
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

    require_covered_kinds(vision_lane, kVisionLaneEmbeddingCategories);
    for (const EmbeddingCoverageCategory category : kVisionLaneEmbeddingCategories) {
      const std::vector<std::string> required = required_embedding_sources(category, staging_dir);
      const std::vector<std::string> produced = produced_sources(vision_lane, category);
      if (const std::optional<EmbeddingCoverageGap> gap =
              find_embedding_coverage_gap(category, required, produced)) {
        throw EmbeddingCoverageError(*gap, vision_lane.blocker);
      }
      measure.mark("producer", embedding_coverage_category_name(category), produced.size());
    }

    const svp::package::EmbeddingCommitSummary committed =
        svp::package::commit_package_embeddings(staging_dir, vision_lane);
    result.embedding_count = committed.embedding_count;
    result.set_count = committed.set_count;
    measure.mark("writer", {}, committed.embedding_count);

    result.coverage_record = make_embedding_coverage_record(kVisionLaneEmbeddingCategories,
                                                            settings.capability_switches);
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
          {"coverage_record", result.coverage_record}};
}

}  // namespace svp::builder
