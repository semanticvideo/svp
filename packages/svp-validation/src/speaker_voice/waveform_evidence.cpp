#include "speaker_voice/waveform_evidence.hpp"

#include "speaker_voice/speaker_source.hpp"

namespace svp::validation::speaker_voice {
namespace {

namespace selection = svp::audio::voice_selection;

}  // namespace

WaveformEvidence::WaveformEvidence(VoicePackage& package) : package_(package) {
  for (const auto& record : package.speakers().records) {
    const auto id = json_string_field(record.value, "id");
    if (!id.has_value() || *id == selection::kUnassignedSpeakerId || speakers_.contains(*id)) {
      continue;
    }
    const auto ref = speaker_waveform_ref(package, record.value);
    if (!ref.has_value()) continue;
    auto& waveform = waveforms_[*ref];
    waveform.ref = *ref;
    speakers_[*id] = {.waveform = &waveform, .number = waveform.speaker_count++};
  }
  readable_ = read_intervals();
}

bool WaveformEvidence::read_intervals() {
  const auto kind = package_.evidence_kind();
  if (!kind.has_value()) return false;
  const auto& layer = package_.evidence_layer(*kind);
  if (!layer.readable()) return false;
  for (const auto& record : layer.records) {
    const auto id = json_string_field(record.value, "speaker_id");
    const auto speaker = id.has_value() ? speakers_.find(*id) : speakers_.end();
    if (speaker == speakers_.end()) continue;
    const auto start = json_integer_field(record.value, "start_us");
    const auto end = json_integer_field(record.value, "end_us");
    if (!start.has_value() || !end.has_value()) return false;
    speaker->second.waveform->intervals.push_back(
        {.speaker = speaker->second.number, .start_us = *start, .end_us = *end});
  }
  return true;
}

const std::vector<selection::SampleRange>* WaveformEvidence::exclusive_ranges(
    const std::string& speaker_id) {
  const auto speaker = speakers_.find(speaker_id);
  if (speaker == speakers_.end()) return nullptr;
  Waveform& waveform = *speaker->second.waveform;
  if (!waveform.swept) {
    waveform.swept = true;
    if (const auto timeline = package_.timelines().confirmed(waveform.ref)) {
      waveform.speech =
          exclusive_speech(waveform.intervals, waveform.speaker_count, *timeline);
      work_.converted_intervals += waveform.speech->work.converted_intervals;
      work_.swept_boundaries += waveform.speech->work.swept_boundaries;
    }
  }
  return waveform.speech.has_value() ? &waveform.speech->ranges[speaker->second.number] : nullptr;
}

}  // namespace svp::validation::speaker_voice
