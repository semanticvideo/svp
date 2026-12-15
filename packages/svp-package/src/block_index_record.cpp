#include "svp/package/block_index_record.hpp"

#include "index_record_fields.hpp"

#include <array>
#include <cstdint>
#include <string>
#include <string_view>

namespace svp::package {
namespace {

bool has_count(const nlohmann::json& record, std::string_view key, std::uint64_t expected) {
  const auto field = record.find(key);
  if (field == record.end() || !field->is_number_integer()) {
    return false;
  }
  if (!field->is_number_unsigned() && field->get<std::int64_t>() < 0) {
    return false;
  }
  return field->get<std::uint64_t>() == expected;
}

bool has_digest(const nlohmann::json& record, std::string_view key,
                const std::array<std::uint8_t, 32>& expected) {
  const auto field = record.find(key);
  return field != record.end() && field->is_string() &&
         field->get_ref<const std::string&>() == lower_hex_digest(expected);
}

}  // namespace

BlockRecordAgreement compare_block_record(const nlohmann::json& record,
                                          const svp::blocks::BlockHeaderV1& header) {
  if (!record.is_object()) {
    return {};
  }
  return {
      .locators = has_count(record, "block_offset", header.offset) &&
                  has_count(record, "block_length", header.header_size + header.compressed_size) &&
                  has_count(record, "payload_offset", header.offset + header.header_size) &&
                  has_count(record, "uncompressed_size", header.uncompressed_size) &&
                  has_count(record, "compressed_size", header.compressed_size),
      .digests = has_digest(record, "payload_blake3", header.payload_blake3) &&
                 has_digest(record, "block_blake3", header.header_blake3),
  };
}

}  // namespace svp::package
