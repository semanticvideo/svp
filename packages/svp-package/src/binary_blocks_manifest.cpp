#include "svp/package/binary_blocks_manifest.hpp"

#include <algorithm>
#include <cstdint>
#include <map>
#include <stdexcept>
#include <utility>

namespace svp::package {
namespace {

constexpr std::array<std::string_view, 5> kIntegerKeys{
    "block_offset", "block_length", "payload_offset", "uncompressed_size", "compressed_size",
};
constexpr std::array<std::string_view, 2> kDigestKeys{"payload_blake3", "block_blake3"};
constexpr std::string_view kBlockFileKey = "block_file";
// RC2 §17.6 item 2: a BLAKE3 digest as 64 lowercase hexadecimal characters.
constexpr std::size_t kDigestHexLength = 64;

std::string record_name(const nlohmann::json& record) {
  const auto id = record.find("id");
  return id != record.end() && id->is_string() ? "block record '" + id->get<std::string>() + "'"
                                                : std::string("block record");
}

bool is_lower_hex_digest(const std::string& value) {
  return value.size() == kDigestHexLength &&
         std::all_of(value.begin(), value.end(), [](char character) {
           return (character >= '0' && character <= '9') || (character >= 'a' && character <= 'f');
         });
}

nlohmann::json manifest_entry(const nlohmann::json& record) {
  nlohmann::json entry = nlohmann::json::object();
  const auto block_file = record.find(kBlockFileKey);
  if (block_file == record.end() || !block_file->is_string() ||
      block_file->get<std::string>().empty()) {
    throw std::invalid_argument(record_name(record) + " has no block_file");
  }
  entry[kBlockFileKey] = *block_file;
  for (const std::string_view key : kIntegerKeys) {
    const auto value = record.find(key);
    if (value == record.end() || !value->is_number_integer() ||
        (!value->is_number_unsigned() && value->get<std::int64_t>() < 0)) {
      throw std::invalid_argument(record_name(record) + " has no " + std::string(key));
    }
    entry[key] = value->get<std::uint64_t>();
  }
  for (const std::string_view key : kDigestKeys) {
    const auto value = record.find(key);
    if (value == record.end() || !value->is_string() ||
        !is_lower_hex_digest(value->get<std::string>())) {
      throw std::invalid_argument(record_name(record) + " has no hexadecimal " +
                                  std::string(key));
    }
    entry[key] = *value;
  }
  return entry;
}

}  // namespace

std::string canonical_binary_blocks_manifest(std::span<const nlohmann::json> records) {
  // std::string orders by unsigned byte value, so the map is in manifest order.
  std::map<std::pair<std::string, std::uint64_t>, nlohmann::json> entries;
  for (const nlohmann::json& record : records) {
    nlohmann::json entry = manifest_entry(record);
    std::pair<std::string, std::uint64_t> key{entry[kBlockFileKey].get<std::string>(),
                                              entry["block_offset"].get<std::uint64_t>()};
    const auto [existing, inserted] = entries.emplace(std::move(key), entry);
    if (!inserted && existing->second != entry) {
      throw std::invalid_argument(record_name(record) +
                                  " disagrees with another record of the same block");
    }
  }
  std::string bytes;
  for (const auto& [key, entry] : entries) {
    bytes += entry.dump();
    bytes += '\n';
  }
  return bytes;
}

}  // namespace svp::package
