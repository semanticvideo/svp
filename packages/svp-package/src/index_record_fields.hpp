#pragma once

// Typed reads of the fields of committed index records (embedding, depth and
// mask index rows, transcript chunks) for the staging index writers. Every
// reader throws std::runtime_error naming the record when the field is
// missing or has the wrong shape.

#include <nlohmann/json.hpp>

#include <array>
#include <cstdint>
#include <string>
#include <string_view>

namespace svp::package {

[[noreturn]] void fail_index_record(const std::string& name, const std::string& problem);

// A nonempty string field.
const std::string& require_record_string(const nlohmann::json& record, std::string_view key,
                                         const std::string& name);

// A signed microsecond time field.
std::int64_t require_record_time(const nlohmann::json& record, std::string_view key,
                                 const std::string& name);

// A non-negative integer field (offsets, sizes, slots, dimensions).
std::uint64_t require_record_count(const nlohmann::json& record, std::string_view key,
                                   const std::string& name);

// A block locator as a SQLite INTEGER; a value past INT64_MAX cannot be stored.
std::int64_t sqlite_block_integer(std::uint64_t value, const std::string& name);

// A BLAKE3 digest as 64 lowercase hexadecimal characters.
std::string lower_hex_digest(const std::array<std::uint8_t, 32>& digest);

}  // namespace svp::package
