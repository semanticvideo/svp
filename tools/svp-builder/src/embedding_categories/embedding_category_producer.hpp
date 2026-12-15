#pragma once

// One producer unit of the package embedding join (package_embedding_stage.hpp):
// the coverage categories its vectors cover, the sources they require, how
// they are produced, and how their owning references are applied. Each unit
// lives in its own file in this directory and is registered once in the fixed
// list of embedding_category_producers.cpp. Every category of one unit shares
// one capability switch.

#include "build_pipeline_internal.hpp"
#include "embedding_categories/embedding_unit_processor.hpp"
#include "package_embedding_stage.hpp"

#include "svp/package/embedding_coverage_category.hpp"
#include "svp/vision/embedding_generation.hpp"

#include <filesystem>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace svp::builder {

namespace engine {
struct StageTaskEnvironment;
}  // namespace engine

class EmbeddingJoinShared;

// The model a unit infers with in the join. Units with different ones run at
// once; units with the same one run one after another (embedding_unit_runs
// .hpp).
enum class EmbeddingUnitInference {
  // Commits vectors an earlier task inferred.
  none,
  text,
  vision,
};

// What a producer reads in the join.
struct EmbeddingJoinInputs {
  BuildPipelineContext& context;
  const PackageEmbeddingSettings& settings;
  // The vectors the vision lane inferred upstream (visible text and shot
  // keyframes).
  const svp::vision::EmbeddingGenerationResult& vision_lane;
  // What the units running at once share (embedding_join_shared.hpp).
  EmbeddingJoinShared& shared;
  // The join task's environment: its dependencies' committed results, the
  // thread plan and the distributed work dispatch. Null when the join runs
  // outside the task engine.
  const engine::StageTaskEnvironment* environment = nullptr;
};

struct EmbeddingCategoryProducer {
  // The categories this unit's vectors cover.
  std::span<const svp::package::EmbeddingCoverageCategory> categories;
  // The source IDs of `category` (one of `categories`) that each require one
  // vector, in source order (embedding_required_sources.hpp). Throws
  // EmbeddingSourceRecordError for a malformed source record and
  // std::logic_error while the unit has no enumerator.
  std::vector<std::string> (*required_sources)(svp::package::EmbeddingCoverageCategory category,
                                               const std::filesystem::path& staging_dir);
  // The unit's vectors. The join calls it only when the unit's categories are
  // active and their switch is on. A unit that infers runs beside other
  // units: it may write only its own `owner_entries` under staging and reads
  // none that another unit owns.
  svp::vision::EmbeddingGenerationResult (*produce)(const EmbeddingJoinInputs& inputs);
  // Sets the owning references of the committed vectors on their source
  // records; called after every vector is committed.
  void (*apply_references)(const std::filesystem::path& staging_dir,
                           std::span<const svp::vision::ProducedEmbedding> committed);
  // The staging entries apply_references rewrites. They join the embedding
  // join task's staging scope.
  std::span<const std::string_view> owner_entries;
  // The unit's processor (RC2 §18.1), from what it produced; the join writes
  // its record to provenance/processors.jsonl whenever the unit runs. Null
  // when the unit's inference already has a record from an upstream stage.
  EmbeddingUnitProcessor (*processor)(
      const EmbeddingJoinInputs& inputs,
      const svp::vision::EmbeddingGenerationResult& produced) = nullptr;
  EmbeddingUnitInference inference = EmbeddingUnitInference::none;
};

}  // namespace svp::builder
