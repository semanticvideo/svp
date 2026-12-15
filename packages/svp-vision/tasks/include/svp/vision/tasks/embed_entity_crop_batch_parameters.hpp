#pragma once

#include "svp/vision/entity_crop_job.hpp"
#include "svp/vision/tasks/onnx_model_parameters.hpp"

#include <cstdint>
#include <nlohmann/json.hpp>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace svp::vision::tasks {

// Task type identity (plan §4.2): a batch of entity primary crops to embed
// (svp/vision/entity_crop_embedding_work.hpp).
inline constexpr std::string_view kEmbedEntityCropBatchTaskType = "embed.entity_crop_batch";
inline constexpr std::uint64_t kEmbedEntityCropBatchTaskTypeVersion = 1;
// TaskSpec input holding the source media bytes (role
// kOcrFrameBatchSourceRole).
inline constexpr std::string_view kEmbedEntityCropBatchSourceInput = "source";
// Outputs: one record per crop (JSONL), and the vectors back to back as
// little-endian float32.
inline constexpr std::string_view kEmbedEntityCropRecordsRole = "embed_entity_crop_records";
inline constexpr std::string_view kEmbedEntityCropVectorsRole = "embed_entity_crop_vectors";

struct OrderedEntityCrop {
  // Position of the crop in the dispatch's order
  // (entity_crop_batch_plan.hpp).
  std::uint64_t ordinal = 0;
  EntityCropJob job;

  bool operator==(const OrderedEntityCrop&) const = default;
};

struct EmbedEntityCropBatchParameters {
  std::vector<OrderedEntityCrop> crops;
  OnnxModelParameters model;
  std::uint32_t embedding_dim = 0;
  // ffmpeg_build_identity() of the coordinator's ffmpeg ("b3:<hex>").
  std::string ffmpeg_build;
};

// Canonical parameters object. Consecutive crops of one decode share its
// entry, so a window's timestamps are written once:
//   {"decode":{"ffmpeg_build"},"embedding_dim","execution_provider",
//    "groups":[{"crops":[{"box":[x0,y0,x1,y1],"ordinal",
//                         "output_ordinal" (window only)}, ...],
//               "height","width",
//               "window":{"index","timestamps_us":[...]} or "seek_us"}, ...],
//    "model_id","threads":{"inter_op","intra_op"}}
// Throws std::invalid_argument when the values break the schema below.
[[nodiscard]] nlohmann::json embed_entity_crop_batch_parameters_to_json(
    const EmbedEntityCropBatchParameters& parameters);
[[nodiscard]] EmbedEntityCropBatchParameters embed_entity_crop_batch_parameters_from_json(
    const nlohmann::json& value);

// nullopt when valid: known fields only, groups and their crops non-empty,
// crop ordinals strictly ascending across the batch, a raster of 1 to
// svp::media::kCanonicalLongestDisplayDimension on each side with every box
// inside it and not empty, non-negative strictly ascending timestamps that
// hold every output ordinal and are the same wherever a window is named again
// at one raster, embedding_dim >= 1, the model
// fields, and a decoder "b3:<64 hex>".
[[nodiscard]] std::optional<std::string> validate_embed_entity_crop_batch_parameters(
    const nlohmann::json& value);

// What a crop adds to the parameters, and what its decode adds once per
// group.
[[nodiscard]] std::uint64_t embed_entity_crop_parameter_bytes(const OrderedEntityCrop& crop);
[[nodiscard]] std::uint64_t embed_entity_crop_decode_parameter_bytes(const EntityCropJob& job);

}  // namespace svp::vision::tasks
