// Owned by Wave 2 area A (transcript chunks).
#include "svp/package/transcript_chunk_embedding_references.hpp"

#include "svp/package/embedding_input_kind.hpp"
#include "svp/package/embedding_reference_writer.hpp"
#include "svp/package/transcript_chunk_records.hpp"

#include <map>
#include <string>

namespace svp::package {

void apply_transcript_chunk_embedding_references(const std::filesystem::path& staging_dir,
                                                 std::span<const svp::vision::ProducedEmbedding> committed) {
  const std::string_view chunk_kind = embedding_input_kind_name(EmbeddingInputKind::transcript_chunk);
  std::map<std::string, std::size_t, std::less<>> vectors_by_chunk;
  for (const svp::vision::ProducedEmbedding& embedding : committed) {
    if (embedding.input_kind == chunk_kind) {
      ++vectors_by_chunk[embedding.input_ref];
    }
  }
  const StagedTranscriptChunks staged = plan_staged_transcript_chunks(staging_dir);
  for (const TranscriptChunk& chunk : staged.chunks) {
    const auto found = vectors_by_chunk.find(chunk.id);
    if (found == vectors_by_chunk.end() || found->second != 1) {
      throw EmbeddingReferenceError("transcript chunk " + chunk.id +
                                    " does not have exactly one committed vector");
    }
    vectors_by_chunk.erase(found);
  }
  if (!vectors_by_chunk.empty()) {
    throw EmbeddingReferenceError("committed transcript_chunk vector for " +
                                  vectors_by_chunk.begin()->first +
                                  " names no chunk of the staged transcript");
  }
  write_transcript_chunk_records(staging_dir, staged.chunks);
}

}  // namespace svp::package
