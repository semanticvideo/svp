#pragma once

// binary_blocks rows of the depth and mask block streams (RC2 §17.3, §17.6
// item 1): one row per distinct block referenced by the committed
// spatial/depth.index.jsonl and spatial/masks.index.jsonl records, so the
// table holds the same block set as the canonical block manifest.
//
// - block_id is the ID of the record that references the block; when several
//   records reference one block, the smallest ID in byte order.
// - Locators, extents, dtype, frame range and digests come from the verified
//   header, after every referencing record is checked against it.
// - start_us and end_us are the header's times; the header's -1 sentinel for
//   a block that is not time-bound (§14.5) is stored as NULL.

#include <cstddef>
#include <filesystem>

struct sqlite3;

namespace svp::package {

// Throws std::runtime_error when a committed record is malformed, names
// another block file, or does not match its verified block header.
std::size_t write_spatial_block_rows(sqlite3& database, const std::filesystem::path& staging_dir);

}  // namespace svp::package
