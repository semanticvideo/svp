#include "svp/package/embedding_reference_writer.hpp"

#include "svp/package/staged_file_replace.hpp"

#include <nlohmann/json.hpp>

#include <fstream>
#include <map>
#include <stdexcept>
#include <utility>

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

  std::string rewritten;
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
    rewritten += record.dump();
    rewritten += '\n';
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

  try {
    replace_staged_file(path, rewritten);
  } catch (const std::runtime_error& error) {
    throw EmbeddingReferenceError(error.what());
  }
}

}  // namespace svp::package
