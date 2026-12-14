#include "index_record_fields.hpp"

#include <limits>
#include <stdexcept>

namespace svp::package {

void fail_index_record(const std::string& name, const std::string& problem) {
  throw std::runtime_error(name + " " + problem);
}

const std::string& require_record_string(const nlohmann::json& record, std::string_view key,
                                         const std::string& name) {
  const auto value = record.find(key);
  if (value == record.end() || !value->is_string() ||
      value->get_ref<const std::string&>().empty()) {
    fail_index_record(name, "has no " + std::string(key));
  }
  return value->get_ref<const std::string&>();
}

std::int64_t require_record_time(const nlohmann::json& record, std::string_view key,
                                 const std::string& name) {
  const auto value = record.find(key);
  if (value == record.end() || !value->is_number_integer() ||
      (value->is_number_unsigned() &&
       value->get<std::uint64_t>() >
           static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max()))) {
    fail_index_record(name, "has no integer " + std::string(key));
  }
  return value->get<std::int64_t>();
}

std::uint64_t require_record_count(const nlohmann::json& record, std::string_view key,
                                   const std::string& name) {
  const auto value = record.find(key);
  if (value == record.end() || !value->is_number_integer() ||
      (!value->is_number_unsigned() && value->get<std::int64_t>() < 0)) {
    fail_index_record(name, "has no non-negative " + std::string(key));
  }
  return value->get<std::uint64_t>();
}

std::int64_t sqlite_block_integer(std::uint64_t value, const std::string& name) {
  if (value > static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max())) {
    fail_index_record(name, "has a block locator beyond the SQLite integer range");
  }
  return static_cast<std::int64_t>(value);
}

std::string lower_hex_digest(const std::array<std::uint8_t, 32>& digest) {
  static constexpr char kDigits[] = "0123456789abcdef";
  std::string text;
  text.reserve(digest.size() * 2);
  for (const std::uint8_t byte : digest) {
    text.push_back(kDigits[byte >> 4U]);
    text.push_back(kDigits[byte & 0x0FU]);
  }
  return text;
}

}  // namespace svp::package
