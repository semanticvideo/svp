#pragma once

// A committed SVP block stream (RC2 §14.5) whose headers are parsed and whose
// header and payload digests are verified before any index row references
// one of its blocks.

#include "svp/blocks/block_stream.hpp"

#include <nlohmann/json.hpp>

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <map>
#include <string>
#include <vector>

namespace svp::package {

class VerifiedBlockStream {
 public:
  // Parses every block of `path`, which must all be of `block_type`. Throws
  // std::runtime_error when the stream cannot be read or any block is invalid.
  VerifiedBlockStream(const std::filesystem::path& path, svp::blocks::BlockType block_type);

  // The verified header of the block `record` references, after checking
  // the record's block_offset, block_length, payload_offset,
  // uncompressed_size, compressed_size, payload_blake3 and block_blake3
  // against it. Throws std::runtime_error naming `name` on any mismatch.
  [[nodiscard]] const svp::blocks::BlockHeaderV1& header_for(const nlohmann::json& record,
                                                            const std::string& name) const;

  // The decompressed payload of `header`'s block.
  [[nodiscard]] std::vector<std::byte> payload(const svp::blocks::BlockHeaderV1& header,
                                               const std::string& name);

 private:
  std::filesystem::path path_;
  std::ifstream file_;
  std::map<std::uint64_t, svp::blocks::BlockHeaderV1> headers_;
};

}  // namespace svp::package
