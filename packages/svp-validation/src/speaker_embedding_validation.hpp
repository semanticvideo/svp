#pragma once

// Owned by Wave 2 area E (#223 speaker voice).
//
// speaker_voice validation (RC2 §11.4, §16.2.8): the voice category of the
// shared record and coverage validators.
//
// - Expected sources: every embedded speaker and every embedded voice
//   observation record. A speaker without voice_embedding is missing voice
//   coverage (§16.2.9). A blocked transcript is a processing failure.
// - Row check: a speaker row's interval is the envelope of its selected
//   samples; an observation row's interval is its record's.
// - Category check: speaker rows and observation records against their
//   schemas, each speaker's status against the diarization mode and coverage
//   record, the speaker selection replayed with bounded_final_speaker_pcm_v1
//   from packaged evidence, the observation records' evidence checked without
//   replay, and the voice processor record's bounds, timeline and counts.
//   Evidence defects are ERR_SPEAKER_VOICE_EVIDENCE_INVALID. When the
//   category is omitted by request, every speaker must say so and the package
//   must carry no voice set, even one without rows, and no voice processor
//   record (§16.2.8, Recorded omission).
//
// transcript/speaker_voice_observations.jsonl exists only for this category.

#include "embedding_category_validation.hpp"

namespace svp::validation {

[[nodiscard]] EmbeddingCategoryValidation speaker_embedding_validation();

}  // namespace svp::validation
