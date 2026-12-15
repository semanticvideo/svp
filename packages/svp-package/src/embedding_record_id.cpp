#include "svp/package/embedding_record_id.hpp"

#include <stdexcept>

namespace svp::package {
namespace {

// One kind's naming rule: the input_ref prefix, the record ID prefix, and
// whether the record ID keeps the source ID whole or only its suffix.
struct RecordIdRule {
  std::string_view input_ref_prefix;
  std::string_view record_id_prefix;
  bool keeps_source_prefix = true;
};

RecordIdRule rule_of(EmbeddingInputKind kind) {
  switch (kind) {
    case EmbeddingInputKind::transcript_chunk: return {"chunk_", "embed_", true};
    case EmbeddingInputKind::text_observation: return {"text_region_", "embed_", true};
    case EmbeddingInputKind::shot_keyframe: return {"shot_", "embed_keyframe_", true};
    case EmbeddingInputKind::scene_transcript_window:
      return {"scene_", "embed_scene_text_", false};
    case EmbeddingInputKind::scene_visual: return {"scene_", "embed_scene_vis_", false};
    case EmbeddingInputKind::entity_primary_crop: return {"entity_", "embed_entity_", false};
    case EmbeddingInputKind::speaker_voice: return {"speaker_", "embed_voice_", true};
    case EmbeddingInputKind::speaker_voice_observation:
      return {"voiceobs_", "embed_voice_", true};
  }
  throw std::invalid_argument("unknown embedding input kind");
}

}  // namespace

std::string_view embedding_input_ref_prefix(EmbeddingInputKind kind) {
  return rule_of(kind).input_ref_prefix;
}

std::string embedding_record_id(EmbeddingInputKind kind, std::string_view source_id) {
  const RecordIdRule rule = rule_of(kind);
  const std::string kind_name(embedding_input_kind_name(kind));
  if (source_id.empty()) {
    throw std::invalid_argument(kind_name + " record ID needs a source ID");
  }
  // A text observation's record ID comes from the observation, not from its
  // input_ref, so the input_ref prefix does not constrain it.
  if (kind != EmbeddingInputKind::text_observation &&
      (!source_id.starts_with(rule.input_ref_prefix) ||
       source_id.size() == rule.input_ref_prefix.size())) {
    throw std::invalid_argument(kind_name + " source ID '" + std::string(source_id) +
                                "' does not start with '" +
                                std::string(rule.input_ref_prefix) + "'");
  }
  const std::string_view kept =
      rule.keeps_source_prefix ? source_id : source_id.substr(rule.input_ref_prefix.size());
  return std::string(rule.record_id_prefix) + std::string(kept);
}

}  // namespace svp::package
