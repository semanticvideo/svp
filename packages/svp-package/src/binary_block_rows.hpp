#pragma once

// Rows of the RC2 §17.3 binary_blocks lookup table. Locators, extents, dtype,
// frame range and digests come from the verified block header; block_id,
// block_type, block_file and the row times come from the caller.

#include "index_row_insert.hpp"
#include "svp/blocks/block_stream.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

struct sqlite3;

namespace svp::package {

struct BinaryBlockTimes {
  std::optional<std::int64_t> start_us;
  std::optional<std::int64_t> end_us;
};

class BinaryBlockRows {
 public:
  explicit BinaryBlockRows(sqlite3& database);

  // Writes one row for `header`'s block. A non-frame header (RC2 §14.5:
  // start_frame UINT64_MAX, frame_count 0) has NULL frame columns, because
  // the sentinel has no SQLite INTEGER value. Throws std::runtime_error when
  // the row cannot be written.
  void add(const std::string& block_id, std::string_view block_type, std::string_view block_file,
           const svp::blocks::BlockHeaderV1& header, BinaryBlockTimes times);

 private:
  IndexRowInsert insert_;
};

}  // namespace svp::package
