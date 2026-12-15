#pragma once

// The records of provenance/model_hashes.jsonl (embedding_model_hashes.hpp)
// for the two models face capture ran (RC2 §18.4 rule 4).

#include <nlohmann/json.hpp>

#include <filesystem>
#include <vector>

namespace svp::builder {

// The detector's and then the matcher's, as the face capture processor record
// in staging names them; none when the package has no such record. Throws
// EmbeddingModelHashError when the model lock or the cache does not have them.
[[nodiscard]] std::vector<nlohmann::json> face_model_hash_records(
    const std::filesystem::path& staging_dir, const std::filesystem::path& model_cache_dir);

}  // namespace svp::builder
