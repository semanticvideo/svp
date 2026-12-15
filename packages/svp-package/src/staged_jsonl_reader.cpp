#include "staged_jsonl_reader.hpp"

#include <fstream>
#include <stdexcept>
#include <string>

namespace svp::package {

std::vector<nlohmann::json> read_staged_jsonl(const std::filesystem::path& path) {
  std::vector<nlohmann::json> records;
  if (!std::filesystem::exists(path)) {
    return records;
  }
  std::ifstream file(path, std::ios::binary);
  if (!file) {
    throw std::runtime_error("cannot read " + path.string());
  }
  std::string line;
  std::size_t line_number = 0;
  while (std::getline(file, line)) {
    ++line_number;
    if (line.empty()) {
      continue;
    }
    nlohmann::json record = nlohmann::json::parse(line, nullptr, false);
    if (!record.is_object()) {
      throw std::runtime_error(path.string() + " line " + std::to_string(line_number) +
                               " is not a JSON object");
    }
    records.push_back(std::move(record));
  }
  if (file.bad()) {
    throw std::runtime_error("cannot read " + path.string());
  }
  return records;
}

}  // namespace svp::package
