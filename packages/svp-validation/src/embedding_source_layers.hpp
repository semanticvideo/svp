#pragma once

// The package's source layers as embedding validation reads them: each JSONL
// entry is read once and indexed by its ID field, so record, reference,
// coverage and index checks share one read of every layer.

#include "record_file_reader.hpp"
#include "svp/package/package_layout.hpp"

#include <filesystem>
#include <map>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace svp::validation {

struct SourceLayer {
  bool present = false;
  // Nonempty when the entry exists but cannot be read as JSON lines.
  std::string error;
  std::vector<JsonLineRecord> records;
  // ID -> position in records; the first record wins when an ID repeats.
  std::unordered_map<std::string, std::size_t> position_by_id;

  [[nodiscard]] bool readable() const noexcept { return present && error.empty(); }
  [[nodiscard]] const JsonLineRecord* find(const std::string& id) const;
};

class EmbeddingSourceLayers {
 public:
  EmbeddingSourceLayers(std::filesystem::path package_path,
                        const svp::package::PackageLayout& layout);

  // The entry's records indexed by id_field. Records whose id_field is not a
  // string are kept but not indexed.
  [[nodiscard]] const SourceLayer& layer(std::string_view entry, std::string_view id_field);

  [[nodiscard]] bool has_entry(std::string_view entry) const;
  [[nodiscard]] const std::filesystem::path& package_path() const noexcept {
    return package_path_;
  }

 private:
  std::filesystem::path package_path_;
  const svp::package::PackageLayout& layout_;
  std::map<std::string, SourceLayer, std::less<>> layers_;
};

}  // namespace svp::validation
