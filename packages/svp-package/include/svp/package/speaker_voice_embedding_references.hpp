#pragma once

// Owned by Wave 2 area E (#223 speaker voice).
//
// Applies the owning references of committed speaker_voice and speaker_voice_observation
// vectors to their source records (RC2 §16.2.3 rule 6), through the shared
// embedding_reference_writer.hpp. The package embedding join calls it once
// every vector is committed: each speaker_voice row sets embedding_ref on its
// speaker in transcript/speakers.jsonl, and each speaker_voice_observation
// row on its record in transcript/speaker_voice_observations.jsonl.
//
// Both files change or neither does: when the second rewrite fails, the
// first file's earlier bytes are restored before the error propagates.

#include "svp/vision/embedding_generation.hpp"

#include <filesystem>
#include <span>

namespace svp::package {

// `committed` holds every vector the join committed, of every category.
void apply_speaker_voice_embedding_references(const std::filesystem::path& staging_dir,
                                              std::span<const svp::vision::ProducedEmbedding> committed);

}  // namespace svp::package
