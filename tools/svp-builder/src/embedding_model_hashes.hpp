#pragma once

// provenance/model_hashes.jsonl for the embedding models a package's
// embeddings came from (RC2 §18.1): one record per committed embedding set's
// bundle, in set order, which every embedding row's model fields equal
// (§5.10 item 3, §16.2.1 rule 1).
//
//   id               the bundle manifest's model_id
//   model_bundle_id  the bundle ID in the cache's root model lock
//   name, source_registry, source_slug, source_revision
//                    the bundle manifest's, each only when it records one
//   license          the bundle manifest's
//   blake3           the lock's digest of the bundle file with the role of the
//                    set's embedding contract in the reference model set
//   bundle_blake3    the lock's bundle digest
//
// Digests are lowercase hex, as the embedding sets carry them. The optional
// alternate_hashes member is left out: no bundle record carries one.
//
// The face capture models follow them (face_model_hashes.hpp).

#include "svp/models/model_lock.hpp"
#include "svp/vision/embedding_generation.hpp"

#include <nlohmann/json.hpp>

#include <filesystem>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace svp::builder {

inline constexpr std::string_view kModelHashesPath = "provenance/model_hashes.jsonl";

// A model's bundle is missing from the model lock or the cache, a set's embedding
// contract is not in the reference model set, or the lock's digests differ
// from the set's.
class EmbeddingModelHashError : public std::runtime_error {
 public:
  using std::runtime_error::runtime_error;
};

// The lock's entry for a bundle.
[[nodiscard]] const svp::models::ModelLockEntry& locked_model_bundle(
    const svp::models::ModelLock& lock, const std::string& model_bundle_id);

// The lock's digest of the bundle file with `role`.
[[nodiscard]] std::string locked_model_file_digest(const svp::models::ModelLockEntry& entry,
                                                   const std::string& role);

// One record of the file, for any model; `file_digest` becomes its blake3.
[[nodiscard]] nlohmann::json model_hash_record(const svp::models::ModelLockEntry& entry,
                                               const std::string& file_digest,
                                               const std::filesystem::path& model_cache_dir);

[[nodiscard]] std::vector<nlohmann::json> embedding_model_hash_records(
    std::span<const svp::vision::ProducedEmbeddingSet> sets,
    const std::filesystem::path& model_cache_dir);

// Throws std::runtime_error when the file cannot be written.
void write_model_hash_records(const std::filesystem::path& staging_dir,
                              std::span<const nlohmann::json> records);

}  // namespace svp::builder
