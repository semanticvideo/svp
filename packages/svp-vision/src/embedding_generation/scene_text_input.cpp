// Owned by Wave 2 area B (scenes and shot coverage): scene transcript window
// embeddings (RC2 §16.2.6 item 1).
#include "svp/vision/scene_text_input.hpp"

#include <utility>

namespace svp::vision {

SceneTextEmbeddings embed_scene_transcript_windows(
    SearchDocumentEmbeddingRequest request, std::span<const SceneTranscriptWindowInput> windows) {
  SceneTextEmbeddings result;
  if (windows.empty()) {
    return result;
  }
  request.producer = std::string(kSceneTranscriptWindowInputKind);
  std::vector<TextEmbeddingItem> items;
  items.reserve(windows.size());
  for (const SceneTranscriptWindowInput& window : windows) {
    items.push_back({.id = window.scene_id, .text = window.text});
  }
  SearchDocumentEmbeddings embedded = embed_search_documents(request, items);
  if (!embedded.blocker.empty() || !embedded.model.has_value()) {
    result.blocker = embedded.blocker.empty() ? "the text model was not loaded" : embedded.blocker;
    return result;
  }
  const ProducedEmbeddingSet set = text_embedding_set(*embedded.model, request.embedding_dim);
  for (std::size_t index = 0; index < windows.size() && index < embedded.outcomes.size(); ++index) {
    TextEmbeddingOutcome& outcome = embedded.outcomes[index];
    if (!outcome.error.empty()) {
      if (result.blocker.empty()) {
        result.blocker = outcome.error;
      }
      continue;
    }
    const SceneTranscriptWindowInput& window = windows[index];
    result.embeddings.push_back({.source_id = window.scene_id,
                                 .set_id = set.id,
                                 .input_kind = std::string(kSceneTranscriptWindowInputKind),
                                 .input_ref = window.scene_id,
                                 .source_order = window.source_order,
                                 .start_us = window.start_us,
                                 .end_us = window.end_us,
                                 .vector = std::move(outcome.vector)});
  }
  if (!result.embeddings.empty()) {
    result.set = set;
  }
  return result;
}

}  // namespace svp::vision
