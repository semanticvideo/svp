#pragma once

// Owned by Wave 2 area B (scenes and shot coverage).
//
// scene_transcript_window embeddings (RC2 §16.2.6 item 1): each scene's
// rendered transcript window (svp/package/scene_transcript_window_policy.hpp
// selects and renders it) embedded as a search document through the shared
// text path (text_embedding_work.hpp), dispatched under this kind's producer
// identity. The row's interval is the whole scene interval.

#include "svp/vision/embedding_generation.hpp"
#include "svp/vision/text_embedding_work.hpp"

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace svp::vision {

// RC2 §16.2.2 input kind of a scene's transcript window embedding; also the
// producer identity its dispatched text work is named by.
inline constexpr std::string_view kSceneTranscriptWindowInputKind = "scene_transcript_window";

// One scene whose window has observed text.
struct SceneTranscriptWindowInput {
  std::string scene_id;
  // The scene's position in timeline/scenes.jsonl.
  std::uint64_t source_order = 0;
  std::int64_t start_us = 0;
  std::int64_t end_us = 0;
  // The rendered window, before the search_document prefix.
  std::string text;
};

struct SceneTextEmbeddings {
  // The text set, when at least one window was embedded.
  std::optional<ProducedEmbeddingSet> set;
  // One row per embedded window, in window order.
  std::vector<ProducedEmbedding> embeddings;
  // Why some window has no row: the model could not be loaded, or the first
  // window whose inference failed. Empty when every window has a row.
  std::string blocker;
};

// Embeds every window. `request.producer` is replaced by this kind's
// producer identity. A model that cannot be loaded leaves every window
// without a row; a window whose inference fails is left without one. The
// join's coverage check then fails the build (RC2 §16.2.6 item 1). Throws
// DispatchedWorkError when dispatched work cannot be delivered.
[[nodiscard]] SceneTextEmbeddings embed_scene_transcript_windows(
    SearchDocumentEmbeddingRequest request, std::span<const SceneTranscriptWindowInput> windows);

}  // namespace svp::vision
