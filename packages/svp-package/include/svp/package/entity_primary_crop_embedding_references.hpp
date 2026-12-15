#pragma once

// Owned by Wave 2 area C (entity primary crops).
//
// The owning references of committed entity_primary_crop vectors (RC2
// §16.2.7 item 6): each entity's primary_embedding_ref names its crop row.
// The package embedding join applies them once every vector is committed,
// through the shared embedding_reference_writer.hpp, which replaces
// entities/entities.jsonl in one rename or leaves it unchanged.

#include "svp/vision/embedding_generation.hpp"

#include <filesystem>
#include <span>
#include <string_view>

namespace svp::package {

inline constexpr std::string_view kEntitiesEntry = "entities/entities.jsonl";
inline constexpr std::string_view kEntityPrimaryEmbeddingRefField = "primary_embedding_ref";

// `committed` holds every vector the join committed, of every category; only
// the entity_primary_crop rows set references. Throws EmbeddingReferenceError.
void apply_entity_primary_crop_embedding_references(const std::filesystem::path& staging_dir,
                                                    std::span<const svp::vision::ProducedEmbedding> committed);

// Rolls back the references an earlier, failed join attempt applied: removes
// primary_embedding_ref from every entity record, replacing the file in one
// rename. A file without one is left untouched. Throws
// EmbeddingReferenceError when the file cannot be read or replaced.
void remove_entity_primary_crop_embedding_references(const std::filesystem::path& staging_dir);

}  // namespace svp::package
