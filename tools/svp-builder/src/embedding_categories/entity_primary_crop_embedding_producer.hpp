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
//      ownership (svp/vision/visual_entity_window_ownership.hpp); a text
//      region's OCR seek time.
//   4. Crops every winner through the shared-decode batch
//      (svp/vision/entity_crop_batch.hpp) and embeds the crop-fit input
//      (svp/vision/entity_crop_input.hpp) with the verified vision bundle,
//      on the keyframe inference path.
//
// An entity without an eligible candidate, a crop or a vector gets no row;
// the join then fails coverage with the unit's blocker. No entity records
// require no vectors and load no model.

#include "embedding_categories/embedding_category_producer.hpp"

namespace svp::builder {

[[nodiscard]] EmbeddingCategoryProducer entity_primary_crop_embedding_producer();

}  // namespace svp::builder
