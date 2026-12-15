#pragma once

// Owned by Wave 2 area B (scenes and shot coverage).
//
// The embedding join unit for scene_transcript_window and scene_visual
// vectors (RC2 §16.2.6), run after timeline grouping, transcript completion
// and shot keyframe inference. Its required sources:
//
//   scene_visual  each timeline/scenes.jsonl scene: its id
//   scene_text    each scene whose transcript window
//                 (svp/package/scene_transcript_window_policy.hpp) has a
//                 record with observed text: its id
//
// scene_visual aggregates the vision lane's shot_keyframe vectors of the
// scene's shot_ids (svp/vision/scene_visual_embedding.hpp); scene_text embeds
// each rendered window through the shared text path, dispatched under the
// scene_transcript_window producer (svp/vision/scene_text_input.hpp). A scene
// left without a vector fails the join's coverage check.
//
// A blocked transcript (asr_status not `ran`) has no window with text here, as for
// transcript chunks: the join records scene_text as enabled with zero rows,
// and draft validation reports its coverage as missing, so the package is not
// published (RC2 §16.2.3 rule 3). Its scenes keep their visual vectors. A
// malformed word stream throws TranscriptChunkPolicyError.
//
// Its owning references, text_embedding_ref and visual_embedding_ref on
// timeline/scenes.jsonl, are applied by scene_embedding_references.hpp, so
// that entry joins the join task's staging scope.
//
// Its processor record names the models of the sets its vectors are in and
// the scenes whose transcript window was empty
// (svp/package/scene_embedding_provenance.hpp).

#include "embedding_categories/embedding_category_producer.hpp"

namespace svp::builder {

[[nodiscard]] EmbeddingCategoryProducer scene_embedding_producer();

}  // namespace svp::builder
