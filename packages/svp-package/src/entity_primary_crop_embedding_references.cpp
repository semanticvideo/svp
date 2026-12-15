// Owned by Wave 2 area C (entity primary crops).
#include "svp/package/entity_primary_crop_embedding_references.hpp"

#include "svp/package/embedding_input_kind.hpp"
#include "svp/package/embedding_record_id.hpp"
#include "svp/package/embedding_reference_writer.hpp"

#include <nlohmann/json.hpp>

#include <fstream>
#include <string>
#include <system_error>
#include <vector>

namespace svp::package {

void apply_entity_primary_crop_embedding_references(
    const std::filesystem::path& staging_dir,
    std::span<const svp::vision::ProducedEmbedding> committed) {
  const std::string_view kind_name = embedding_input_kind_name(EmbeddingInputKind::entity_primary_crop);
  std::vector<EmbeddingOwnerReference> references;
  for (const svp::vision::ProducedEmbedding& embedding : committed) {
    if (embedding.input_kind != kind_name) continue;
    references.push_back(
        {.owner_id = embedding.input_ref,
         .field = std::string(kEntityPrimaryEmbeddingRefField),
         .embedding_id = embedding_record_id(EmbeddingInputKind::entity_primary_crop,
                                             embedding.source_id)});
  }
  write_embedding_references(staging_dir, kEntitiesEntry, "id", references);
}

void remove_entity_primary_crop_embedding_references(const std::filesystem::path& staging_dir) {
  const std::filesystem::path path = staging_dir / std::string(kEntitiesEntry);
  if (!std::filesystem::exists(path)) return;
  std::ifstream input(path);
  if (!input) throw EmbeddingReferenceError("cannot read " + std::string(kEntitiesEntry));
  std::vector<std::string> lines;
  bool removed = false;
  std::string line;
  while (std::getline(input, line)) {
    if (line.empty()) continue;
    nlohmann::json record = nlohmann::json::parse(line, nullptr, false);
    if (record.is_object() && record.erase(std::string(kEntityPrimaryEmbeddingRefField)) > 0) {
      removed = true;
      line = record.dump();
    }
    lines.push_back(line);
  }
  if (input.bad()) throw EmbeddingReferenceError("cannot read " + std::string(kEntitiesEntry));
  if (!removed) return;

  std::filesystem::path temporary = path;
  temporary += ".references.tmp";
  {
    std::ofstream output(temporary, std::ios::binary | std::ios::trunc);
    for (const std::string& record : lines) output << record << '\n';
    if (!output.flush()) {
      std::error_code ignored;
      std::filesystem::remove(temporary, ignored);
      throw EmbeddingReferenceError("cannot write " + std::string(kEntitiesEntry));
    }
  }
  std::error_code error;
  std::filesystem::rename(temporary, path, error);
  if (error) {
    std::error_code ignored;
    std::filesystem::remove(temporary, ignored);
    throw EmbeddingReferenceError("cannot replace " + std::string(kEntitiesEntry) + ": " +
                                  error.message());
  }
}

}  // namespace svp::package
