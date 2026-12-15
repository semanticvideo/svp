#include "vision_embedding_commit.hpp"

#include "svp/package/embedding_input_kind.hpp"
#include "svp/package/embedding_record_id.hpp"

#include <stdexcept>
#include <string>

namespace svp::package::detail {

EmbeddingCommitSummary commit_produced_embeddings(
    const std::filesystem::path& staging_dir,
    const svp::vision::EmbeddingGenerationResult& produced) {
  EmbeddingBlockWriter writer(staging_dir);
  for (const svp::vision::ProducedEmbeddingSet& set : produced.sets) {
    writer.declare_set({.id = set.id,
                        .modality = set.modality,
                        .model_id = set.model_id,
                        .model_bundle_id = set.model_bundle_id,
                        .model_blake3 = set.model_blake3,
                        .model_file_blake3 = set.model_file_blake3,
                        .preprocessing_id = set.preprocessing_id,
                        .source_slug = set.source_slug,
                        .dimension = set.dimension});
  }
  for (const svp::vision::ProducedEmbedding& embedding : produced.embeddings) {
    const std::optional<EmbeddingInputKind> kind =
        parse_embedding_input_kind(embedding.input_kind);
    if (!kind.has_value()) {
      throw EmbeddingWriteError("embedding of '" + embedding.source_id +
                                "' has unknown input kind '" + embedding.input_kind + "'");
    }
    std::string id;
    try {
      id = embedding_record_id(*kind, embedding.source_id);
    } catch (const std::invalid_argument& e) {
      throw EmbeddingWriteError(e.what());
    }
    EmbeddingTime time = EmbeddingInterval{.start_us = embedding.start_us,
                                           .end_us = embedding.end_us};
    if (embedding_input_kind_is_point(*kind)) {
      time = EmbeddingSample{.sample_time_us = embedding.sample_time_us,
                             .source_frame_ref = embedding.source_frame_ref};
    }
    writer.add({.id = std::move(id),
                .set_id = embedding.set_id,
                .input_kind = *kind,
                .input_ref = embedding.input_ref,
                .source_order = embedding.source_order,
                .time = std::move(time),
                .locators = embedding.locators},
               embedding.vector);
  }
  return writer.commit();
}

}  // namespace svp::package::detail
