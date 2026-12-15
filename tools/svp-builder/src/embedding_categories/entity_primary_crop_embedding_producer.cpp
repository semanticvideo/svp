// Owned by Wave 2 area C (entity primary crops).
#include "embedding_categories/entity_primary_crop_embedding_producer.hpp"

#include "embedding_categories/embedding_join_shared.hpp"
#include "embedding_required_sources.hpp"
#include "engine/stage_task_environment.hpp"

#include "svp/models/cache.hpp"
#include "svp/models/manifest.hpp"
#include "svp/models/reference_processor_model_ids.hpp"
#include "svp/models/runtime.hpp"
#include "svp/models/verification.hpp"
#include "svp/package/embedding_input_kind.hpp"
#include "svp/package/embedding_processor_ids.hpp"
#include "svp/package/entity_primary_crop_embedding_references.hpp"
#include "svp/package/entity_primary_crop_policy.hpp"
#include "svp/vision/entity_crop_embedding_work.hpp"
#include "svp/vision/entity_crop_frame_source.hpp"
#include "svp/vision/entity_crop_input.hpp"
#include "svp/vision/entity_crop_lanes.hpp"
#include "svp/vision/face_capture/face_capture_parameters.hpp"
#include "svp/vision/face_capture/face_record_names.hpp"
#include "svp/vision/face_capture/face_sampling.hpp"
#include "svp/vision/parallel_group_memory.hpp"
#include "svp/vision/visual_entity_window_ownership.hpp"

#include <array>
#include <chrono>
#include <cstdint>
#include <future>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace svp::builder {
namespace {

using svp::package::EmbeddingCoverageCategory;
using svp::package::EntityCropCandidate;
using svp::package::EntityCropEvidenceKind;
using svp::package::EntityPrimaryCrop;
namespace faces = svp::vision::face_capture;

constexpr std::array kCategories{EmbeddingCoverageCategory::entity_primary_crop};
constexpr std::array kOwnerEntries{svp::package::kEntitiesEntry};

// RC2 §16.2.7: crops use their own set, under the crop-fit contract.
constexpr const char* kCropEmbeddingSetId = "embedset_vision_crop_nomic_v15";
constexpr const char* kCropModelId = svp::models::kNomicEmbedVisionV15ModelId;
const std::uint32_t kCropEmbeddingDim = svp::vision::EmbeddingGenerationOptions{}.embedding_dim;
constexpr const char* kVisionModality = "vision";
// Manifest role of the vision bundle file that computes the embedding.
constexpr const char* kVisionModelFileRole = "model";
constexpr const char* kModelManifestName = "model.svpmodel.json";
constexpr const char* kExecutionProvider = "cpu";
// The name every processor record gives the decoded frames of the analysis
// raster, which are not a package entry.
constexpr const char* kAnalysisFramesRef = "canonical_analysis_raster_frames";
// The evidence records the crop policy reads besides the entities, and the
// processor records that hold the tracker's window ownership and the face
// sampling plan.
constexpr std::array kEvidenceEntries{
    svp::package::kSpatialRegionsEntry, svp::package::kTextRegionsEntry,
    svp::package::kTextObservationsEntry, svp::package::kFramesEntry,
    svp::package::kProcessorsEntry, faces::kFaceAppearancesEntry, faces::kFaceDetectionsEntry};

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

// The verified vision model, its session and the set the crops fill.
struct CropModel {
  svp::models::OnnxSession session;
  svp::vision::ProducedEmbeddingSet set;
};

struct CropModelLoad {
  // Empty when the model could not be loaded; `blocker` says why.
  std::optional<CropModel> model;
  std::string blocker;
};

CropModelLoad load_crop_model(const EmbeddingJoinInputs& inputs) {
  try {
    const std::string model_id = kCropModelId;
    const std::optional<std::filesystem::path> bundle =
        svp::models::find_model_bundle_dir(inputs.settings.model_cache_dir, model_id);
    if (!bundle.has_value()) {
      return {.model = {}, .blocker = "vision model bundle not found in cache: " + model_id};
    }
    const svp::models::ModelBundleManifest manifest =
        svp::models::load_model_bundle_manifest(*bundle / kModelManifestName);
    if (!svp::models::verify_manifest_files(manifest, *bundle).ok()) {
      return {.model = {}, .blocker = "vision model bundle failed BLAKE3 verification"};
    }
    CropModel model{.session = {}, .set = {}};
    for (const auto& file : manifest.files) {
      if (file.role == kVisionModelFileRole) model.set.model_file_blake3 = file.blake3.hex_value();
    }
    if (model.set.model_file_blake3.empty()) {
      return {.model = {},
              .blocker = "vision model bundle manifest names no file with the model role"};
    }
    svp::models::OnnxSessionOptions options;
    options.execution_provider = kExecutionProvider;
    options.threads = inputs.context.thread_plan.visual_entity_embedding;
    model.session = svp::models::OnnxSession::load(manifest, *bundle, options);
    model.set.id = kCropEmbeddingSetId;
    model.set.modality = kVisionModality;
    model.set.model_id = manifest.model_id;
    model.set.model_bundle_id = manifest.model_bundle_id;
    model.set.model_blake3 = manifest.bundle_blake3.hex_value();
    model.set.preprocessing_id = std::string(svp::vision::kEntityCropPreprocessingId);
    model.set.source_slug = manifest.source_slug.value_or("");
    model.set.dimension = kCropEmbeddingDim;
    return {.model = std::move(model), .blocker = {}};
  } catch (const std::exception& error) {
    return {.model = {},
            .blocker = std::string("vision model could not be loaded: ") + error.what()};
  }
}

// The tracker's window ownership, from the first processor record that
// carries it; nullopt when none does.
std::optional<svp::vision::VisualEntityWindowOwnership> tracker_window_ownership(
    std::span<const nlohmann::json> processor_records) {
  for (const nlohmann::json& record : processor_records) {
    const auto parameters = record.find("parameters");
    if (parameters == record.end()) continue;
    try {
      if (auto ownership = svp::vision::read_visual_entity_window_ownership(*parameters)) {
        return ownership;
      }
    } catch (const svp::vision::VisualEntityWindowOwnershipError& error) {
      throw EmbeddingSourceRecordError(error.what());
    }
  }
  return std::nullopt;
}

// The face samples' windows, from the face capture processor record; nullopt
// when the package has no face layer.
std::optional<faces::FaceSamplingPlan> face_sampling_plan(
    std::span<const nlohmann::json> processor_records) {
  for (const nlohmann::json& record : processor_records) {
    if (embedding_source_string_field(record, "id") != faces::kFaceCaptureProcessorId) continue;
    try {
      return faces::face_capture_parameters_from_json(record.at("parameters")).sampling;
    } catch (const std::exception& error) {
      throw EmbeddingSourceRecordError("face capture processor record: " +
                                       std::string(error.what()));
    }
  }
  return std::nullopt;
}

// The decode that produced the winner's evidence; nullopt when no window of
// the tracker or of face capture is known to have emitted it.
std::optional<svp::vision::EntityCropJob> crop_job(
    const EntityCropCandidate& winner,
    const std::optional<svp::vision::VisualEntityWindowOwnership>& ownership,
    const std::optional<faces::FaceSamplingPlan>& face_samples) {
  svp::vision::EntityCropJob job{.decode = svp::vision::EntityCropSampleSeek{winner.frame_pts_us},
                                 .raster_width = static_cast<int>(winner.raster_width),
                                 .raster_height = static_cast<int>(winner.raster_height),
                                 .x0 = static_cast<int>(winner.box.x0),
                                 .y0 = static_cast<int>(winner.box.y0),
                                 .x1 = static_cast<int>(winner.box.x1),
                                 .y1 = static_cast<int>(winner.box.y1)};
  if (winner.kind == EntityCropEvidenceKind::spatial_region) {
    if (!ownership.has_value()) return std::nullopt;
    const auto owner = svp::vision::visual_entity_region_owner(*ownership, winner.frame_pts_us);
    if (!owner.has_value()) return std::nullopt;
    job.decode = svp::vision::EntityCropWindowReplay{
        .window_index = owner->window_index,
        .timestamps_us = ownership->windows[owner->window_index].timestamps_us,
        .output_ordinal = owner->output_ordinal};
  } else if (winner.kind == EntityCropEvidenceKind::face_detection) {
    if (!face_samples.has_value()) return std::nullopt;
    const auto position = faces::find_face_sample(*face_samples, winner.frame_pts_us);
    if (!position.has_value()) return std::nullopt;
    const faces::FaceSample& sample = face_samples->samples[*position];
    job.decode = svp::vision::EntityCropWindowReplay{
        .window_index = sample.window_index,
        .timestamps_us = face_samples->windows[sample.window_index].timestamps_us,
        .output_ordinal = sample.output_ordinal};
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

  const auto entities = read_embedding_source_records(staging, svp::package::kEntitiesEntry);
  svp::vision::EmbeddingGenerationResult result;
  if (entities.empty()) return result;
  const auto spatial = read_embedding_source_records(staging, svp::package::kSpatialRegionsEntry);
  const auto text_regions = read_embedding_source_records(staging, svp::package::kTextRegionsEntry);
  const auto observations = read_embedding_source_records(staging, svp::package::kTextObservationsEntry);
  const auto frames = read_embedding_source_records(staging, svp::package::kFramesEntry);
  const auto face_appearances =
      read_embedding_source_records(staging, faces::kFaceAppearancesEntry);
  const auto face_detections = read_embedding_source_records(staging, faces::kFaceDetectionsEntry);
  std::vector<EntityPrimaryCrop> crops;
  try {
    crops = svp::package::select_entity_primary_crops({.entities = entities,
                                                       .spatial_regions = spatial,
                                                       .text_regions = text_regions,
                                                       .text_observations = observations,
                                                       .frames = frames,
                                                       .face_appearances = face_appearances,
                                                       .face_detections = face_detections});
  } catch (const svp::package::EntityPrimaryCropEvidenceError& error) {
    throw EmbeddingSourceRecordError(error.what());
  }
  const auto processors = read_embedding_source_records(staging, svp::package::kProcessorsEntry);
  const std::optional<svp::vision::VisualEntityWindowOwnership> ownership =
      tracker_window_ownership(processors);
  const std::optional<faces::FaceSamplingPlan> face_samples = face_sampling_plan(processors);

  // One job per entity whose winner's decode is known, in entity order.
  std::vector<svp::vision::EntityCropJob> jobs;
  std::vector<std::size_t> job_entity;
  std::vector<std::string> unresolved;
  for (std::size_t index = 0; index < crops.size(); ++index) {
    const auto& winner = crops[index].winner;
    std::optional<svp::vision::EntityCropJob> job;
    if (winner.has_value()) job = crop_job(*winner, ownership, face_samples);
    if (!job.has_value()) {
      unresolved.push_back(crops[index].entity_id);
      continue;
    }
    jobs.push_back(std::move(*job));
    job_entity.push_back(index);
  }
  if (!unresolved.empty()) {
    result.blocker = missing_crops_blocker(
        unresolved, "has no eligible evidence frame its tracker window, face sample or OCR sample replays");
  }
  if (jobs.empty()) return result;

  // The model loads while the first crops decode and, in a --distributed
  // build, while the other Macs start.
  const std::shared_future<CropModelLoad> loading =
      std::async(std::launch::async, [&inputs] { return load_crop_model(inputs); });
  const svp::models::OrtThreadCounts& threads =
      inputs.context.thread_plan.visual_entity_embedding;
  svp::vision::EntityCropEmbeddingRequest request{
      .frames = svp::vision::ffmpeg_entity_crop_frame_source(
          inputs.context.plan.source_path, inputs.context.options.ffmpeg_path),
      .embedding_dim = kCropEmbeddingDim,
      .execution = {.decode = {.parallel_groups =
                                   svp::vision::local_entity_crop_lanes(threads.intra_op),
                               .can_start_parallel_group =
                                   svp::vision::memory_allows_parallel_group,
                               .can_start_decode = {}},
                    .inference = inputs.shared.inference(),
                    .check_continue = {},
                    .model_unavailable =
                        [loading] {
                          return loading.wait_for(std::chrono::seconds(0)) ==
                                     std::future_status::ready &&
                                 !loading.get().model;
                        }},
      .dispatcher = {},
      .model = {.model_id = kCropModelId,
                .execution_provider = kExecutionProvider,
                .threads = threads}};
  // A --distributed build spreads the crops over its Macs.
  if (inputs.environment != nullptr && inputs.environment->vision_dispatch != nullptr) {
    request.dispatcher = inputs.environment->vision_dispatch->entity_crop_embeddings;
  }
  svp::vision::EntityCropVectors vectors = svp::vision::embed_entity_crops(
      [loading]() -> const svp::models::OnnxSession* {
        const CropModelLoad& load = loading.get();
        return load.model ? &load.model->session : nullptr;
      },
      jobs, request);
  if (!loading.get().model) {
    result.blocker = loading.get().blocker;
    return result;
  }
  const svp::vision::ProducedEmbeddingSet& set = loading.get().model->set;

  std::vector<std::string> failed;
  for (std::size_t job = 0; job < jobs.size(); ++job) {
    const EntityPrimaryCrop& crop = crops[job_entity[job]];
    if (!vectors[job].has_value()) {
      failed.push_back(crop.entity_id);
      continue;
    }
    result.embeddings.push_back(
        {.source_id = crop.entity_id,
         .set_id = set.id,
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
  if (!result.embeddings.empty()) result.sets.push_back(set);
  return result;
}

// Its inputs are what produce() read: the entities and, only when there are
// any, their evidence records that the package has and the decoded frames.
EmbeddingUnitProcessor processor(const EmbeddingJoinInputs& inputs,
                                 const svp::vision::EmbeddingGenerationResult& produced) {
  EmbeddingUnitProcessor record{
      .id = std::string(svp::package::kEntityPrimaryCropEmbeddingProcessorId),
      .name = "SVP entity primary crop embedding",
      .version = "svp-entity-primary-crop-embedding-v1",
      .input_refs = {std::string(svp::package::kEntitiesEntry)},
      .runtime = "onnxruntime",
      .execution_provider = kExecutionProvider,
      .parameters = {{"selection", svp::package::kEntityPrimaryCropSelectionPolicyId},
                     {"preprocessing_id", svp::vision::kEntityCropPreprocessingId}}};
  if (produced.embeddings.empty()) return record;
  for (const std::string_view entry : kEvidenceEntries) {
    if (std::filesystem::exists(inputs.context.staging_dir / entry)) {
      record.input_refs.emplace_back(entry);
    }
  }
  record.input_refs.emplace_back(kAnalysisFramesRef);
  return record;
}

}  // namespace

EmbeddingCategoryProducer entity_primary_crop_embedding_producer() {
  return {.categories = kCategories,
          .required_sources = required_sources,
          .produce = produce,
          .apply_references = svp::package::apply_entity_primary_crop_embedding_references,
          .owner_entries = kOwnerEntries,
          .processor = processor,
          .inference = EmbeddingUnitInference::vision};
}

}  // namespace svp::builder
