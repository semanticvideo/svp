#pragma once

// The package embedding join: the one stage that commits a package's
// required embeddings (RC2 §16.2). It runs after the audio and vision lanes
// have joined and the sources are final, and feeds nothing back into either
// lane. Its producers are the units of the fixed list in
// embedding_categories/embedding_category_producers.cpp; a unit runs when its
// categories are active (the shared category table) and their capability
// switch is on. In order it:
//
//   1. runs each such unit and checks its vectors against the required
//      sources of the categories it covers (embedding_required_sources.hpp,
//      embedding_coverage_check.hpp): a source without a vector fails the
//      build, whatever the producer's reason, while an empty source set with
//      no vectors is covered;
//   2. commits every vector through the embedding block writer
//      (svp::package::commit_package_embeddings);
//   3. writes provenance/model_hashes.jsonl for the committed sets' model
//      bundles (embedding_model_hashes.hpp), and for the face models when the
//      package captured faces (face_model_hashes.hpp);
//   4. writes provenance/embedding_coverage.json
//      (embedding_coverage_record.hpp) for every category this version
//      builds, from the build's capability switches;
//   5. lets each unit that ran apply its owning references;
//   6. adds the processor record of each unit that describes one
//      (embedding_categories/embedding_unit_processor.hpp) to
//      provenance/processors.jsonl.
//
// The relationship stage then reads the committed embeddings and numbers its
// embedding_source_is support edges after every base relationship.
//
// A unit either commits vectors that an earlier task inferred (the vision
// lane's, from the embedding.text task) or infers its own here, from sources
// that are final only once both lanes have joined. The units that infer run
// at once where their models differ (embedding_categories/
// embedding_unit_runs.hpp): the transcript chunks, then the scenes, with one
// load of the text model, beside the entity crops. A --distributed build
// shares their texts and crops with its workers
// (engine/vision_work_dispatch.hpp). The steps above keep their order and
// their result either way.
//
// A failed attempt removes everything it may have staged under embeddings/,
// the model hash records and the coverage record before it rethrows, so no
// partial set, index or coverage claim is left for a later stage to read. It
// also puts the files it shares with earlier stages, the owner records and
// the processor records, back as they were before it started, removing one
// that did not exist.

#include "build_pipeline_internal.hpp"
#include "embedding_coverage_switches.hpp"

#include "svp/builder/build_pipeline.hpp"
#include "svp/builder/capability_switches.hpp"
#include "svp/vision/embedding_generation.hpp"

#include <nlohmann/json.hpp>

#include <cstddef>
#include <filesystem>

namespace svp::builder {

namespace engine {
struct StageTaskEnvironment;
}  // namespace engine

// What the join runs with, from the build's plan-time options.
struct PackageEmbeddingSettings {
  CapabilitySwitches capability_switches;
  // Holds the root model lock and the bundles the model hash records name.
  std::filesystem::path model_cache_dir;
};

[[nodiscard]] PackageEmbeddingSettings make_package_embedding_settings(
    const BuildPipelineOptions& options);

struct PackageEmbeddingStageResult {
  std::size_t embedding_count = 0;
  std::size_t set_count = 0;
  std::size_t model_hash_count = 0;
  nlohmann::json coverage_record;
};

// Throws EmbeddingCoverageError when a required source has no vector (or a
// vector has no required source), EmbeddingSourceRecordError for a malformed
// source record, svp::package::EmbeddingWriteError when the commit fails, and
// EmbeddingModelHashError when a set's bundle is not the locked one,
// std::runtime_error when a provenance file cannot be written, and
// std::logic_error when a category this version builds has no producer.
// `environment` is the join task's (EmbeddingJoinInputs), null outside the
// task engine.
[[nodiscard]] PackageEmbeddingStageResult run_package_embedding_stage(
    BuildPipelineContext& context, const PackageEmbeddingSettings& settings,
    const svp::vision::EmbeddingGenerationResult& vision_lane,
    const engine::StageTaskEnvironment* environment = nullptr);

[[nodiscard]] nlohmann::json package_embedding_stage_result_to_json(
    const PackageEmbeddingStageResult& result);

}  // namespace svp::builder
