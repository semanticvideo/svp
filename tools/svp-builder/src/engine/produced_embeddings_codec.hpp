#pragma once

// The vision lane's produced embeddings as task states, so the package
// embedding join can read what the embedding.text task inferred, in this
// process or from the recovery journal.
//
//   metadata  JSON {"blocker": s,
//                   "sets": [{id, modality, model_id, model_bundle_id,
//                             model_blake3, model_file_blake3,
//                             preprocessing_id, source_slug, dimension}...],
//                   "rows": [{source_id, set_id, input_kind, input_ref,
//                             source_order, start_us, end_us, sample_time_us,
//                             source_frame_ref, dimension}...]}
//   vectors   every row's vector in row order, little-endian float32, with
//             no padding: the sum of the rows' dimensions times four bytes.

#include "svp/vision/embedding_generation.hpp"

#include <nlohmann/json.hpp>

#include <cstddef>
#include <span>
#include <vector>

namespace svp::builder::engine {

struct ProducedEmbeddingStates {
  nlohmann::json metadata;
  std::vector<std::byte> vectors;
};

// Only the sets, rows, vectors and blocker cross; the decoded result's other
// fields keep their defaults.
[[nodiscard]] ProducedEmbeddingStates encode_produced_embeddings(
    const svp::vision::EmbeddingGenerationResult& produced);

// Throws std::runtime_error when the metadata is malformed or the vector
// bytes do not hold exactly the rows' dimensions.
[[nodiscard]] svp::vision::EmbeddingGenerationResult decode_produced_embeddings(
    const nlohmann::json& metadata, std::span<const std::byte> vectors);

}  // namespace svp::builder::engine
