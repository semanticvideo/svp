#pragma once

// What decides a build's embeddings beyond its options: the resolved bundle
// of each embedding model and the version of every embedding policy the
// build applies. It is part of the build inputs digest, so a journal recorded
// with another model bundle or policy is refused on --resume instead of
// mixing vectors from two embedding spaces.
//
//   {"models": [{"model_id", "model_bundle_id", "bundle_blake3"} | null ...],
//    "policies": {"<policy>": "<its versioned ID>", ...}}
//
// The policies are the coverage record's schema, the preprocessing contract of
// every embedding set (RC2 §5.10), and the rules that choose what is embedded
// (RC2 §16.2.5-§16.2.8): transcript chunks, scene windows and aggregates,
// entity crops, speaker grouping and voice samples. A new or changed policy
// joins the list in embedding_build_identity.cpp.
//
// A model the cache's root model lock (model-lock.json) does not name is
// null: such a build has no vectors for that model, and its coverage check
// fails it.

#include <nlohmann/json.hpp>

#include <filesystem>

namespace svp::builder::engine {

[[nodiscard]] nlohmann::json describe_embedding_build_identity(
    const std::filesystem::path& model_cache_dir);

}  // namespace svp::builder::engine
