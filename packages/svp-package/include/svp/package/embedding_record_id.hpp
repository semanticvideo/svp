#pragma once

// The fixed per-kind naming rules of embedding rows (RC2 §16.2.2): the ID
// prefix an `input_ref` of each kind carries, and the deterministic embedding
// record ID built from the row's source record.
//
// The source record of a row is its `input_ref`, except for
// `text_observation`, whose `input_ref` is the observation's text region and
// whose record ID is built from the observation's own ID.

#include "svp/package/embedding_input_kind.hpp"

#include <string>
#include <string_view>

namespace svp::package {

// The prefix every `input_ref` of the kind starts with, for example "scene_".
[[nodiscard]] std::string_view embedding_input_ref_prefix(EmbeddingInputKind kind);

// The embedding record ID of the row that embeds source_id:
//   transcript_chunk           embed_<chunk ID>
//   text_observation           embed_<text observation ID>
//   shot_keyframe              embed_keyframe_<shot ID>
//   scene_transcript_window    embed_scene_text_<suffix after scene_>
//   scene_visual               embed_scene_vis_<suffix after scene_>
//   entity_primary_crop        embed_entity_<suffix after entity_>
//   speaker_voice              embed_voice_<speaker ID>
//   speaker_voice_observation  embed_voice_<voice observation ID>
// Throws std::invalid_argument when source_id is empty or, for every kind
// but text_observation, does not carry the kind's input_ref prefix followed
// by a nonempty suffix.
[[nodiscard]] std::string embedding_record_id(EmbeddingInputKind kind, std::string_view source_id);

}  // namespace svp::package
