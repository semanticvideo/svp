#pragma once

// Applies committed embedding references to their owning source records
// (RC2 §16.2.3 rule 6): sets a reference field, such as a scene's
// visual_embedding_ref or an entity's primary_embedding_ref, on the records
// of one staged JSONL file. Each category's reference application
// (scene_embedding_references.hpp, entity_primary_crop_embedding_references.hpp,
// ...) decides which references to set; this writer only rewrites the file.

#include <filesystem>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>

namespace svp::package {

// The `field` of the record whose ID is `owner_id` names `embedding_id`.
struct EmbeddingOwnerReference {
  std::string owner_id;
  std::string field;
  std::string embedding_id;
};

class EmbeddingReferenceError : public std::runtime_error {
 public:
  using std::runtime_error::runtime_error;
};

// Sets every reference on the records of staging_dir/entry, whose IDs are in
// `id_field`, and rewrites the file through a temporary file renamed into
// place. Records keep their order and every other field. No references
// leaves the file untouched. Throws EmbeddingReferenceError, leaving the file
// unchanged, for a reference whose owner names no record, two references to
// the same field of one owner, a line that is not a JSON object, or a file
// that cannot be read or written.
void write_embedding_references(const std::filesystem::path& staging_dir,
                                std::string_view entry,
                                std::string_view id_field,
                                std::span<const EmbeddingOwnerReference> references);

}  // namespace svp::package
