#pragma once

// Honest placeholders the vision lane writes when a spatial model stage did
// not run (see spatial_embedding_placeholders.hpp for the file contract), and
// the processor record of an embedding stage that had no model runtime.
// Embeddings have no placeholder files: the package embedding join commits
// only produced vectors.

#include <filesystem>
#include <nlohmann/json.hpp>

namespace svp::package::detail {

// Why the text embedding stage produced nothing without a model runtime.
inline constexpr const char* kNoModelRuntimeBlocker =
    "no model runtime is available in this build";

[[nodiscard]] nlohmann::json make_spatial_placeholder_processor();
[[nodiscard]] nlohmann::json make_embedding_not_run_processor();

// spatial/depth.index.jsonl and a zero-length spatial/depth.blocks.svpdz.
void write_depth_placeholder_files(const std::filesystem::path& staging_dir);
// Empty spatial/masks.index.jsonl and a zero-length masks block stream.
void write_mask_placeholder_files(const std::filesystem::path& staging_dir);

}  // namespace svp::package::detail
