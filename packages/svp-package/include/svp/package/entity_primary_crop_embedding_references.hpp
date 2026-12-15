#pragma once

// Owned by Wave 2 area C (entity primary crops).
//
// Applies the owning references of committed entity_primary_crop
// vectors to their source records (RC2 §16.2.3 rule 6), through the shared
// embedding_reference_writer.hpp. The package embedding join calls it once
// every vector is committed.
//
// Today it sets nothing: no entity crop vectors are produced.

#include "svp/vision/embedding_generation.hpp"

#include <filesystem>
#include <span>

namespace svp::package {

// `committed` holds every vector the join committed, of every category.
void apply_entity_primary_crop_embedding_references(const std::filesystem::path& staging_dir,
                                                    std::span<const svp::vision::ProducedEmbedding> committed);

}  // namespace svp::package
