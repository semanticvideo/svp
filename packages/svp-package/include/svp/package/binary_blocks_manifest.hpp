#pragma once

// The canonical block manifest of RC2 §17.6, whose BLAKE3 is the index
// manifest's `created_from.binary_blocks_manifest_blake3`. It is computed in
// memory from the committed block index records; no binary_blocks_manifest
// file is ever written.

#include "svp/package/embedding_block_writer.hpp"

#include <nlohmann/json.hpp>

#include <array>
#include <span>
#include <string>
#include <string_view>

namespace svp::package {

inline constexpr std::string_view kDepthIndexRecordPath = "spatial/depth.index.jsonl";
inline constexpr std::string_view kMaskIndexRecordPath = "spatial/masks.index.jsonl";

// The committed block index records the manifest is built from (§17.6 item 1).
// Their distinct blocks are also exactly the rows of the binary_blocks table.
inline constexpr std::array<std::string_view, 3> kBlockIndexRecordPaths{
    kDepthIndexRecordPath,
    kMaskIndexRecordPath,
    kEmbeddingIndexPath,
};

// The canonical manifest bytes for `records`, block index records of any of
// kBlockIndexRecordPaths:
// - one entry per distinct (block_file, block_offset), with exactly the keys
//   block_file, block_offset, block_length, payload_offset,
//   uncompressed_size, compressed_size, payload_blake3 and block_blake3,
//   taken from the record;
// - each entry canonical JSON (keys in byte order, no insignificant
//   whitespace) followed by one line feed;
// - entries ordered by block_file in byte order, then block_offset.
// No records give empty bytes. Throws std::invalid_argument when a record
// lacks one of those keys, has a digest that is not 64 lowercase hexadecimal
// characters, or disagrees with another record of the same block.
[[nodiscard]] std::string canonical_binary_blocks_manifest(
    std::span<const nlohmann::json> records);

}  // namespace svp::package
