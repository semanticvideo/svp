#pragma once

// Owned by Wave 2 area B (scenes and shot coverage).
//
// The vision lane unit of the embedding join: visible_text and shot_keyframe
// vectors, inferred upstream by the embedding.text task and handed to the
// join unchanged. Their required sources:
//
//   visible_text   each text/text_observations.jsonl observation whose
//                  normalized_text, or raw_text when that is empty, is
//                  nonempty: its text_observation_id
//   shot_keyframe  each timeline/shots.jsonl shot: its id
//
// Neither category has an owning reference.

#include "embedding_categories/embedding_category_producer.hpp"

namespace svp::builder {

[[nodiscard]] EmbeddingCategoryProducer vision_lane_embedding_producer();

}  // namespace svp::builder
