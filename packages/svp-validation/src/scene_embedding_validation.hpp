#pragma once

// Owned by Wave 2 area B (scenes and shot coverage).
//
// scene_text and scene_visual validation (RC2 §16.2.6):
//
//   scene_text    one scene_transcript_window embedding per scene whose
//                 transcript window (svp/package/scene_transcript_window_policy.hpp,
//                 the builder's own policy) has a record with observed text;
//                 a blocked transcript or malformed word stream leaves the
//                 category unestablished, never empty. A row for a scene whose
//                 window is empty, including one claimed through the scene's
//                 text_embedding_ref, is a row without an expected source.
//                 When the coverage record enables the category and the
//                 package carries this builder's own scene processor record
//                 with its list of empty windows
//                 (svp/package/scene_embedding_provenance.hpp), the list must
//                 hold exactly the scenes whose recomputed window is empty, in
//                 any order. RC2 fixes no shape for that provenance, so a
//                 package without the record or the list is not reported.
//                 Processor records that cannot be read are.
//   scene_visual  one scene_visual embedding per scene. Every scene's
//                 shot_ids must be nonempty and name shots, and every member
//                 shot must have a shot_keyframe row; otherwise the scene's
//                 visual coverage is missing. A scene_visual vector must be the
//                 aggregate of its member keyframe vectors
//                 (svp/vision/scene_visual_embedding.hpp), within
//                 scene_visual_aggregate_tolerance.
//
// Both: a row's interval equals its scene's. Phantom rows, whose input_ref
// names no scene, are reported by the shared reference validation.

#include "embedding_category_validation.hpp"

#include <cstdint>

namespace svp::validation {

// Largest accepted L2 distance between a stored scene_visual vector and the
// aggregate recomputed from the stored member keyframe vectors, for a set of
// `dimension` dimensions. Both are the same exact double-precision unit
// vector rounded to float32 by a conforming producer, so they differ only by
// that final normalization and rounding, which RC2 §16.2.1 item 7 bounds by
// dimension x 2^-24 for any conforming float32 producer. The same bound
// still rejects a vector built from other shots, which differs by far more.
[[nodiscard]] double scene_visual_aggregate_tolerance(std::uint32_t dimension) noexcept;

[[nodiscard]] EmbeddingCategoryValidation scene_text_embedding_validation();
[[nodiscard]] EmbeddingCategoryValidation scene_visual_embedding_validation();

}  // namespace svp::validation
