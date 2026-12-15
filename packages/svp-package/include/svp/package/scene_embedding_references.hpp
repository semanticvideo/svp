#pragma once

// Owned by Wave 2 area B (scenes and shot coverage).
//
// Applies the owning references of committed scene_transcript_window and scene_visual
// vectors to their source records (RC2 §16.2.3 rule 6), through the shared
// embedding_reference_writer.hpp. The package embedding join calls it once
// every vector is committed.
//
// Today it sets nothing: no scene vectors are produced.

#include "svp/vision/embedding_generation.hpp"

#include <filesystem>
#include <span>

namespace svp::package {

// `committed` holds every vector the join committed, of every category.
void apply_scene_embedding_references(const std::filesystem::path& staging_dir,
                                      std::span<const svp::vision::ProducedEmbedding> committed);

}  // namespace svp::package
