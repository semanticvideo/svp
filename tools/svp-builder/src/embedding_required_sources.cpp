#include "embedding_required_sources.hpp"

#include "embedding_categories/embedding_category_producers.hpp"

#include <cstddef>
#include <fstream>
#include <utility>

namespace svp::builder {
namespace {

// Calls `visit` with each nonempty line of staging_dir/relative_path, parsed
// (discarded when it is not JSON), and its line number. A missing file has no
// lines.
void for_each_line(const std::filesystem::path& staging_dir, std::string_view relative_path,
                   const std::function<void(nlohmann::json&&, std::size_t)>& visit) {
  std::ifstream input(staging_dir / relative_path);
  std::string line;
  std::size_t line_number = 0;
  while (std::getline(input, line)) {
    ++line_number;
    if (!line.empty()) {
      visit(nlohmann::json::parse(line, nullptr, false), line_number);
    }
  }
}

}  // namespace

std::vector<std::string> required_embedding_sources(
    svp::package::EmbeddingCoverageCategory category, const std::filesystem::path& staging_dir) {
  return embedding_category_producer_of(category).required_sources(category, staging_dir);
}

std::vector<nlohmann::json> read_embedding_source_records(const std::filesystem::path& staging_dir,
                                                          std::string_view relative_path) {
  std::vector<nlohmann::json> records;
  for_each_line(staging_dir, relative_path, [&](nlohmann::json&& record, std::size_t line_number) {
    if (!record.is_object()) {
      throw EmbeddingSourceRecordError(std::string(relative_path) + " line " +
                                       std::to_string(line_number) + " is not a record");
    }
    records.push_back(std::move(record));
  });
  return records;
}

std::vector<std::string> collect_embedding_source_ids(
    const std::filesystem::path& staging_dir, std::string_view relative_path,
    const std::function<std::optional<std::string>(const nlohmann::json&)>& select) {
  std::vector<std::string> ids;
  for_each_line(staging_dir, relative_path, [&](nlohmann::json&& record, std::size_t line_number) {
    const std::optional<std::string> id =
        record.is_object() ? select(record) : std::optional<std::string>(std::string());
    if (id.has_value() && id->empty()) {
      throw EmbeddingSourceRecordError(std::string(relative_path) + " line " +
                                       std::to_string(line_number) +
                                       " is not a record with an ID");
    }
    if (id.has_value()) {
      ids.push_back(*id);
    }
  });
  return ids;
}

std::string embedding_source_string_field(const nlohmann::json& record, const char* key) {
  const auto found = record.find(key);
  return found != record.end() && found->is_string() ? found->get<std::string>()
                                                     : std::string();
}

}  // namespace svp::builder
