#pragma once

// Owned by Wave 2 area C (entity primary crops).
//
// The embedding join unit for entity_primary_crop vectors: one per retained
// entity (RC2 §16.2.7).
//
//   1. Rolls back any primary_embedding_ref an earlier failed attempt left.
//   2. Selects each entity's winning evidence with the shared policy
//      (svp/package/entity_primary_crop_policy.hpp).
//   3. Resolves each winner's decode: a spatial region's owning tracking
//      window and output ordinal, from the tracker's recorded window
//      ownership and sampling options; a text region's OCR seek time.
//   4. Crops every winner through the shared-decode batch
//      (svp/vision/entity_crop_input.hpp) and embeds the crop-fit input with
//      the verified vision bundle, on the keyframe inference path.
//
// An entity without an eligible candidate, a crop or a vector gets no row;
// the join then fails coverage with the unit's blocker. No entity records
// require no vectors and load no model.

#include "embedding_categories/embedding_category_producer.hpp"

#include "svp/vision/entity_crop_input.hpp"
#include "svp/vision/visual_entity_sampling.hpp"

#include <nlohmann/json.hpp>

#include <optional>
#include <span>
#include <string>
#include <vector>

namespace svp::builder {

[[nodiscard]] EmbeddingCategoryProducer entity_primary_crop_embedding_producer();

// The tracker's window ownership, as its processor record states it.
struct EntityCropWindowOwnership {
  std::vector<svp::vision::VisualEntitySamplingWindow> windows;
  // Ascending.
  std::vector<std::size_t> succeeded_window_indices;
};

// The ownership from provenance/processors.jsonl records: the record whose
// parameters carry window_ownership and visual_entity_sampling. nullopt when
// no record does. Throws EmbeddingSourceRecordError when they are malformed.
[[nodiscard]] std::optional<EntityCropWindowOwnership> entity_crop_window_ownership(
    std::span<const nlohmann::json> processor_records);

// The tracking window that emitted the region sampled at `timestamp_us`, as
// the window assembler emits: the first succeeded window that samples it
// after the end of the previous succeeded window. nullopt when none did.
[[nodiscard]] std::optional<svp::vision::EntityCropWindowReplay> entity_crop_owning_window(
    const EntityCropWindowOwnership& ownership, std::int64_t timestamp_us);

}  // namespace svp::builder
