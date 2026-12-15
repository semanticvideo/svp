#include "embedding_required_sources.hpp"

#include "embedding_categories/embedding_category_producers.hpp"

#include <fstream>

namespace svp::builder {

std::vector<std::string> required_embedding_sources(
    svp::package::EmbeddingCoverageCategory category, const std::filesystem::path& staging_dir) {
  return embedding_category_producer_of(category).required_sources(category, staging_dir);
}

std::vector<std::string> collect_embedding_source_ids(
    const std::filesystem::path& staging_dir, std::string_view relative_path,
    const std::function<std::optional<std::string>(const nlohmann::json&)>& select) {
  std::vector<std::string> ids;
  std::ifstream input(staging_dir / relative_path);
  std::string line;
  std::size_t line_number = 0;
  while (std::getline(input, line)) {
    ++line_number;
    if (line.empty()) {
      continue;
    }
    const nlohmann::json record = nlohmann::json::parse(line, nullptr, false);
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
  }
  return ids;
}

std::string embedding_source_string_field(const nlohmann::json& record, const char* key) {
  const auto found = record.find(key);
  return found != record.end() && found->is_string() ? found->get<std::string>()
                                                     : std::string();
}

}  // namespace svp::builder
