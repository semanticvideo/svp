#pragma once

// Owned by Wave 2 area E (#223 speaker voice).
//
// The embedding join unit for speaker_voice and speaker_voice_observation
// vectors (RC2 §16.2.8). The audio transcription task infers them, because
// the voice extractor needs the staged analysis audio and must load after
// ASR, and hands them to the join as two task states in the
// produced_embeddings_codec.hpp layout. This unit:
//
//   - requires one vector per speaker whose voice_embedding.status is
//     embedded and one per voice observation record whose status is
//     embedded;
//   - returns the audio task's vectors;
//   - sets embedding_ref on those speaker and observation records, restoring
//     both files when either rewrite fails.

#include "embedding_categories/embedding_category_producer.hpp"

namespace svp::builder {

// The audio transcription task's voice states (always written; empty when
// voice embedding did not run).
inline constexpr const char* kSpeakerVoiceEmbeddingsState = "audio_voice_produced_embeddings";
inline constexpr const char* kSpeakerVoiceEmbeddingVectorsState =
    "audio_voice_produced_embedding_vectors";

[[nodiscard]] EmbeddingCategoryProducer speaker_voice_embedding_producer();

}  // namespace svp::builder
