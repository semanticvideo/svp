#pragma once

#include "svp/audio/sherpa_diarization.hpp"

#include <cstdint>
#include <filesystem>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace svp::audio::sherpa_diarization_internal {

inline constexpr int32_t kDiarizationSampleRate = 16000;
inline constexpr int32_t kMaxDiarizationChunkSamples = kDiarizationSampleRate * 5;
inline constexpr std::int64_t kUtteranceGapThresholdUs = 750000;
inline constexpr std::int64_t kUtterancePaddingUs = 150000;
inline constexpr float kSameSpeakerSimilarityThreshold = 0.60f;
inline constexpr float kGlobalSpeakerObservationMinGap = 0.10f;
inline constexpr float kGlobalSpeakerObservationFloorSimilarity = 0.14f;
inline constexpr int32_t kDominantStitchMinFinalSpeakers = 8;
inline constexpr std::size_t kDominantStitchMinObservations = 8;
inline constexpr float kDominantStitchCombinedSpeechShare = 0.70f;
inline constexpr float kDominantStitchMinTrackSpeechShare = 0.15f;
inline constexpr float kDominantStitchMaxOverlapShare = 0.01f;
inline constexpr int32_t kFragmentedSecondaryMinFinalSpeakers = 5;
inline constexpr std::size_t kFragmentedSecondaryMinObservations = 8;
inline constexpr float kFragmentedSecondaryDominantMinShare = 0.75f;
inline constexpr float kFragmentedSecondaryDominantMaxShare = 0.90f;
inline constexpr float kFragmentedSecondaryMinMinorityShare = 0.08f;
inline constexpr float kFragmentedSecondaryMaxSingleMinorityShare = 0.15f;
// Collapsing many tracks into one secondary speaker overrides Sherpa's local
// cluster identities. Require stronger voice agreement than ordinary
// same-speaker attribution between the two tracks carrying the most minority
// speech before applying that destructive reconciliation.
inline constexpr float kFragmentedSecondaryStrongVoiceSimilarity = 0.80f;
inline constexpr float kSingleDominantCollapseSpeechShare = 0.95f;
inline constexpr float kSherpaLocalClusteringThreshold = 0.90f;
inline constexpr int64_t kDiarizationWindowSamples =
    static_cast<int64_t>(kDiarizationSampleRate) * 300;
inline constexpr int64_t kDiarizationWindowOverlapSamples =
    static_cast<int64_t>(kDiarizationSampleRate) * 2;
inline constexpr float kMinClippedSegmentDuration = 0.1f;
inline constexpr float kLocalSpeakerAssignmentMaxGapSec = 5.0f;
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

struct LocalSpeakerAssignment {
  int32_t global_speaker = -1;
  float last_end_sec = 0.0f;
};

struct SpeakerObservation {
  int32_t observation_id = 0;
  float first_start_sec = 0.0f;
  std::vector<float> embedding;
  // Where the observation came from and its voice evidence
  // (DiarizationVoiceObservation). Diarization decides on `embedding` alone.
  DiarizationVoiceObservation::SourceUnit source_unit =
      DiarizationVoiceObservation::SourceUnit::window_observation;
  std::size_t window_index = 0;
  std::size_t observation_ordinal = 0;
  DiarizationObservationVoice voice;
};

// One extractor run.
struct ExtractedSpeakerEmbedding {
  // L2-normalized; empty when the extractor returned nothing.
  std::vector<float> vector;
  DiarizationEmbeddingStatus status = DiarizationEmbeddingStatus::not_computed;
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
  // Overlapping segments repeat the samples they share. Every diarization
  // decision is tuned on this input.
  repeated,
  // No sample is taken twice: a slice starts no earlier than the previous one
  // ended. Voice observation records name exact, distinct samples.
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
// The embedding diarization uses: bounded_embedding_slices with repeated
// shared samples, or embedding_dim zeros when there is none.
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

std::map<int32_t, int32_t> cluster_speaker_observations(
    const std::vector<SpeakerObservation>& observations,
    const std::set<std::pair<int32_t, int32_t>>& cannot_link_observations);
std::vector<std::vector<float>> build_reconciled_speaker_embeddings(
    const std::vector<SpeakerObservation>& observations,
    const std::vector<SherpaDiarizationSegment>& preliminary_segments,
    const std::vector<SherpaDiarizationSegment>& reconciled_segments,
    int32_t final_speaker_count);
void stitch_dominant_non_overlapping_tracks(
    std::vector<SherpaDiarizationSegment>& segments,
    int32_t& final_speaker_count,
    std::size_t observation_count);
void collapse_fragmented_secondary_tracks(
    std::vector<SherpaDiarizationSegment>& segments,
    int32_t& final_speaker_count,
    std::size_t observation_count,
    const std::vector<std::vector<float>>& final_speaker_embeddings = {});
void collapse_single_dominant_track(std::vector<SherpaDiarizationSegment>& segments,
                                    int32_t& final_speaker_count);

std::vector<int32_t> decode_word_speaker_sequence(
    const std::vector<AsrWord>& words,
    int32_t speaker_count,
    const std::vector<WordSpeakerEvidence>& evidence);

bool ends_utterance(const std::string& text);

std::vector<std::string> assign_word_speakers_with_extractor(
    const SherpaDiarizationApi& api,
    const void* extractor,
    int32_t embedding_dim,
    const PcmS16MonoWavInfo& wav_info,
    const std::vector<AsrWord>& words,
    const SherpaDiarizationResult& diar_result);

}  // namespace svp::audio::sherpa_diarization_internal
