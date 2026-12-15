#include "svp/audio/voice_selection/voice_evidence_kind.hpp"

#include <array>
#include <stdexcept>

namespace svp::audio::voice_selection {
namespace {

struct KindInfo {
  VoiceEvidenceKind kind;
  std::string_view diarization_status;
  std::string_view name;
  std::string_view entry;
};

constexpr std::string_view kSpeakerSegmentsEntry = "transcript/speaker_segments.jsonl";
constexpr std::string_view kWordsEntry = "transcript/words.jsonl";

constexpr std::array kKinds{
    KindInfo{VoiceEvidenceKind::diarization_segments, "ran", "diarization_segments",
             kSpeakerSegmentsEntry},
    KindInfo{VoiceEvidenceKind::declared_single_speaker_words, "user_declared_single_speaker",
             "declared_single_speaker_words", kWordsEntry},
    KindInfo{VoiceEvidenceKind::microphone_stream_words, "microphone_stream_assignment",
             "microphone_stream_words", kWordsEntry},
};

const KindInfo& info_of(VoiceEvidenceKind kind) {
  for (const KindInfo& info : kKinds) {
    if (info.kind == kind) return info;
  }
  throw std::logic_error("unknown voice evidence kind");
}

}  // namespace

std::optional<VoiceEvidenceKind> voice_evidence_kind_of(std::string_view diarization_status) {
  for (const KindInfo& info : kKinds) {
    if (info.diarization_status == diarization_status) return info.kind;
  }
  return std::nullopt;
}

std::string_view voice_evidence_kind_name(VoiceEvidenceKind kind) { return info_of(kind).name; }

std::string_view voice_evidence_entry(VoiceEvidenceKind kind) { return info_of(kind).entry; }

}  // namespace svp::audio::voice_selection
