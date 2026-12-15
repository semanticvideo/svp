#pragma once

// Owned by Wave 2 area E (#223 speaker voice).
//
// The speaker voice producer (RC2 §11.4, §16.2.8). After the transcript is
// staged it reads the packaged speaker evidence back from staging, so it and
// the validator start from the same integer microsecond records, and:
//
//   - selects each speaker's samples with bounded_final_speaker_pcm_v1 (the
//     shared svp::audio_voice_selection policy) and runs the pinned voice
//     extractor once per speaker that meets the minimum;
//   - turns the diarization observations that produced the final assignment
//     into voice observation records (diarization_observation_samples_v1);
//   - writes each speaker's voice_embedding object into
//     transcript/speakers.jsonl and the records into
//     transcript/speaker_voice_observations.jsonl.
//
// The vectors go to the package embedding join, which commits them and sets
// the owning embedding_ref fields. Nothing here writes embeddings/.

#include "svp/audio/sherpa_diarization.hpp"
#include "svp/models/thread_plan.hpp"

#include <nlohmann/json.hpp>

#include <cstdint>
#include <filesystem>
#include <map>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace svp::audio {

// The reference voice set (RC2 §5.10 voice contract, §16.1 example).
inline constexpr std::string_view kVoiceEmbeddingSetId = "embedset_voice_eres2net_base_v1";
inline constexpr std::string_view kVoiceEmbeddingModality = "voice";
inline constexpr std::string_view kVoicePreprocessingId = "sherpa_eres2net_pcm16k_v1";
// output.dimension of sherpa_eres2net_pcm16k_v1 in the reference model set;
// the loaded extractor must report it.
inline constexpr std::uint32_t kVoiceEmbeddingDimension = 512;
// The embedding role of the diarization bundle (RC2 §16.1 set rule 2).
inline constexpr std::string_view kVoiceEmbeddingModelFileRole = "embedding";

inline constexpr std::string_view kVoiceEmbeddingProcessorId = "proc_voice_embedding_0001";
inline constexpr std::string_view kSpeakersEntry = "transcript/speakers.jsonl";
inline constexpr std::string_view kSpeakerVoiceObservationsEntry =
    "transcript/speaker_voice_observations.jsonl";
inline constexpr std::string_view kSpeakerVoiceInputKind = "speaker_voice";
inline constexpr std::string_view kSpeakerVoiceObservationInputKind = "speaker_voice_observation";

// A build failure of voice embedding (RC2 §16.2.4 rule 2: never an omission).
class SpeakerVoiceEmbeddingError : public std::runtime_error {
 public:
  using std::runtime_error::runtime_error;
};

// The voice extractor does not load or does not return a usable vector.
// Diarization runs the same extractor, so it cannot run either.
class VoiceExtractorError : public SpeakerVoiceEmbeddingError {
 public:
  using SpeakerVoiceEmbeddingError::SpeakerVoiceEmbeddingError;
};

struct SpeakerVoiceEmbeddingRequest {
  std::filesystem::path staging_dir;
  std::filesystem::path model_cache_root;
  svp::models::SherpaThreadCounts threads;
  // Ordinary diarization only: the observations that produced the final
  // assignment, and each final track's package speaker ID. Null otherwise.
  const std::vector<DiarizationVoiceObservation>* observations = nullptr;
  std::map<int32_t, std::string> track_speaker_ids;
  // Microphone mode: each canonical stream ID's staged analysis WAV, as a
  // package-relative reference.
  std::map<std::string, std::string> microphone_stream_audio_refs;
};

// The pinned voice model the vectors came from.
struct SpeakerVoiceModelIdentity {
  std::string model_id;
  std::string model_bundle_id;
  // 64 lowercase hex characters each.
  std::string model_blake3;
  std::string model_file_blake3;
  std::string source_slug;
};

// One vector for the embedding join.
struct SpeakerVoiceVector {
  // kSpeakerVoiceInputKind or kSpeakerVoiceObservationInputKind.
  std::string input_kind;
  // The speaker ID or the observation record ID.
  std::string input_ref;
  // The record's position in its file.
  std::uint64_t source_order = 0;
  // The media-time envelope of the samples fed to the extractor.
  std::int64_t start_us = 0;
  std::int64_t end_us = 0;
  // L2-normalized, kVoiceEmbeddingDimension values.
  std::vector<float> vector;
};

struct SpeakerVoiceEmbeddingRun {
  // Empty when there was nothing to embed.
  SpeakerVoiceModelIdentity model;
  // Speaker vectors in speakers.jsonl order, then observation vectors in
  // record order.
  std::vector<SpeakerVoiceVector> vectors;
  // The voice processor record (RC2 §16.2.8, Provenance); null when there was
  // nothing to embed.
  nlohmann::json processor_record;
};

// Evaluates every staged speaker and observation and writes their records.
// There is nothing to embed in a blocked transcript, in a package without
// speakers, or for the diarization fallback's fabricated speaker: those write
// an empty observation file and need no model.
// Throws SpeakerVoiceEmbeddingError when the voice model is missing or does
// not verify, the extractor cannot be loaded or fails on sufficient input, an
// observation has no embedding outcome, or a staged record is malformed.
[[nodiscard]] SpeakerVoiceEmbeddingRun run_speaker_voice_embedding(
    const SpeakerVoiceEmbeddingRequest& request);

// --voice-embeddings=off (RC2 §16.2.8, Recorded omission): every staged
// speaker carries voice_embedding.status omitted_by_request and nothing else
// is written.
void write_speaker_voice_omission(const std::filesystem::path& staging_dir);

// The voice_embedding object of one speaker (speaker_records.cpp).
struct SpeakerVoiceOutcome {
  enum class Status { embedded, insufficient_speech, omitted_by_request, diarization_fallback };
  Status status = Status::insufficient_speech;
  // embedded and insufficient_speech only.
  std::string evidence_kind;
  // Empty for the unassigned speaker, whose words are no one voice.
  std::string source_audio_ref;
  std::int64_t eligible_sample_count = 0;
  std::int64_t selected_sample_count = 0;
  std::vector<DiarizationSampleRange> selected_sample_ranges;
};

[[nodiscard]] nlohmann::json speaker_voice_embedding_json(const SpeakerVoiceOutcome& outcome);

// Sets voice_embedding on every record of transcript/speakers.jsonl from
// `outcomes` (keyed by speaker ID), keeping order and every other field.
// Throws SpeakerVoiceEmbeddingError for a speaker without an outcome.
void write_speaker_voice_outcomes(const std::filesystem::path& staging_dir,
                                  const std::map<std::string, SpeakerVoiceOutcome>& outcomes);

// One record of transcript/speaker_voice_observations.jsonl
// (speaker_voice_observation_records.cpp).
struct SpeakerVoiceObservationRecord {
  std::size_t window_index = 0;
  std::size_t observation_ordinal = 0;
  std::vector<std::string> speaker_ids;
  // embedded or below_minimum.
  bool embedded = false;
  std::string source_audio_ref;
  std::vector<DiarizationSampleRange> sampled_ranges;
  std::int64_t sampled_sample_count = 0;
  // Set when sampled_ranges is not empty.
  bool has_interval = false;
  std::int64_t start_us = 0;
  std::int64_t end_us = 0;
};

// voiceobs_w<window>_<ordinal> (RC2 §16.2.8 rule 1).
[[nodiscard]] std::string speaker_voice_observation_id(const SpeakerVoiceObservationRecord& record);

[[nodiscard]] nlohmann::json speaker_voice_observation_json(
    const SpeakerVoiceObservationRecord& record);

// Replaces the file with `records`, in ID order (RC2 §16.2.8 rule 5); an
// empty list writes an empty file.
void write_speaker_voice_observation_records(
    const std::filesystem::path& staging_dir,
    std::vector<SpeakerVoiceObservationRecord> records);

}  // namespace svp::audio
