#pragma once

#include "svp/audio/asr_chunk_planner.hpp"
#include "svp/audio/diarization_window_map.hpp"
#include "svp/audio/sherpa_diarization_segment.hpp"
#include "svp/audio/transcript_records.hpp"
#include "svp/models/thread_plan.hpp"

#include <filesystem>
#include <functional>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace svp::audio {

[[nodiscard]] std::size_t diarization_chunk_count(
    const std::filesystem::path& wav_path);

struct ClusterMergeDecision {
  int32_t cluster_a = 0;
  int32_t cluster_b = 0;
  float cosine_similarity = 0.0f;
  bool merged = false;
};

// Names the rules that decide the final speakers, in provenance and in the
// build identity --resume compares. Changes whenever they do: one voice per
// speaker per 5 s piece from speech nobody else overlaps, joined by match
// relative to each voice's own match.
inline constexpr std::string_view kSpeakerGroupingPolicy =
    "per_piece_clean_voice_relative_match_v1";

// One diarization voice observation (RC2 §16.2.8, voice observation
// records): one speaker of one 5 s feed piece.
struct DiarizationVoiceObservation {
  // The window and the observation's ordinal in it.
  std::size_t window_index = 0;
  std::size_t observation_ordinal = 0;
  // The exact samples fed to the extractor (DiarizationObservationVoice).
  std::vector<DiarizationSampleRange> sampled_ranges;
  DiarizationEmbeddingStatus status = DiarizationEmbeddingStatus::not_computed;
  // L2-normalized; set only when status is embedded.
  std::vector<float> embedding;
  // Every final track (`segments` speaker_id) the observation's segments
  // resolve to, ascending.
  std::vector<int32_t> final_tracks;
};

struct SherpaDiarizationResult {
  bool ran = false;
  int32_t preliminary_cluster_count = 0;
  int32_t final_speaker_count = 0;
  std::vector<SherpaDiarizationSegment> segments;
  std::vector<SherpaDiarizationSegment> preliminary_segments;
  std::vector<std::vector<float>> pairwise_similarity_matrix;
  std::vector<ClusterMergeDecision> merge_decisions;
  std::string reconciliation_method;
  std::vector<std::string> blockers;
  std::vector<std::vector<float>> cluster_centroids;
  std::vector<int32_t> cluster_ids_for_centroids;
  std::map<int32_t, int32_t> cluster_to_final;
  std::vector<std::vector<float>> final_speaker_fingerprints;
  std::vector<std::vector<float>> segment_fingerprint_similarities;
  std::vector<std::string> word_speaker_assignments;
  // In source order: by window then ordinal.
  std::vector<DiarizationVoiceObservation> voice_observations;
};

struct ReconciliationResult {
  std::vector<ClusterMergeDecision> merge_decisions;
  std::map<int32_t, int32_t> cluster_to_final;
  int32_t final_speaker_count = 0;
  std::string method_description;
};

[[nodiscard]] ReconciliationResult reconcile_clusters(
    const std::vector<std::vector<float>>& similarity_matrix,
    const std::vector<int32_t>& cluster_ids);

// `threads` is the ThreadPlan sherpa entry; every sherpa-onnx session the
// call creates uses it.
[[nodiscard]] SherpaDiarizationResult run_sherpa_diarization(
    const std::filesystem::path& wav_path,
    const std::filesystem::path& model_dir,
    const svp::models::SherpaThreadCounts& threads,
    const std::vector<AsrWord>& words = {},
    DiarizationProgressCallback on_progress = {},
    // Maps windows elsewhere (diarization_window_map.hpp); empty maps every
    // window here.
    const DiarizationWindowDispatch& dispatch = {});

[[nodiscard]] std::vector<std::string> refine_word_speakers_by_embedding(
    const std::filesystem::path& wav_path,
    const std::filesystem::path& model_dir,
    const svp::models::SherpaThreadCounts& threads,
    const std::vector<AsrWord>& words,
    const SherpaDiarizationResult& diar_result);

[[nodiscard]] std::vector<std::string> replay_word_speaker_assignments(
    const std::filesystem::path& wav_path,
    const std::filesystem::path& model_dir,
    const svp::models::SherpaThreadCounts& threads,
    const std::vector<AsrWord>& words,
    const SherpaDiarizationResult& diar_result);

[[nodiscard]] bool is_sherpa_diarization_available();

void set_sherpa_lib_path(const std::string& path);

// Where the loaded sherpa-onnx C API library came from, in search order:
// the explicit path, SHERPA_ONNX_LIB_PATH, the installed runtime bundle, then
// the legacy pip/venv/Homebrew/system locations. `none` until a library loads.
enum class SherpaLibSource { none, explicit_path, environment, bundled, legacy_search };

// The pinned library of an installed SVP runtime bundle. Searched after the
// explicit path and SHERPA_ONNX_LIB_PATH and before every legacy location.
// Must be set before the library is first loaded.
void set_sherpa_bundled_lib_path(const std::string& path);

[[nodiscard]] SherpaLibSource sherpa_lib_source_used();

[[nodiscard]] std::string_view sherpa_lib_source_name(SherpaLibSource source);

[[nodiscard]] std::string sherpa_lib_path_used();

// The library the search order would load, without loading it: the loaded
// one once a library is loaded, otherwise the first candidate that is a
// file (a candidate that exists but fails to load is not seen here). Empty
// when there is none. For naming the library before this process may load
// it (sherpa-onnx must not load before the build's ONNX Runtime models).
[[nodiscard]] std::string sherpa_lib_path_expected();

[[nodiscard]] std::vector<std::string> sherpa_lib_paths_attempted();

}  // namespace svp::audio
