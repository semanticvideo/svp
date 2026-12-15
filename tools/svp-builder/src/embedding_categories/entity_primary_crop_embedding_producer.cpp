// Owned by Wave 2 area C (entity primary crops).
#include "embedding_categories/entity_primary_crop_embedding_producer.hpp"

#include "embedding_required_sources.hpp"

#include "svp/models/manifest.hpp"
#include "svp/models/reference_processor_model_ids.hpp"
#include "svp/models/runtime.hpp"
#include "svp/models/verification.hpp"
#include "svp/package/embedding_input_kind.hpp"
#include "svp/package/entity_primary_crop_embedding_references.hpp"
#include "svp/package/entity_primary_crop_policy.hpp"
#include "svp/vision/keyframe_embedding_work.hpp"

#include <algorithm>
#include <array>
#include <mutex>
#include <stdexcept>

namespace svp::builder {
namespace {

using svp::package::EmbeddingCoverageCategory;
using svp::package::EntityCropCandidate;
using svp::package::EntityCropEvidenceKind;
using svp::package::EntityPrimaryCrop;

constexpr std::array kCategories{EmbeddingCoverageCategory::entity_primary_crop};
constexpr std::array kOwnerEntries{svp::package::kEntitiesEntry};

constexpr const char* kSpatialRegionsPath = "spatial/regions.jsonl";
constexpr const char* kTextRegionsPath = "text/text_regions.jsonl";
constexpr const char* kTextObservationsPath = "text/text_observations.jsonl";
constexpr const char* kFramesPath = "timeline/frames.jsonl";
constexpr const char* kProcessorsPath = "provenance/processors.jsonl";

// RC2 §16.2.7: crops use their own set, under the crop-fit contract.
constexpr const char* kCropEmbeddingSetId = "embedset_vision_crop_nomic_v15";
constexpr const char* kVisionModality = "vision";
// Manifest role of the vision bundle file that computes the embedding.
constexpr const char* kVisionModelFileRole = "model";
constexpr const char* kModelManifestName = "model.svpmodel.json";
constexpr const char* kExecutionProvider = "cpu";

// Every record of staging_dir/relative_path, in file order; a missing file
// has none.
std::vector<nlohmann::json> read_records(const std::filesystem::path& staging_dir,
                                         const char* relative_path) {
  std::vector<nlohmann::json> records;
  (void)collect_embedding_source_ids(staging_dir, relative_path,
                                     [&records](const nlohmann::json& record) {
                                       records.push_back(record);
                                       return std::optional<std::string>();
                                     });
  return records;
}

std::optional<std::string> entity(const nlohmann::json& record) {
  return embedding_source_string_field(record, "id");
}

std::vector<std::string> required_sources(EmbeddingCoverageCategory category,
                                          const std::filesystem::path& staging_dir) {
  if (category != EmbeddingCoverageCategory::entity_primary_crop) {
    throw std::logic_error("the entity crop unit does not cover this embedding category");
  }
  return collect_embedding_source_ids(staging_dir, svp::package::kEntitiesEntry.data(), entity);
}

std::int64_t required_integer(const nlohmann::json& object, const char* key) {
  const auto found = object.find(key);
  if (found == object.end() || !found->is_number_integer()) {
    throw EmbeddingSourceRecordError(std::string("tracker window ownership has no integer ") +
                                     key);
  }
  return found->get<std::int64_t>();
}

// The verified vision model, its session and the set the crops fill.
struct CropModel {
  svp::models::OnnxSession session;
  svp::vision::ProducedEmbeddingSet set;
};

std::optional<CropModel> load_crop_model(const EmbeddingJoinInputs& inputs, std::string& blocker) {
  const std::filesystem::path bundle =
      inputs.settings.model_cache_dir / svp::models::kNomicEmbedVisionV15ModelId;
  try {
    const svp::models::ModelBundleManifest manifest =
        svp::models::load_model_bundle_manifest(bundle / kModelManifestName);
    if (!svp::models::verify_manifest_files(manifest, bundle).ok()) {
      blocker = "vision model bundle failed BLAKE3 verification";
      return std::nullopt;
    }
    CropModel model{.session = {}, .set = {}};
    for (const auto& file : manifest.files) {
      if (file.role == kVisionModelFileRole) model.set.model_file_blake3 = file.blake3.hex_value();
    }
    if (model.set.model_file_blake3.empty()) {
      blocker = "vision model bundle manifest names no file with the model role";
      return std::nullopt;
    }
    svp::models::OnnxSessionOptions options;
    options.execution_provider = kExecutionProvider;
    options.threads = inputs.context.thread_plan.visual_entity_embedding;
    model.session = svp::models::OnnxSession::load(manifest, bundle, options);
    model.set.id = kCropEmbeddingSetId;
    model.set.modality = kVisionModality;
    model.set.model_id = manifest.model_id;
    model.set.model_bundle_id = manifest.model_bundle_id;
    model.set.model_blake3 = manifest.bundle_blake3.hex_value();
    model.set.preprocessing_id = std::string(svp::vision::kEntityCropPreprocessingId);
    model.set.source_slug = manifest.source_slug.value_or("");
    model.set.dimension = svp::vision::EmbeddingGenerationOptions{}.embedding_dim;
    return model;
  } catch (const std::exception& error) {
    blocker = std::string("vision model could not be loaded: ") + error.what();
    return std::nullopt;
  }
}

// The decode that produced the winner's evidence; nullopt when the tracker
// recorded no window that emitted it.
std::optional<svp::vision::EntityCropJob> crop_job(
    const EntityCropCandidate& winner, const std::optional<EntityCropWindowOwnership>& ownership) {
  svp::vision::EntityCropJob job{.decode = svp::vision::EntityCropSampleSeek{winner.frame_pts_us},
                                 .raster_width = static_cast<int>(winner.raster_width),
                                 .raster_height = static_cast<int>(winner.raster_height),
                                 .x0 = static_cast<int>(winner.box.x0),
                                 .y0 = static_cast<int>(winner.box.y0),
                                 .x1 = static_cast<int>(winner.box.x1),
                                 .y1 = static_cast<int>(winner.box.y1)};
  if (winner.kind == EntityCropEvidenceKind::spatial_region) {
    if (!ownership.has_value()) return std::nullopt;
    auto window = entity_crop_owning_window(*ownership, winner.frame_pts_us);
    if (!window.has_value()) return std::nullopt;
    job.decode = std::move(*window);
  }
  return job;
}

// The first entity without a vector and how many more lack one, for the
// coverage failure.
std::string missing_crops_blocker(const std::vector<std::string>& entities,
                                  const std::string& cause) {
  std::string message = "entity primary crop for " + entities.front() + " " + cause;
  if (entities.size() > 1) {
    message += " (" + std::to_string(entities.size() - 1) + " more entities have no crop vector)";
  }
  return message;
}

svp::vision::EmbeddingGenerationResult produce(const EmbeddingJoinInputs& inputs) {
  const std::filesystem::path& staging = inputs.context.staging_dir;
  svp::package::remove_entity_primary_crop_embedding_references(staging);

  const auto entities = read_records(staging, svp::package::kEntitiesEntry.data());
  svp::vision::EmbeddingGenerationResult result;
  if (entities.empty()) return result;
  const auto spatial = read_records(staging, kSpatialRegionsPath);
  const auto text_regions = read_records(staging, kTextRegionsPath);
  const auto observations = read_records(staging, kTextObservationsPath);
  const auto frames = read_records(staging, kFramesPath);
  std::vector<EntityPrimaryCrop> crops;
  try {
    crops = svp::package::select_entity_primary_crops({.entities = entities,
                                                       .spatial_regions = spatial,
                                                       .text_regions = text_regions,
                                                       .text_observations = observations,
                                                       .frames = frames});
  } catch (const svp::package::EntityPrimaryCropEvidenceError& error) {
    throw EmbeddingSourceRecordError(error.what());
  }
  const auto processors = read_records(staging, kProcessorsPath);
  const std::optional<EntityCropWindowOwnership> ownership =
      entity_crop_window_ownership(processors);

  // One job per entity whose winner's decode is known, in entity order.
  std::vector<svp::vision::EntityCropJob> jobs;
  std::vector<std::size_t> job_entity;
  std::vector<std::string> unresolved;
  for (std::size_t index = 0; index < crops.size(); ++index) {
    const auto& winner = crops[index].winner;
    std::optional<svp::vision::EntityCropJob> job;
    if (winner.has_value()) job = crop_job(*winner, ownership);
    if (!job.has_value()) {
      unresolved.push_back(crops[index].entity_id);
      continue;
    }
    jobs.push_back(std::move(*job));
    job_entity.push_back(index);
  }
  if (!unresolved.empty()) {
    result.blocker = missing_crops_blocker(
        unresolved, "has no eligible evidence frame its tracker window or OCR sample replays");
  }
  if (jobs.empty()) return result;

  std::string model_blocker;
  std::optional<CropModel> model = load_crop_model(inputs, model_blocker);
  if (!model.has_value()) {
    result.blocker = model_blocker;
    return result;
  }

  std::vector<std::optional<std::vector<float>>> vectors(jobs.size());
  std::mutex inference;
  const svp::vision::EntityCropFrameSource source = svp::vision::ffmpeg_entity_crop_frame_source(
      inputs.context.plan, inputs.context.options.ffmpeg_path);
  (void)svp::vision::run_entity_crop_batch(
      jobs, source,
      {.parallel_groups = svp::vision::local_entity_crop_lanes(
           inputs.context.thread_plan.visual_entity_embedding.intra_op),
       .can_start_parallel_group = svp::vision::entity_crop_memory_allows_parallel_group},
      [&](std::size_t job_index, svp::vision::EntityCropPixels&& pixels) {
        const std::vector<float> input = svp::vision::entity_crop_fit_model_input(pixels);
        std::scoped_lock lock(inference);
        vectors[job_index] =
            svp::vision::embed_keyframe_input(model->session, input, model->set.dimension);
      });

  std::vector<std::string> failed;
  for (std::size_t job = 0; job < jobs.size(); ++job) {
    const EntityPrimaryCrop& crop = crops[job_entity[job]];
    if (!vectors[job].has_value()) {
      failed.push_back(crop.entity_id);
      continue;
    }
    result.embeddings.push_back(
        {.source_id = crop.entity_id,
         .set_id = model->set.id,
         .input_kind = std::string(svp::package::embedding_input_kind_name(
             svp::package::EmbeddingInputKind::entity_primary_crop)),
         .input_ref = crop.entity_id,
         .source_order = job_entity[job],
         .sample_time_us = crop.winner->frame_pts_us,
         .source_frame_ref = crop.winner->frame_ref,
         .locators = svp::package::entity_primary_crop_locators(*crop.winner),
         .vector = std::move(*vectors[job])});
  }
  if (!failed.empty() && result.blocker.empty()) {
    result.blocker = missing_crops_blocker(failed, "could not be decoded or embedded");
  }
  if (!result.embeddings.empty()) result.sets.push_back(model->set);
  return result;
}

}  // namespace

std::optional<EntityCropWindowOwnership> entity_crop_window_ownership(
    std::span<const nlohmann::json> processor_records) {
  for (const nlohmann::json& record : processor_records) {
    const auto parameters = record.find("parameters");
    if (parameters == record.end() || !parameters->is_object()) continue;
    const auto ownership = parameters->find("window_ownership");
    const auto sampling = parameters->find("visual_entity_sampling");
    if (ownership == parameters->end() || sampling == parameters->end()) continue;
    if (!ownership->is_object() || !sampling->is_object()) {
      throw EmbeddingSourceRecordError("tracker window ownership is not an object");
    }
    const svp::vision::VisualEntitySamplingOptions options{
        .sample_interval_us = required_integer(*sampling, "sample_interval_us"),
        .window_duration_us = required_integer(*sampling, "window_duration_us"),
        .window_overlap_us = required_integer(*sampling, "window_overlap_us")};
    EntityCropWindowOwnership result{
        .windows = svp::vision::make_visual_entity_sampling_plan(
            required_integer(*ownership, "duration_us"), options),
        .succeeded_window_indices = {}};
    const auto indices = ownership->find("succeeded_window_indices");
    if (indices == ownership->end() || !indices->is_array()) {
      throw EmbeddingSourceRecordError("tracker window ownership lists no succeeded windows");
    }
    for (const auto& index : *indices) {
      if (!index.is_number_unsigned() || index.get<std::size_t>() >= result.windows.size() ||
          (!result.succeeded_window_indices.empty() &&
           index.get<std::size_t>() <= result.succeeded_window_indices.back())) {
        throw EmbeddingSourceRecordError(
            "tracker window ownership names a window outside its plan or out of order");
      }
      result.succeeded_window_indices.push_back(index.get<std::size_t>());
    }
    return result;
  }
  return std::nullopt;
}

std::optional<svp::vision::EntityCropWindowReplay> entity_crop_owning_window(
    const EntityCropWindowOwnership& ownership, std::int64_t timestamp_us) {
  // The fold's emit_after_us starts below every sample time.
  std::int64_t previous_end_us = -1;
  for (const std::size_t index : ownership.succeeded_window_indices) {
    const auto& window = ownership.windows[index];
    if (timestamp_us > previous_end_us) {
      const auto found =
          std::find(window.timestamps_us.begin(), window.timestamps_us.end(), timestamp_us);
      if (found != window.timestamps_us.end()) {
        return svp::vision::EntityCropWindowReplay{
            .window_index = index,
            .timestamps_us = window.timestamps_us,
            .output_ordinal = static_cast<std::size_t>(found - window.timestamps_us.begin())};
      }
    }
    previous_end_us = window.end_us;
  }
  return std::nullopt;
}

EmbeddingCategoryProducer entity_primary_crop_embedding_producer() {
  return {.categories = kCategories,
          .required_sources = required_sources,
          .produce = produce,
          .apply_references = svp::package::apply_entity_primary_crop_embedding_references,
          .owner_entries = kOwnerEntries};
}

}  // namespace svp::builder
