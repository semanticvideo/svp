#include "svp/package/embedding_reference_writer.hpp"

#include <nlohmann/json.hpp>

#include <fstream>
#include <map>
#include <system_error>
#include <utility>
#include <vector>

namespace svp::package {
namespace {

using ReferencesByOwner =
    std::map<std::string, std::map<std::string, std::string>, std::less<>>;

ReferencesByOwner group_by_owner(std::span<const EmbeddingOwnerReference> references) {
  ReferencesByOwner grouped;
  for (const EmbeddingOwnerReference& reference : references) {
    if (!grouped[reference.owner_id].emplace(reference.field, reference.embedding_id).second) {
      throw EmbeddingReferenceError("two references set " + reference.field + " of " +
                                    reference.owner_id);
    }
  }
  return grouped;
}

}  // namespace

void write_embedding_references(const std::filesystem::path& staging_dir,
                                std::string_view entry,
                                std::string_view id_field,
                                std::span<const EmbeddingOwnerReference> references) {
  if (references.empty()) {
    return;
  }
  ReferencesByOwner pending = group_by_owner(references);
  const std::filesystem::path path = staging_dir / std::string(entry);
  std::ifstream input(path);
  if (!input) {
    throw EmbeddingReferenceError("cannot read " + std::string(entry));
  }

  std::vector<std::string> lines;
  std::string line;
  while (std::getline(input, line)) {
    if (line.empty()) {
      continue;
    }
    nlohmann::json record = nlohmann::json::parse(line, nullptr, false);
    if (!record.is_object()) {
      throw EmbeddingReferenceError(std::string(entry) + " has a line that is not a record");
    }
    const auto id = record.find(std::string(id_field));
    if (id != record.end() && id->is_string()) {
      if (const auto owner = pending.find(id->get<std::string>()); owner != pending.end()) {
        for (const auto& [field, embedding_id] : owner->second) {
          record[field] = embedding_id;
        }
        pending.erase(owner);
      }
    }
    lines.push_back(record.dump());
  }
  // A read error also ends the loop; replacing the file then would drop the
  // records after the failure.
  if (input.bad()) {
    throw EmbeddingReferenceError("cannot read " + std::string(entry));
  }
  if (!pending.empty()) {
    throw EmbeddingReferenceError("embedding reference owner " + pending.begin()->first +
                                  " names no record of " + std::string(entry));
  }

  std::filesystem::path temporary = path;
  temporary += ".references.tmp";
  {
    std::ofstream output(temporary, std::ios::binary | std::ios::trunc);
    for (const std::string& record : lines) {
      output << record << '\n';
    }
    if (!output.flush()) {
      std::error_code ignored;
      std::filesystem::remove(temporary, ignored);
      throw EmbeddingReferenceError("cannot write " + std::string(entry));
    }
  }
  std::error_code error;
  std::filesystem::rename(temporary, path, error);
  if (error) {
    std::error_code ignored;
    std::filesystem::remove(temporary, ignored);
    throw EmbeddingReferenceError("cannot replace " + std::string(entry) + ": " +
                                  error.message());
  }
}

}  // namespace svp::package
