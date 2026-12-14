#include "embedding_coverage_record.hpp"

#include <fstream>
#include <optional>
#include <stdexcept>
#include <string>
#include <system_error>

namespace svp::builder {

using svp::package::EmbeddingCoverageCategory;

nlohmann::json make_embedding_coverage_record(
    std::span<const EmbeddingCoverageCategory> categories, const CapabilitySwitches& switches) {
  nlohmann::json entries = nlohmann::json::object();
  for (const EmbeddingCoverageCategory category : categories) {
    nlohmann::json entry = {{"state", "enabled"}};
    if (!embedding_coverage_category_enabled(category, switches)) {
      const std::optional<CapabilitySwitchField> field = embedding_coverage_switch(category);
      entry = {{"state", "omitted_by_request"}, {"switch", std::string(field->flag)}};
    }
    entries[std::string(svp::package::embedding_coverage_category_info(category).key)] =
        std::move(entry);
  }
  return {{"schema_version", std::string(kEmbeddingCoverageSchemaVersion)},
          {"categories", std::move(entries)}};
}

void write_embedding_coverage_record(const std::filesystem::path& staging_dir,
                                     const nlohmann::json& record) {
  const std::filesystem::path path = staging_dir / std::string(kEmbeddingCoverageRecordPath);
  const std::filesystem::path temporary = path.string() + ".tmp";
  std::error_code error;
  std::filesystem::create_directories(path.parent_path(), error);
  {
    std::ofstream out(temporary, std::ios::binary | std::ios::trunc);
    out << record.dump() << '\n';
    if (!out.flush()) {
      std::filesystem::remove(temporary, error);
      throw std::runtime_error("cannot write " + temporary.string());
    }
  }
  std::filesystem::rename(temporary, path, error);
  if (error) {
    std::filesystem::remove(temporary, error);
    throw std::runtime_error("cannot write " + path.string());
  }
}

}  // namespace svp::builder
