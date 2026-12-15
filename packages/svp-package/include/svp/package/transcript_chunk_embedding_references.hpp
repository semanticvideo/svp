#pragma once

// Owned by Wave 2 area A (transcript chunks).
//
// Applies the owning references of committed transcript_chunk vectors (RC2
// §16.2.3 rule 6, §16.2.5 item 8). The package embedding join calls it once
// every vector is committed.
//
// A chunk record exists only to be embedded, so the chunk records are staged
// here, after the commit, each already carrying its embedding_ref
// (transcript_chunk_records.hpp): no owner file is rewritten, so a failure
// leaves no partly referenced file behind, and a build whose chunk category
// is omitted by request never stages one.

#include "svp/vision/embedding_generation.hpp"

#include <filesystem>
#include <span>

namespace svp::package {

// `committed` holds every vector the join committed, of every category.
// Stages transcript/chunks.jsonl for the staged transcript's chunks. Throws
// EmbeddingReferenceError, staging nothing, when the committed
// transcript_chunk vectors are not exactly one per chunk; throws
// TranscriptChunkPolicyError or std::runtime_error as
// plan_staged_transcript_chunks does, and std::runtime_error when the file
// cannot be written.
void apply_transcript_chunk_embedding_references(const std::filesystem::path& staging_dir,
                                                 std::span<const svp::vision::ProducedEmbedding> committed);

}  // namespace svp::package
