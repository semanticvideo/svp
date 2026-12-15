#include "binary_block_rows.hpp"

#include "index_record_fields.hpp"

#include <limits>

namespace svp::package {
namespace {

// RC2 §14.5: the start_frame of a block that represents no frame.
constexpr std::uint64_t kNonFrameStart = std::numeric_limits<std::uint64_t>::max();

}  // namespace

BinaryBlockRows::BinaryBlockRows(sqlite3& database)
    : insert_(database,
              "INSERT INTO binary_blocks (block_id, block_type, block_file, block_offset, "
              "block_length, payload_offset, uncompressed_size, compressed_size, extent_0, "
              "extent_1, extent_2, dtype, start_frame, frame_count, start_us, end_us, "
              "payload_blake3, header_blake3, block_blake3) "
              "VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)") {}

void BinaryBlockRows::add(const std::string& block_id, std::string_view block_type,
                          std::string_view block_file, const svp::blocks::BlockHeaderV1& header,
                          BinaryBlockTimes times) {
  const std::string name = "block '" + block_id + "'";
  const bool non_frame = header.start_frame == kNonFrameStart;
  const std::string header_digest = lower_hex_digest(header.header_blake3);
  insert_.text(block_id)
      .text(block_type)
      .text(block_file)
      .integer(sqlite_block_integer(header.offset, name))
      .integer(sqlite_block_integer(header.header_size + header.compressed_size, name))
      .integer(sqlite_block_integer(header.offset + header.header_size, name))
      .integer(sqlite_block_integer(header.uncompressed_size, name))
      .integer(sqlite_block_integer(header.compressed_size, name))
      .integer(header.extent_0)
      .integer(header.extent_1)
      .integer(header.extent_2)
      .integer(header.dtype)
      .optional_integer(non_frame ? std::nullopt
                                  : std::optional(sqlite_block_integer(header.start_frame, name)))
      .optional_integer(non_frame ? std::nullopt
                                  : std::optional(sqlite_block_integer(header.frame_count, name)))
      .optional_integer(times.start_us)
      .optional_integer(times.end_us)
      .text(lower_hex_digest(header.payload_blake3))
      .text(header_digest)
      .text(header_digest)
      .run(name);
}

}  // namespace svp::package
