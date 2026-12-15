#pragma once

// Owned by Wave 2 area A (transcript chunks).
//
// The embedding join unit for transcript_chunk vectors, one per window of the
// transcript chunk policy (RC2 §16.2.5) over the staged transcript. Each
// chunk's rendered text is embedded as a search document through the shared
// text path (svp::vision::embed_search_documents), dispatched under the
// producer `transcript_chunk` in a --distributed build. The chunk records,
// with their embedding_ref, are staged once the vectors are committed
// (transcript_chunk_embedding_references.hpp).
//
// A transcript whose ASR did not complete plans zero chunks, and validation
// reports its chunk coverage as missing (RC2 §16.2.3 rule 3). A completed
// empty transcript also has zero chunks, which is full coverage. Neither
// needs the model.

#include "embedding_categories/embedding_category_producer.hpp"

#include "svp/vision/embedding_generation.hpp"
#include "svp/vision/text_embedding_work.hpp"

#include <filesystem>

namespace svp::builder {

[[nodiscard]] EmbeddingCategoryProducer transcript_chunk_embedding_producer();

// The staged transcript's chunk vectors and their text set, embedded under
// `request` with its producer set to transcript_chunk. A model that cannot be
// used or a chunk whose inference fails leaves no vectors and sets blocker; a
// blocked transcript has no chunks to embed and sets none. Throws
// svp::package::TranscriptChunkPolicyError for a malformed word stream of a
// completed transcript, std::runtime_error for unreadable
// transcript files, and svp::vision::DispatchedWorkError when dispatched work
// cannot be delivered.
[[nodiscard]] svp::vision::EmbeddingGenerationResult embed_transcript_chunks(
    const std::filesystem::path& staging_dir, svp::vision::SearchDocumentEmbeddingRequest request);

}  // namespace svp::builder
