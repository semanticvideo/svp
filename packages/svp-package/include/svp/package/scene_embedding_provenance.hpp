#pragma once

// Owned by Wave 2 area B (scenes and shot coverage).
//
// What the scene embedding processor records in provenance/processors.jsonl
// about empty transcript windows (RC2 §16.2.6 item 1), shared by the builder,
// which writes it, and the validator, which compares it with the windows it
// recomputes.

#include "svp/package/scene_transcript_window_policy.hpp"

#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace svp::package {

inline constexpr std::string_view kSceneEmbeddingProcessorId = "proc_scene_embedding_0001";

// The record's field: the ID of every scene whose window in a completed
// transcript has no words, in timeline/scenes.jsonl order; an empty array
// when every window has some. The field is absent when the transcript is not
// completed, which cannot establish that a window is empty.
inline constexpr std::string_view kEmptyTranscriptWindowSceneIdsField =
    "empty_transcript_window_scene_ids";

// The field's value for the windows of a completed transcript.
[[nodiscard]] inline std::vector<std::string> empty_transcript_window_scene_ids(
    std::span<const SceneTranscriptWindow> windows) {
  std::vector<std::string> ids;
  for (const SceneTranscriptWindow& window : windows) {
    if (!window.has_text) {
      ids.push_back(window.scene_id);
    }
  }
  return ids;
}

}  // namespace svp::package
