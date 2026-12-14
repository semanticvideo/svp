#include "verified_block_stream.hpp"

#include "index_record_fields.hpp"
#include "svp/blocks/block_payload.hpp"

#include <stdexcept>

namespace svp::package {

VerifiedBlockStream::VerifiedBlockStream(const std::filesystem::path& path,
                                         svp::blocks::BlockType block_type)
    : path_(path), file_(path, std::ios::binary) {
  if (!file_) {
    throw std::runtime_error("cannot read " + path.string());
  }
  svp::blocks::ParseOptions options;
  options.required_block_type = block_type;
  options.verify_hashes = true;
  // A payload is decompressed, and its size checked, only when a caller
  // reads it, so the parse does not decompress every block.
  options.verify_zstd_decompression = false;
  options.allow_empty = true;
  const auto result = svp::blocks::parse_block_stream(
      std::filesystem::file_size(path), options,
      [this](std::byte* output, std::size_t byte_count, std::string& error) {
        file_.read(reinterpret_cast<char*>(output), static_cast<std::streamsize>(byte_count));
        if (file_.gcount() != static_cast<std::streamsize>(byte_count)) {
          error = "unexpected end of " + path_.string();
          return false;
        }
        return true;
      });
  if (!result.issues.empty()) {
    throw std::runtime_error(path.string() + " block at offset " +
                             std::to_string(result.issues.front().offset) +
                             " is invalid: " + result.issues.front().message);
  }
  for (const svp::blocks::BlockHeaderV1& header : result.blocks) {
    headers_.emplace(header.offset, header);
  }
}

const svp::blocks::BlockHeaderV1& VerifiedBlockStream::header_for(const nlohmann::json& record,
                                                                  const std::string& name) const {
  const std::uint64_t block_offset = require_record_count(record, "block_offset", name);
  const auto found = headers_.find(block_offset);
  if (found == headers_.end()) {
    fail_index_record(name, "references no block at offset " + std::to_string(block_offset));
  }
  const svp::blocks::BlockHeaderV1& header = found->second;
  const bool locators_match =
      require_record_count(record, "block_length", name) ==
          header.header_size + header.compressed_size &&
      require_record_count(record, "payload_offset", name) == header.offset + header.header_size &&
      require_record_count(record, "uncompressed_size", name) == header.uncompressed_size &&
      require_record_count(record, "compressed_size", name) == header.compressed_size;
  if (!locators_match) {
    fail_index_record(name, "has block locators that differ from its block header");
  }
  if (require_record_string(record, "payload_blake3", name) !=
          lower_hex_digest(header.payload_blake3) ||
      require_record_string(record, "block_blake3", name) != lower_hex_digest(header.header_blake3)) {
    fail_index_record(name, "has block digests that differ from its block header");
  }
  return header;
}

std::vector<std::byte> VerifiedBlockStream::payload(const svp::blocks::BlockHeaderV1& header,
                                                    const std::string& name) {
  std::vector<std::byte> compressed(header.compressed_size);
  file_.clear();
  file_.seekg(static_cast<std::streamoff>(header.offset + header.header_size));
  file_.read(reinterpret_cast<char*>(compressed.data()),
             static_cast<std::streamsize>(compressed.size()));
  if (file_.gcount() != static_cast<std::streamsize>(compressed.size())) {
    fail_index_record(name, "references a block payload past the end of " + path_.string());
  }
  return svp::blocks::decompress_block_payload(compressed.data(), header.compressed_size,
                                               header.uncompressed_size);
}

}  // namespace svp::package
