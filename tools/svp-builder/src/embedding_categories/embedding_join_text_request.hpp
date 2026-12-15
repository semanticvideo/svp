#pragma once

// How the embedding join's units embed text: the build's cached text model and
// thread counts, loaded once for all of them, the join's turn to run a model
// (embedding_join_shared.hpp), and the workers of a --distributed build when
// the join runs as its task. A unit adds its own producer name before it
// sends texts.

#include "embedding_categories/embedding_category_producer.hpp"
#include "embedding_categories/embedding_join_shared.hpp"
#include "engine/stage_task_environment.hpp"

#include "svp/vision/text_embedding_work.hpp"

namespace svp::builder {

[[nodiscard]] inline svp::vision::SearchDocumentEmbeddingRequest embedding_join_text_request(
    const EmbeddingJoinInputs& inputs) {
  svp::vision::SearchDocumentEmbeddingRequest request;
  request.model_cache_root = inputs.settings.model_cache_dir;
  request.threads = inputs.context.thread_plan.text_embedding;
  if (inputs.environment != nullptr && inputs.environment->vision_dispatch != nullptr) {
    request.dispatcher = inputs.environment->vision_dispatch->text_embeddings;
  }
  request.inference = &inputs.shared.inference();
  request.shared_model = [&shared = inputs.shared,
                          load = request]() -> const svp::vision::TextEmbeddingModelLoad& {
    return shared.text_model(load);
  };
  return request;
}

}  // namespace svp::builder
