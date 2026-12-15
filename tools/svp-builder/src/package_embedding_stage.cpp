#include "package_embedding_stage.hpp"

#include "embedding_categories/embedding_category_producers.hpp"
#include "embedding_categories/embedding_join_shared.hpp"
#include "embedding_categories/embedding_unit_runs.hpp"
#include "embedding_coverage_check.hpp"
#include "embedding_coverage_record.hpp"
#include "embedding_join_measure.hpp"
#include "embedding_model_hashes.hpp"
#include "embedding_required_sources.hpp"
#include "engine/stage_task_plan.hpp"
#include "face_model_hashes.hpp"
#include "processor_provenance.hpp"
#include "staging_entry_snapshot.hpp"

#include "svp/package/embedding_block_writer.hpp"
#include "svp/package/embedding_input_kind.hpp"
#include "svp/package/vision_lane_stages.hpp"

#include <algorithm>
#include <exception>
#include <optional>
#include <stdexcept>
#include <iterator>
#include <string>
#include <system_error>
#include <utility>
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
    (void)embedding_category_producer_of(info.category);
    built.push_back(info.category);
  }
  return built;
}

// Records the staged files the join changes but does not own: the composed
// processor records and every unit's owner records.
void add_shared_entries(StagingEntrySnapshot& snapshot) {
  snapshot.add(kProcessorsJsonl);
  for (const EmbeddingCategoryProducer& producer : embedding_category_producers()) {
    for (const std::string_view entry : producer.owner_entries) {
      snapshot.add(entry);
    }
  }
}

// The processor record of a unit that describes one.
nlohmann::json unit_processor_record(const EmbeddingCategoryProducer& producer,
                                     const EmbeddingJoinInputs& inputs,
                                     const svp::vision::EmbeddingGenerationResult& unit) {
  std::vector<std::string_view> output_refs{svp::package::kEmbeddingSetsPath,
                                            svp::package::kEmbeddingIndexPath,
                                            svp::package::kEmbeddingBlocksPath};
  output_refs.insert(output_refs.end(), producer.owner_entries.begin(),
                     producer.owner_entries.end());
  return embedding_unit_processor_record(
      producer.processor(inputs, unit), unit.sets, output_refs,
      engine::stage_task_id(engine::StageTaskKind::embeddings));
}

// A unit runs when its categories are active and their switch is on.
bool unit_runs(const EmbeddingCategoryProducer& producer, const CapabilitySwitches& switches) {
  return std::any_of(producer.categories.begin(), producer.categories.end(),
                     [&switches](EmbeddingCoverageCategory category) {
                       return svp::package::embedding_coverage_category_info(category).active &&
                              embedding_coverage_category_enabled(category, switches);
                     });
}

// Adds `unit`'s sets and vectors to `produced`. A set both declare once.
void merge_produced(svp::vision::EmbeddingGenerationResult& produced,
                    svp::vision::EmbeddingGenerationResult&& unit) {
  for (svp::vision::ProducedEmbeddingSet& set : unit.sets) {
    if (std::find(produced.sets.begin(), produced.sets.end(), set) == produced.sets.end()) {
      produced.sets.push_back(std::move(set));
    }
  }
  produced.embeddings.insert(produced.embeddings.end(),
                             std::make_move_iterator(unit.embeddings.begin()),
                             std::make_move_iterator(unit.embeddings.end()));
}

}  // namespace

PackageEmbeddingSettings make_package_embedding_settings(const BuildPipelineOptions& options) {
  return PackageEmbeddingSettings{.capability_switches = options.capability_switches,
                                  .model_cache_dir = options.model_cache_dir};
}

PackageEmbeddingStageResult run_package_embedding_stage(
    BuildPipelineContext& context, const PackageEmbeddingSettings& settings,
    const svp::vision::EmbeddingGenerationResult& vision_lane,
    const engine::StageTaskEnvironment* environment) {
  const std::filesystem::path& staging_dir = context.staging_dir;
  emit_stage_started(context, ProgressStageId::embeddings);
  EmbeddingJoinMeasure measure;
  PackageEmbeddingStageResult result;
  StagingEntrySnapshot shared_entries(staging_dir);
  try {
    remove_join_outputs(staging_dir);
    add_shared_entries(shared_entries);
    const std::vector<EmbeddingCoverageCategory> built = built_categories();

    EmbeddingJoinShared shared;
    const EmbeddingJoinInputs inputs{.context = context,
                                     .settings = settings,
                                     .vision_lane = vision_lane,
                                     .shared = shared,
                                     .environment = environment};
    std::vector<const EmbeddingCategoryProducer*> units;
    for (const EmbeddingCategoryProducer& producer : embedding_category_producers()) {
      if (unit_runs(producer, settings.capability_switches)) units.push_back(&producer);
    }
    // Units that infer run at once; everything else here happens in list
    // order, as their results are taken.
    EmbeddingUnitRuns unit_results(units, inputs);
    svp::vision::EmbeddingGenerationResult produced;
    std::vector<nlohmann::json> processor_records;
    for (const EmbeddingCategoryProducer* const listed : units) {
      const EmbeddingCategoryProducer& producer = *listed;
      EmbeddingUnitRun run = unit_results.take(producer);
      svp::vision::EmbeddingGenerationResult& unit = run.result;
      measure.unit(
          svp::package::embedding_coverage_category_info(producer.categories.front()).key,
          unit.embeddings.size(), run.elapsed.count());
      require_covered_kinds(unit, producer.categories);
      for (const EmbeddingCoverageCategory category : producer.categories) {
        const std::vector<std::string> required = required_embedding_sources(category, staging_dir);
        const std::vector<std::string> sources = produced_sources(unit, category);
        if (const std::optional<EmbeddingCoverageGap> gap =
                find_embedding_coverage_gap(category, required, sources)) {
          throw EmbeddingCoverageError(*gap, unit.blocker);
        }
        measure.mark("producer", svp::package::embedding_coverage_category_info(category).key,
                     sources.size());
      }
      if (producer.processor != nullptr) {
        processor_records.push_back(unit_processor_record(producer, inputs, unit));
      }
      merge_produced(produced, std::move(unit));
    }

    const svp::package::EmbeddingCommitSummary committed =
        svp::package::commit_package_embeddings(staging_dir, produced);
    result.embedding_count = committed.embedding_count;
    result.set_count = committed.set_count;
    measure.mark("writer", {}, committed.embedding_count);

    std::vector<nlohmann::json> model_hashes =
        embedding_model_hash_records(produced.sets, settings.model_cache_dir);
    if (context.options.capability_switches.face_capture) {
      const std::vector<nlohmann::json> face_models =
          face_model_hash_records(staging_dir, settings.model_cache_dir);
      model_hashes.insert(model_hashes.end(), face_models.begin(), face_models.end());
    }
    write_model_hash_records(staging_dir, model_hashes);
    result.model_hash_count = model_hashes.size();
    measure.mark("model_hashes", {}, model_hashes.size());

    result.coverage_record =
        make_embedding_coverage_record(built, settings.capability_switches);
    write_embedding_coverage_record(staging_dir, result.coverage_record);
    measure.mark("coverage_record", {}, 0);

    for (const EmbeddingCategoryProducer* producer : units) {
      producer->apply_references(staging_dir, produced.embeddings);
    }
    add_processor_records(staging_dir, processor_records);
  } catch (const std::exception& error) {
    remove_join_outputs(staging_dir);
    if (const std::string unrestored = shared_entries.restore(); !unrestored.empty()) {
      const std::string message = std::string(error.what()) +
                                  "; the failed embedding join could not restore " + unrestored;
      emit_stage_failed(context, ProgressStageId::embeddings, message);
      throw std::runtime_error(message);
    }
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
