#pragma once

// Owned by Wave 2 area B (scenes and shot coverage).
//
// The scene_visual vector of RC2 §16.2.6 item 2, shared by the builder,
// which writes it, and the validator, which recomputes it from the stored
// shot keyframe vectors: the shot_keyframe vector of every member shot,
// ordered by keyframe time with the shot ID as tie-breaker, summed with equal
// weight in double precision in that order, then L2-normalized. A one-shot
// scene uses its shot vector directly. The aggregate reuses the shot
// keyframe vectors, so no frame is decoded again; coverage is over shots, one
// designated frame each, with no fixed temporal gap guarantee.

#include "svp/vision/embedding_generation.hpp"

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace svp::vision {

// RC2 §16.2.2 input kind of a scene's visual embedding.
inline constexpr std::string_view kSceneVisualInputKind = "scene_visual";

// Names the aggregate above in the scene unit's processor record and the
// build's embedding identity. A changed aggregate takes a new name.
inline constexpr std::string_view kSceneVisualAggregationPolicyId =
    "equal_weight_shot_keyframe_sum_l2_normalized";

// One member shot's designated keyframe vector.
struct SceneMemberKeyframe {
  std::string shot_id;
  // The keyframe's sample time (the shot_keyframe row's sample_time_us).
  std::int64_t sample_time_us = 0;
  std::span<const float> vector;
};

// The scene's visual vector, or nullopt when there are no members, the
// members differ in length, or the sum is not finite or is zero.
[[nodiscard]] std::optional<std::vector<float>> aggregate_scene_visual(
    std::vector<SceneMemberKeyframe> members);

// A scene as its visual embedding reads it: timeline/scenes.jsonl order,
// interval and shot_ids.
struct SceneVisualSource {
  std::string scene_id;
  std::uint64_t source_order = 0;
  std::int64_t start_us = 0;
  std::int64_t end_us = 0;
  std::vector<std::string> shot_ids;
};

struct SceneVisualEmbeddings {
  // One row per scene whose aggregate could be formed, in scene order.
  std::vector<ProducedEmbedding> embeddings;
  // Why some scene has no row: the first such scene and its cause, plus how
  // many more scenes have none. Empty when every scene has a row.
  std::string blocker;
};

// The scene_visual rows of `scenes`, from the shot_keyframe rows of
// `keyframes` (other kinds are ignored). Each row is in the set of its
// scene's member keyframe rows. A scene with no shot_ids, a member without a
// keyframe row, members in different sets, or an aggregate that is not
// finite or is zero gets no row: the join's coverage check fails the build.
[[nodiscard]] SceneVisualEmbeddings embed_scene_visuals(
    std::span<const SceneVisualSource> scenes, std::span<const ProducedEmbedding> keyframes);

}  // namespace svp::vision
