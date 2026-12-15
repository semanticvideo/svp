// Owned by Wave 2 area B (scenes and shot coverage).
#include "svp/package/scene_embedding_references.hpp"

#include "svp/package/embedding_input_kind.hpp"
#include "svp/package/embedding_record_id.hpp"
#include "svp/package/embedding_reference_writer.hpp"

#include <optional>
#include <string>
#include <vector>

namespace svp::package {
namespace {

constexpr std::string_view kSceneIdField = "id";
constexpr std::string_view kTextEmbeddingRefField = "text_embedding_ref";
constexpr std::string_view kVisualEmbeddingRefField = "visual_embedding_ref";

// The scene field a row of `kind` is referenced from; nullopt for a kind
// scenes do not own.
std::optional<std::string_view> scene_reference_field(EmbeddingInputKind kind) {
  switch (kind) {
    case EmbeddingInputKind::scene_transcript_window:
      return kTextEmbeddingRefField;
    case EmbeddingInputKind::scene_visual:
      return kVisualEmbeddingRefField;
    default:
      return std::nullopt;
  }
}

}  // namespace

void apply_scene_embedding_references(const std::filesystem::path& staging_dir,
                                      std::span<const svp::vision::ProducedEmbedding> committed) {
  std::vector<EmbeddingOwnerReference> references;
  for (const svp::vision::ProducedEmbedding& embedding : committed) {
    const std::optional<EmbeddingInputKind> kind = parse_embedding_input_kind(embedding.input_kind);
    if (!kind.has_value()) {
      continue;
    }
    const std::optional<std::string_view> field = scene_reference_field(*kind);
    if (!field.has_value()) {
      continue;
    }
    references.push_back({.owner_id = embedding.input_ref,
                          .field = std::string(*field),
                          .embedding_id = embedding_record_id(*kind, embedding.source_id)});
  }
  write_embedding_references(staging_dir, kSceneRecordsEntry, kSceneIdField, references);
}

}  // namespace svp::package
