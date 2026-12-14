#pragma once

// The embedding input kinds a package records in embeddings.index.jsonl
// (`input_kind`, RC2 §16.2.2), in canonical append order: the coverage
// category order of RC2 §16.2.3, speakers before their voice observations.
// The embedding block writer appends every row of one kind before any row of
// the next.

#include <optional>
#include <string_view>

namespace svp::package {

enum class EmbeddingInputKind {
  transcript_chunk,
  text_observation,
  shot_keyframe,
  scene_transcript_window,
  scene_visual,
  entity_primary_crop,
  speaker_voice,
  speaker_voice_observation,
};

[[nodiscard]] std::string_view embedding_input_kind_name(EmbeddingInputKind kind);

// True for the point kinds (shot_keyframe, entity_primary_crop), whose rows
// carry sample_time_us and source_frame_ref; every other kind is an interval
// kind whose rows carry start_us and end_us (RC2 §16.2.2).
[[nodiscard]] bool embedding_input_kind_is_point(EmbeddingInputKind kind);

// nullopt for a name that is not a known input kind.
[[nodiscard]] std::optional<EmbeddingInputKind> parse_embedding_input_kind(std::string_view name);

}  // namespace svp::package
