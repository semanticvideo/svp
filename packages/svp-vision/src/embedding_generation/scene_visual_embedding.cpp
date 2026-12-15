// Owned by Wave 2 area B (scenes and shot coverage): scene visual aggregation
// of member shot keyframe vectors (RC2 §16.2.6 item 2).
#include "svp/vision/scene_visual_embedding.hpp"

#include <algorithm>
#include <cmath>
#include <map>
#include <tuple>
#include <utility>

namespace svp::vision {
namespace {

constexpr std::string_view kShotKeyframeInputKind = "shot_keyframe";

}  // namespace

std::optional<std::vector<float>> aggregate_scene_visual(std::vector<SceneMemberKeyframe> members) {
  if (members.empty()) {
    return std::nullopt;
  }
  const std::size_t dimension = members.front().vector.size();
  for (const SceneMemberKeyframe& member : members) {
    if (member.vector.size() != dimension) {
      return std::nullopt;
    }
  }
  if (members.size() == 1) {
    return std::vector<float>(members.front().vector.begin(), members.front().vector.end());
  }
  std::sort(members.begin(), members.end(),
            [](const SceneMemberKeyframe& left, const SceneMemberKeyframe& right) {
              return std::tie(left.sample_time_us, left.shot_id) <
                     std::tie(right.sample_time_us, right.shot_id);
            });
  std::vector<double> sum(dimension, 0.0);
  for (const SceneMemberKeyframe& member : members) {
    for (std::size_t index = 0; index < dimension; ++index) {
      sum[index] += static_cast<double>(member.vector[index]);
    }
  }
  double norm_squared = 0.0;
  for (const double value : sum) {
    norm_squared += value * value;
  }
  const double norm = std::sqrt(norm_squared);
  if (!std::isfinite(norm) || norm == 0.0) {
    return std::nullopt;
  }
  std::vector<float> aggregate(dimension);
  for (std::size_t index = 0; index < dimension; ++index) {
    aggregate[index] = static_cast<float>(sum[index] / norm);
  }
  return aggregate;
}

SceneVisualEmbeddings embed_scene_visuals(std::span<const SceneVisualSource> scenes,
                                          std::span<const ProducedEmbedding> keyframes) {
  std::map<std::string, const ProducedEmbedding*, std::less<>> keyframe_by_shot;
  for (const ProducedEmbedding& keyframe : keyframes) {
    if (keyframe.input_kind == kShotKeyframeInputKind) {
      keyframe_by_shot.emplace(keyframe.input_ref, &keyframe);
    }
  }

  SceneVisualEmbeddings result;
  std::size_t uncovered = 0;
  const auto leave_uncovered = [&](const SceneVisualSource& scene, const std::string& cause) {
    if (uncovered++ == 0) {
      result.blocker = "scene " + scene.scene_id + " has no visual embedding: " + cause;
    }
  };
  for (const SceneVisualSource& scene : scenes) {
    if (scene.shot_ids.empty()) {
      leave_uncovered(scene, "it has no member shots");
      continue;
    }
    std::vector<SceneMemberKeyframe> members;
    std::string set_id;
    std::string cause;
    for (const std::string& shot_id : scene.shot_ids) {
      const auto keyframe = keyframe_by_shot.find(shot_id);
      if (keyframe == keyframe_by_shot.end()) {
        cause = "member shot " + shot_id + " has no keyframe vector";
        break;
      }
      if (!set_id.empty() && keyframe->second->set_id != set_id) {
        cause = "its member keyframe vectors are in different embedding sets";
        break;
      }
      set_id = keyframe->second->set_id;
      members.push_back({.shot_id = shot_id,
                         .sample_time_us = keyframe->second->sample_time_us,
                         .vector = keyframe->second->vector});
    }
    if (!cause.empty()) {
      leave_uncovered(scene, cause);
      continue;
    }
    std::optional<std::vector<float>> aggregate = aggregate_scene_visual(std::move(members));
    if (!aggregate.has_value()) {
      leave_uncovered(scene, "its member keyframe vectors sum to no direction");
      continue;
    }
    result.embeddings.push_back({.source_id = scene.scene_id,
                                 .set_id = set_id,
                                 .input_kind = std::string(kSceneVisualInputKind),
                                 .input_ref = scene.scene_id,
                                 .source_order = scene.source_order,
                                 .start_us = scene.start_us,
                                 .end_us = scene.end_us,
                                 .vector = std::move(*aggregate)});
  }
  if (uncovered > 1) {
    result.blocker += " (" + std::to_string(uncovered - 1) + " more scenes have none)";
  }
  return result;
}

}  // namespace svp::vision
