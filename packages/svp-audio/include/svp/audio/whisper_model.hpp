#pragma once

#include "svp/audio/whisper_runtime_threads.hpp"
#include "svp/audio/asr_chunk_planner.hpp"

#include <cstddef>
#include <filesystem>
#include <string>
#include <vector>

namespace svp::audio {

void set_whisper_verbose(bool verbose);

struct WhisperSegment {
  std::string text;
  std::int64_t start_us = 0;
  std::int64_t end_us = 0;
  std::vector<AsrWord> words;
};

struct WhisperInferenceResult {
  bool ran = false;
  std::vector<WhisperSegment> segments;
  std::vector<AsrWord> all_words;
  // Decoded words missing from all_words (drop_words_collapsed_at_chunk_end);
  // the next chunk may still supply them.
  std::size_t words_dropped_at_chunk_end = 0;
  std::vector<int> decoded_token_ids;
  std::string termination_reason;
  // not_requested | applied | applied_partial | fallback
  std::string alignment_status = "not_requested";
  // Why the requested alignment fell back by throwing (a model that did not
  // load, a runtime error); empty otherwise. Such a fallback depends on the
  // host, not on the chunk.
  std::string alignment_error;
  std::vector<std::string> blockers;
};

[[nodiscard]] WhisperInferenceResult run_whisper_inference(
    const std::filesystem::path& wav_path,
    const std::filesystem::path& model_dir,
    const std::filesystem::path& vad_model_path,
    const std::string& chunk_id,
    std::int64_t chunk_start_us,
    std::int64_t chunk_end_us,
    const WhisperRuntimeThreads& threads,
    const std::filesystem::path& aligner_model_dir = {});

[[nodiscard]] bool is_whisper_runtime_available();

}  // namespace svp::audio
