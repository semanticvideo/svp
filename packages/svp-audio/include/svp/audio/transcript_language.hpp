#pragma once

// The language a completed transcript without words reports (RC2 §11.2, §23
// rules 16 and 17), shared by the transcript writer and the validator. Header
// only, so the validator needs no audio runtime.

#include <string_view>

namespace svp::audio {

// transcript.json language.primary and language.mode.
struct TranscriptLanguage {
  std::string_view primary;
  std::string_view mode;

  friend constexpr bool operator==(const TranscriptLanguage&, const TranscriptLanguage&) = default;
};

inline constexpr TranscriptLanguage kUndeterminedLanguage{.primary = "und",
                                                          .mode = "undetermined"};
inline constexpr TranscriptLanguage kNoLinguisticContent{.primary = "zxx", .mode = "none"};

// Speech was heard that gave no words, or none was heard at all. Only for a
// completed transcript: a blocked one heard nothing and is undetermined.
[[nodiscard]] constexpr TranscriptLanguage wordless_transcript_language(
    bool has_speech_regions) noexcept {
  return has_speech_regions ? kUndeterminedLanguage : kNoLinguisticContent;
}

}  // namespace svp::audio
