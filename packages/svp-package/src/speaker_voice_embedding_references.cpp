// Owned by Wave 2 area E (#223 speaker voice).
#include "svp/package/speaker_voice_embedding_references.hpp"

#include "svp/package/embedding_input_kind.hpp"
#include "svp/package/embedding_record_id.hpp"
#include "svp/package/embedding_reference_writer.hpp"

#include <fstream>
#include <iterator>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace svp::package {
namespace {

// The owner records (RC2 §11.4, §16.2.8).
constexpr std::string_view kSpeakersEntry = "transcript/speakers.jsonl";
constexpr std::string_view kObservationsEntry = "transcript/speaker_voice_observations.jsonl";
constexpr std::string_view kOwnerIdField = "id";
constexpr const char* kReferenceField = "embedding_ref";

// The file's bytes, or nullopt when it does not exist.
std::optional<std::string> read_bytes(const std::filesystem::path& path) {
  std::ifstream input(path, std::ios::binary);
  if (!input) return std::nullopt;
  return std::string(std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>());
}

void restore_bytes(const std::filesystem::path& path, const std::optional<std::string>& bytes) {
  if (!bytes.has_value()) {
    std::error_code ignored;
    std::filesystem::remove(path, ignored);
    return;
  }
  std::ofstream output(path, std::ios::binary | std::ios::trunc);
  output << *bytes;
}

}  // namespace

void apply_speaker_voice_embedding_references(const std::filesystem::path& staging_dir,
                                              std::span<const svp::vision::ProducedEmbedding> committed) {
  std::vector<EmbeddingOwnerReference> speakers;
  std::vector<EmbeddingOwnerReference> observations;
  for (const svp::vision::ProducedEmbedding& embedding : committed) {
    const std::optional<EmbeddingInputKind> kind = parse_embedding_input_kind(embedding.input_kind);
    if (kind == EmbeddingInputKind::speaker_voice) {
      speakers.push_back({.owner_id = embedding.input_ref,
                          .field = kReferenceField,
                          .embedding_id = embedding_record_id(*kind, embedding.input_ref)});
    } else if (kind == EmbeddingInputKind::speaker_voice_observation) {
      observations.push_back({.owner_id = embedding.input_ref,
                              .field = kReferenceField,
                              .embedding_id = embedding_record_id(*kind, embedding.input_ref)});
    }
  }
  const std::filesystem::path speakers_path = staging_dir / kSpeakersEntry;
  const std::optional<std::string> speakers_before = read_bytes(speakers_path);
  write_embedding_references(staging_dir, kSpeakersEntry, kOwnerIdField, speakers);
  try {
    write_embedding_references(staging_dir, kObservationsEntry, kOwnerIdField, observations);
  } catch (...) {
    restore_bytes(speakers_path, speakers_before);
    throw;
  }
}

}  // namespace svp::package
