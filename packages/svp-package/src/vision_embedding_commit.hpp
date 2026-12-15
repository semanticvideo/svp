#pragma once

// Hands the vision lane's produced sets and vectors (svp-vision producer) to
// the package's embedding block writer and commits embeddings/.

#include "svp/package/embedding_block_writer.hpp"
#include "svp/vision/embedding_generation.hpp"

#include <filesystem>

namespace svp::package::detail {

// Commits every produced set and vector; an empty result commits empty
// embedding files. Throws EmbeddingWriteError when a set, row or vector is
// rejected (an unknown input kind included) or a file cannot be written;
// embeddings/ is then left as it was.
EmbeddingCommitSummary commit_produced_embeddings(
    const std::filesystem::path& staging_dir,
    const svp::vision::EmbeddingGenerationResult& produced);

}  // namespace svp::package::detail
