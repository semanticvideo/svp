#pragma once

// What the embedding join's units share on this Mac while they run at once
// (embedding_unit_runs.hpp): the one text model, and the turn to run a model.

#include "svp/vision/text_embedding_work.hpp"

#include <mutex>
#include <optional>

namespace svp::builder {

class EmbeddingJoinShared {
 public:
  // Held for each inference a unit runs on this Mac itself, where that
  // inference happens (embed_search_documents, embed_entity_crop_batch), so
  // units running at once never run two models at once, and the join uses the
  // CPUs one model's thread counts allow. That includes the items a
  // dispatcher declined or failed. Work a dispatcher does is not held: its
  // slots are sized from this Mac's measured capacity.
  [[nodiscard]] std::mutex& inference() { return inference_; }

  // The text model `request` names, loaded on the first call. The text units
  // run one after another and all make the same request
  // (embedding_join_text_request.hpp), so one load serves them.
  [[nodiscard]] const svp::vision::TextEmbeddingModelLoad& text_model(
      const svp::vision::SearchDocumentEmbeddingRequest& request) {
    if (!text_model_) {
      text_model_ = svp::vision::load_text_embedding_model(request);
    }
    return *text_model_;
  }

  // Frees the text model once the last text unit has run.
  void release_text_model() { text_model_.reset(); }

 private:
  std::mutex inference_;
  std::optional<svp::vision::TextEmbeddingModelLoad> text_model_;
};

}  // namespace svp::builder
