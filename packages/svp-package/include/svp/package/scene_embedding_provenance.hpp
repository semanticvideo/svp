#pragma once

// Owned by Wave 2 area B (scenes and shot coverage).
//
// How this builder's scene embedding processor records empty transcript
// windows in provenance/processors.jsonl: the one owner of the processor ID
// and field name the builder writes and the validator looks for.
//
// RC2 §16.2.6 item 1 requires provenance to record an empty window but fixes
// no processor ID, field name or order, so this shape is the reference
// builder's own. A package that records it another way is conforming; the
// validator checks only a record with both this ID and this field.

#include "svp/package/scene_transcript_window_policy.hpp"

#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace svp::package {

inline constexpr std::string_view kSceneEmbeddingProcessorId = "proc_scene_embedding_0001";

// The record's field: the ID of every scene whose window in a completed
// transcript has no words; an empty array when every window has some. The
// builder writes them in timeline/scenes.jsonl order, which carries no
// meaning. The field is absent when the transcript is not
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
