#pragma once

#include "svp/audio/sherpa_diarization.hpp"

#include <cstdint>
#include <filesystem>
#include <stdexcept>
#include <string>
#include <vector>

namespace svp::audio::sherpa_diarization_internal {

inline constexpr int32_t kDiarizationSampleRate = 16000;
inline constexpr int32_t kMaxDiarizationChunkSamples = kDiarizationSampleRate * 5;
inline constexpr std::int64_t kUtteranceGapThresholdUs = 750000;
inline constexpr std::int64_t kUtterancePaddingUs = 150000;
inline constexpr float kSherpaLocalClusteringThreshold = 0.90f;
inline constexpr int64_t kDiarizationWindowSamples =
    static_cast<int64_t>(kDiarizationSampleRate) * 300;
inline constexpr int64_t kDiarizationWindowOverlapSamples =
    static_cast<int64_t>(kDiarizationSampleRate) * 2;
inline constexpr float kMinClippedSegmentDuration = 0.1f;
inline constexpr int32_t kMaxSpeakerEmbeddingSamples = kDiarizationSampleRate * 10;
inline constexpr int32_t kMinSpeakerEmbeddingSamples = kDiarizationSampleRate / 10;

// An embedding whose norm, or squared norm, does not exceed this is a zero
// vector: it has no direction to compare or normalize. It only guards those
// divisions and says nothing about how much speech the extractor was fed.
inline constexpr float kZeroEmbeddingNorm = 1e-12f;

struct SherpaOnnxOfflineSpeakerDiarizationSegment {
  float start;
  float end;
  int32_t speaker;
};

struct SherpaOnnxOfflineSpeakerSegmentationPyannoteModelConfig {
  const char* model;
};

struct SherpaOnnxOfflineSpeakerSegmentationModelConfig {
  SherpaOnnxOfflineSpeakerSegmentationPyannoteModelConfig pyannote;
  int32_t num_threads;
  int32_t debug;
  const char* provider;
};

struct SherpaOnnxSpeakerEmbeddingExtractorConfig {
  const char* model;
  int32_t num_threads;
  int32_t debug;
  const char* provider;
};

struct SherpaOnnxFastClusteringConfig {
  int32_t num_clusters;
  float threshold;
};

struct SherpaOnnxOfflineSpeakerDiarizationConfig {
  SherpaOnnxOfflineSpeakerSegmentationModelConfig segmentation;
  SherpaOnnxSpeakerEmbeddingExtractorConfig embedding;
  SherpaOnnxFastClusteringConfig clustering;
  float min_duration_on;
  float min_duration_off;
};

struct SherpaOnnxOnlineStream;

using CreateDiarizationFn = const void* (*)(const SherpaOnnxOfflineSpeakerDiarizationConfig*);
using DestroyDiarizationFn = void (*)(const void*);
using ProcessFn = const void* (*)(const void*, const float*, int32_t);
using DestroyResultFn = void (*)(const void*);
using GetNumSpeakersFn = int32_t (*)(const void*);
using GetNumSegmentsFn = int32_t (*)(const void*);
using SortByStartTimeFn = const SherpaOnnxOfflineSpeakerDiarizationSegment* (*)(const void*);
using DestroySegmentFn = void (*)(const SherpaOnnxOfflineSpeakerDiarizationSegment*);

using CreateEmbeddingExtractorFn = const void* (*)(const SherpaOnnxSpeakerEmbeddingExtractorConfig*);
using DestroyEmbeddingExtractorFn = void (*)(const void*);
using EmbeddingDimFn = int32_t (*)(const void*);
using EmbeddingCreateStreamFn = const SherpaOnnxOnlineStream* (*)(const void*);
using OnlineStreamAcceptWaveformFn = void (*)(const SherpaOnnxOnlineStream*, int32_t, const float*, int32_t);
using OnlineStreamInputFinishedFn = void (*)(const SherpaOnnxOnlineStream*);
using EmbeddingIsReadyFn = int32_t (*)(const void*, const SherpaOnnxOnlineStream*);
using EmbeddingComputeFn = const float* (*)(const void*, const SherpaOnnxOnlineStream*);
using EmbeddingDestroyFn = void (*)(const float*);
using DestroyOnlineStreamFn = void (*)(const SherpaOnnxOnlineStream*);

struct SherpaDiarizationApi {
  void* lib_handle = nullptr;
  CreateDiarizationFn create = nullptr;
  DestroyDiarizationFn destroy = nullptr;
  ProcessFn process = nullptr;
  DestroyResultFn destroy_result = nullptr;
  GetNumSpeakersFn get_num_speakers = nullptr;
  GetNumSegmentsFn get_num_segments = nullptr;
  SortByStartTimeFn sort_by_start_time = nullptr;
  DestroySegmentFn destroy_segment = nullptr;

  CreateEmbeddingExtractorFn emb_create = nullptr;
  DestroyEmbeddingExtractorFn emb_destroy = nullptr;
  EmbeddingDimFn emb_dim = nullptr;
  EmbeddingCreateStreamFn emb_create_stream = nullptr;
  OnlineStreamAcceptWaveformFn stream_accept = nullptr;
  OnlineStreamInputFinishedFn stream_input_finished = nullptr;
  EmbeddingIsReadyFn emb_is_ready = nullptr;
  EmbeddingComputeFn emb_compute = nullptr;
  EmbeddingDestroyFn emb_destroy_vec = nullptr;
  DestroyOnlineStreamFn stream_destroy = nullptr;

  bool loaded = false;
};

struct SherpaLibState {
  std::string explicit_path;
  std::string bundled_path;
  std::string loaded_path;
  SherpaLibSource loaded_source = SherpaLibSource::none;
  std::vector<std::string> attempted_paths;
};

struct SherpaLibCandidate {
  std::string path;
  SherpaLibSource source = SherpaLibSource::legacy_search;
};

struct PcmS16MonoWavInfo {
  std::filesystem::path path;
  std::streamoff data_offset = 0;
  std::size_t sample_count = 0;
};

struct DiarizationWindowRange {
  std::size_t accepted_start;
  std::size_t accepted_end;
  std::size_t process_start;
  std::size_t process_end;
};

// One speaker of one feed piece, identified by its place in the recording's
// observations.
struct SpeakerObservation {
  float first_start_sec = 0.0f;
  float last_end_sec = 0.0f;
  // The window it is in and its ordinal there (DiarizationVoiceObservation).
  std::size_t window_index = 0;
  std::size_t observation_ordinal = 0;
  // DiarizationPieceSpeaker's.
  DiarizationObservationVoice voice;
  std::vector<float> overlapped_voice;
};

// One extractor run.
struct ExtractedSpeakerEmbedding {
  // L2-normalized; empty when the extractor returned nothing.
  std::vector<float> vector;
  DiarizationEmbeddingStatus status = DiarizationEmbeddingStatus::not_computed;
};

// Word assignment cannot compare the words with the speakers' voices: the
// extractor returned no usable voice for enough speech, or the audio cannot be
// read. Diarization has then not run, as when a window fails.
class WordVoiceError : public std::runtime_error {
 public:
  using std::runtime_error::runtime_error;
};

struct WordSpeakerEvidence {
  int32_t segment_speaker = -1;
  std::vector<float> embedding_similarity_by_speaker;
};

SherpaLibState& lib_state();
SherpaDiarizationApi& get_api();

std::vector<float> read_pcm_s16le_mono_wav_samples(const std::filesystem::path& path);
PcmS16MonoWavInfo read_pcm_s16le_mono_wav_info(const std::filesystem::path& path);
std::vector<float> read_pcm_s16le_mono_wav_range(
    const PcmS16MonoWavInfo& info,
    std::size_t start_sample,
    std::size_t end_sample);

float cosine_similarity(const std::vector<float>& a, const std::vector<float>& b);
void normalize_embedding(std::vector<float>& v);
bool has_embedding_signal(const std::vector<float>& embedding);
// The samples diarization embeds a speaker from: each segment truncated from
// seconds to samples, clamped to [sample_base, sample_base + sample_count),
// slices shorter than kMinSpeakerEmbeddingSamples skipped, and the total
// capped at kMaxSpeakerEmbeddingSamples.
enum class SharedSamples {
  // Overlapping segments repeat the samples they share. Word assignment is
  // tuned on this input.
  repeated,
  // No sample is taken twice: a slice starts no earlier than the previous one
  // ended. An observation's voice is measured from exact, distinct samples.
  once,
};
std::vector<DiarizationSampleRange> bounded_embedding_slices(
    std::size_t sample_base,
    std::size_t sample_count,
    const std::vector<SherpaDiarizationSegment>& speaker_segments,
    SharedSamples shared);
// Runs the extractor once over the concatenated slices of `all_samples`,
// whose first sample is `sample_base`.
ExtractedSpeakerEmbedding extract_slices_embedding(
    const SherpaDiarizationApi& api,
    const void* extractor,
    int32_t embedding_dim,
    const std::vector<float>& all_samples,
    std::size_t sample_base,
    const std::vector<DiarizationSampleRange>& slices);
// The vector word assignment uses from an extractor run: empty when there was
// too little speech. Throws WordVoiceError when the extractor failed.
std::vector<float> word_assignment_vector(ExtractedSpeakerEmbedding extracted);
// The embedding word assignment uses: bounded_embedding_slices with repeated
// shared samples, or embedding_dim zeros when there is too little speech.
// Throws WordVoiceError when the extractor failed.
std::vector<float> compute_bounded_speaker_embedding(
    const SherpaDiarizationApi& api,
    const void* extractor,
    int32_t embedding_dim,
    const std::vector<float>& all_samples,
    std::size_t sample_base,
    const std::vector<SherpaDiarizationSegment>& speaker_segments);

std::vector<DiarizationWindowRange> build_diarization_windows(std::size_t sample_count);
bool clip_segment_to_range(SherpaDiarizationSegment& seg,
                           float accepted_start_sec,
                           float accepted_end_sec);

std::vector<int32_t> decode_word_speaker_sequence(
    const std::vector<AsrWord>& words,
    int32_t speaker_count,
    const std::vector<WordSpeakerEvidence>& evidence);

bool ends_utterance(const std::string& text);

// Each word's speaker, by its segment and its voice. Empty when there is
// nothing to compare: no words, or not more than one speaker. Throws
// WordVoiceError.
std::vector<std::string> assign_word_speakers_with_extractor(
    const SherpaDiarizationApi& api,
    const void* extractor,
    int32_t embedding_dim,
    const PcmS16MonoWavInfo& wav_info,
    const std::vector<AsrWord>& words,
    const SherpaDiarizationResult& diar_result);

}  // namespace svp::audio::sherpa_diarization_internal
