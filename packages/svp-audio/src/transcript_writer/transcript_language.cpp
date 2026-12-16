#include "transcript_language.hpp"

#include "svp/audio/transcript_language.hpp"

#include <stdexcept>
#include <string>

namespace svp::audio::transcript_writer_internal {
namespace {

// No language was detected, so none is listed and nothing is claimed about
// how sure it is.
LanguageSummary without_detected_language(const TranscriptLanguage& language) {
  return {.primary = std::string(language.primary),
          .detected = {},
          .mode = std::string(language.mode),
          .confidence = 0.0};
}

}  // namespace

LanguageSummary transcript_language(const AsrExecutionBoundary& boundary) {
  if (boundary.asr_status != AsrStatus::ran) {
    return without_detected_language(kUndeterminedLanguage);
  }
  if (boundary.reconciled_word_count > 0) {
    // The speech model is English only.
    return {.primary = "en", .detected = {"en"}, .mode = "single", .confidence = 0.0};
  }
  if (!boundary.speech_regions.has_value()) {
    throw std::logic_error(
        "a completed transcript without words needs its speech regions detected "
        "(detect_speech_of_wordless_transcript)");
  }
  return without_detected_language(
      wordless_transcript_language(!boundary.speech_regions->empty()));
}

bool has_no_linguistic_content(const AsrExecutionBoundary& boundary) {
  return transcript_language(boundary).primary == kNoLinguisticContent.primary;
}

}  // namespace svp::audio::transcript_writer_internal
