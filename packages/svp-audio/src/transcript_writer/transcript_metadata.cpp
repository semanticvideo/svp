#include "internal.hpp"

#include "../asr_timing_description.hpp"
#include "../sherpa_diarization/word_assignment/types.hpp"

#include <cmath>
#include <cstdint>
#include <iomanip>
#include <sstream>

namespace svp::audio::transcript_writer_internal {
namespace {

namespace word_assignment = sherpa_diarization_internal::word_assignment;

nlohmann::json diarization_provenance_json(const AsrExecutionBoundary& boundary) {
  std::string note;
  if (boundary.diarization_status == "ran") {
    if (boundary.speaker_count == 0 || boundary.speaker_segments.empty()) {
      note = "Diarization model ran and detected no speech or speaker segments.";
    } else {
      note = "Diarization model ran and produced speaker segments.";
    }
  } else if (boundary.diarization_status == "microphone_stream_assignment") {
    note = boundary.diarization_note.empty()
             ? "Speaker identity is locked to camera microphone inputs; diarization did not reassign ownership."
             : boundary.diarization_note;
  } else if (boundary.diarization_status == "user_declared_single_speaker") {
    note = boundary.diarization_note.empty()
         ? "User requested single-speaker mode; diarization was intentionally skipped."
         : boundary.diarization_note;
  } else if (boundary.diarization_status == "fallback_one_speaker") {
    note = boundary.diarization_note.empty()
         ? "One-speaker fallback used. This is not speaker recognition."
         : boundary.diarization_note;
  } else {
    note = boundary.diarization_note.empty()
         ? "Diarization did not run."
         : boundary.diarization_note;
  }

  nlohmann::json result = {
      {"status", boundary.diarization_status},
      {"processor_id", boundary.diarization_processor_id},
      {"one_speaker_fallback", boundary.diarization_status == "fallback_one_speaker"},
      {"user_declared_single_speaker", boundary.diarization_status == "user_declared_single_speaker"},
      {"note", note},
  };
  if (!boundary.diarization_blockers.empty()) {
    result["blockers"] = boundary.diarization_blockers;
  }
  return result;
}

std::string asr_vad_status(const AsrExecutionBoundary& boundary) {
  if (boundary.vad_model_verified) return "verified";
  if (boundary.vad_model_available) return "unverified";
  return "missing";
}

nlohmann::json asr_limitations_json(const AsrExecutionBoundary& boundary) {
  nlohmann::json limitations = asr_timing_fields(boundary);
  limitations.update({
      {"vad_method", "whisper_cpp_builtin_silero_vad"},
      {"vad_model_id", boundary.vad_model_id},
      {"vad_status", asr_vad_status(boundary)},
      {"vad_note", "The built-in whisper.cpp VAD uses whisper_vad_default_params() and restricts transcription to detected speech segments. Missing or unverified VAD is a blocker."},
      {"confidence_status", "whisper_cpp_token_probability_mean"},
      {"confidence_note", "Per-word confidence is the mean of selected-token decoder softmax probabilities for the word's constituent tokens. This is uncalibrated model confidence, not a calibrated probability."},
  });
  return limitations;
}

// How assign_word_speakers gave a diarized transcript's words their speakers.
std::string diarized_speaker_note(const AsrExecutionBoundary& boundary) {
  if (boundary.reconciled_words.empty()) {
    return "There are no words to give a speaker.";
  }
  if (!boundary.word_speaker_assignments.empty()) {
    std::string note = "Each word starts with the speaker of the diarization segment it overlaps most, or of a segment close by. Phrases, and words near a change of speaker, are then compared with each speaker's voice and can move to the speaker they match. When a phrase's voice does not separate the speakers, its words keep the speaker of their segment. A word with no segment close by takes the speaker that fits it and the words around it best.";
    if (word_assignment::strong_segments_keep_words(
            static_cast<std::int64_t>(boundary.speaker_count))) {
      note += " With this many speakers, a word at least " +
              std::to_string(std::lround(
                  word_assignment::kMultiSpeakerStrongSegmentOverlapLock * 100.0f)) +
              "% inside one speaker's segments keeps that speaker, unless the voice of a very short phrase clearly matches another.";
    }
    return note;
  }
  if (boundary.speaker_segments.empty()) {
    return "Diarization found no speaker segments, so no word has a known speaker.";
  }
  if (boundary.speaker_count == 1) {
    return "Diarization found one speaker, who has every word.";
  }
  return "The words were not compared with the speakers' voices. Each word has the speaker of the diarization segment it overlaps most, or of a segment close by. A speaker other than the one who talks most, with enough words of an utterance, has the whole utterance. A word with no segment close by is speaker_unknown unless its utterance has a speaker that way.";
}

}  // namespace

nlohmann::json blocked_transcript_json(const AsrExecutionBoundary& boundary) {
  nlohmann::json language = {
      {"primary", "und"},
      {"detected", nlohmann::json::array()},
      {"mode", "undetermined"},
      {"confidence", 0.0},
  };

  return {
      {"language", language},
      {"duration_us", boundary.chunk_plan.total_duration_us},
      {"word_count", 0},
      {"speaker_count", 0},
      {"source_audio_id", boundary.diarization_status == "microphone_stream_assignment"
                              ? "camera_microphone_streams"
                              : "astream_analysis_0001"},
      {"processor_id", boundary.processor_id},
      {"asr_status", asr_status_string(boundary.asr_status)},
      {"one_speaker_mode", boundary.one_speaker_mode},
      {"diarization", diarization_provenance_json(boundary)},
      {"asr_limitations", asr_limitations_json(boundary)},
      {"blockers", boundary.blockers},
  };
}

nlohmann::json ran_transcript_json(const AsrExecutionBoundary& boundary,
                                   std::size_t word_count,
                                   std::size_t speaker_count) {
  nlohmann::json language = {
      {"primary", "en"},
      {"detected", {"en"}},
      {"mode", "single"},
      {"confidence", 0.0},
  };

  nlohmann::json asr_limitations = asr_limitations_json(boundary);
  asr_limitations["speaker_mode"] =
      boundary.diarization_status == "fallback_one_speaker"
          ? "one_speaker_fallback"
          : (boundary.diarization_status == "user_declared_single_speaker"
               ? "user_declared_single_speaker"
               : (boundary.diarization_status == "microphone_stream_assignment"
                    ? "camera_microphone_stream_locked"
                    : "diarization_assigned"));
  asr_limitations["speaker_note"] =
      boundary.diarization_status == "fallback_one_speaker"
          ? "Single speaker assigned without diarization. All words have speaker_id speaker_0001. This is fallback behavior, not speaker recognition."
          : (boundary.diarization_status == "user_declared_single_speaker"
               ? "User requested single-speaker mode. All words have speaker_id speaker_0001. Diarization was intentionally skipped."
               : (boundary.diarization_status == "microphone_stream_assignment"
                    ? "Each microphone remains an authoritative source. Exact time-local duplicate words require transcript agreement, matching local fingerprints, and stronger channel-relative SNR on another microphone. Decoder residue is removed only after at least half the words are exact duplicates and sustained voice, shared-timing, SNR, and ASR-confidence evidence establishes bleed."
                    : diarized_speaker_note(boundary)));

  nlohmann::json speaker_sources = nlohmann::json::array();
  if (boundary.diarization_status == "microphone_stream_assignment") {
    for (std::size_t i = 0;
         i < boundary.speaker_source_audio_stream_ids.size(); ++i) {
      std::ostringstream speaker_id;
      speaker_id << "speaker_" << std::setw(4) << std::setfill('0') << i + 1;
      speaker_sources.push_back({
          {"speaker_id", speaker_id.str()},
          {"source_audio_stream_id",
           boundary.speaker_source_audio_stream_ids[i]},
          {"source_audio_stream_ids",
           i < boundary.speaker_source_audio_stream_groups.size()
               ? nlohmann::json(
                     boundary.speaker_source_audio_stream_groups[i])
               : nlohmann::json::array(
                     {boundary.speaker_source_audio_stream_ids[i]})},
      });
    }
  }

  return {
      {"language", language},
      {"duration_us", boundary.chunk_plan.total_duration_us},
      {"word_count", word_count},
      {"speaker_count", speaker_count},
      {"source_audio_id", boundary.diarization_status == "microphone_stream_assignment"
                              ? "camera_microphone_streams"
                              : "astream_analysis_0001"},
      {"processor_id", boundary.processor_id},
      {"asr_status", asr_status_string(boundary.asr_status)},
      {"one_speaker_mode", boundary.one_speaker_mode},
      {"diarization", diarization_provenance_json(boundary)},
      {"asr_limitations", asr_limitations},
      {"speaker_sources", speaker_sources},
  };
}

nlohmann::json chunk_provenance_json(
    const AsrChunkPlan& chunk,
    const AsrExecutionBoundary& boundary,
    const std::string& asr_status) {
  std::string speaker_mode = "diarization_assigned";
  if (boundary.diarization_status == "fallback_one_speaker") {
    speaker_mode = "one_speaker_fallback";
  } else if (boundary.diarization_status == "user_declared_single_speaker") {
    speaker_mode = "user_declared_single_speaker";
  } else if (boundary.diarization_status == "microphone_stream_assignment") {
    speaker_mode = "camera_microphone_stream_locked";
  }
  nlohmann::json asr_limitations = asr_limitations_json(boundary);
  asr_limitations["speaker_mode"] = speaker_mode;

  return {
      {"chunk_id", chunk.chunk_id},
      {"input_ref", chunk.input_ref},
      {"processor_id", boundary.processor_id},
      {"source_start_us", chunk.source_start_us},
      {"source_end_us", chunk.source_end_us},
      {"overlap_before_us", chunk.overlap_before_us},
      {"overlap_after_us", chunk.overlap_after_us},
      {"model_id", chunk.model_id},
      {"runtime", chunk.runtime},
      {"asr_status", asr_status},
      {"asr_limitations", asr_limitations},
  };
}

}  // namespace svp::audio::transcript_writer_internal
