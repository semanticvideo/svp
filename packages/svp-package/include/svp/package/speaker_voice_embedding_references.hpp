#pragma once

// Owned by Wave 2 area E (#223 speaker voice).
//
// Applies the owning references of committed speaker_voice and speaker_voice_observation
// vectors to their source records (RC2 §16.2.3 rule 6), through the shared
// embedding_reference_writer.hpp. The package embedding join calls it once
// every vector is committed.
//
// Today it sets nothing: no voice vectors are produced, and the #223 plan
// has the audio task write speaker and observation references itself.

#include "svp/vision/embedding_generation.hpp"

#include <filesystem>
#include <span>

namespace svp::package {

// `committed` holds every vector the join committed, of every category.
void apply_speaker_voice_embedding_references(const std::filesystem::path& staging_dir,
                                              std::span<const svp::vision::ProducedEmbedding> committed);

}  // namespace svp::package
