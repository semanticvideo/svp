#include "speaker_voice/voice_source_timelines.hpp"

#include "json_record_fields.hpp"
#include "speaker_voice/packaged_wav_extent.hpp"
#include "zip_entry_reader.hpp"
#include "svp/audio/voice_selection/voice_selection_policy.hpp"
#include "svp/package/media_binding.hpp"
#include "svp/package/package_layout.hpp"
#include "svp/package/package_probe.hpp"

#include <algorithm>
#include <string_view>

namespace svp::validation::speaker_voice {
namespace {

namespace selection = svp::audio::voice_selection;

constexpr std::string_view kMimetypeEntry = "mimetype";
constexpr std::string_view kWaveformEntry = "media/audio/waveform.jsonl";

constexpr std::int64_t kMicrosecondsPerSecond = 1'000'000;

std::optional<selection::VoiceSampleTimeline> recorded_timeline(const nlohmann::json& source) {
  const auto rate = json_integer_field(source, "sample_rate_hz");
  const auto origin = json_integer_field(source, "media_time_origin_us");
  const auto analyzed = json_integer_field(source, "analyzed_sample_count");
  if (!rate || !origin || !analyzed || *analyzed < 0) return std::nullopt;
  return selection::VoiceSampleTimeline{
      .sample_rate_hz = *rate, .media_time_origin_us = *origin, .analyzed_sample_count = *analyzed};
}

}  // namespace

bool is_sidecar_package(const std::filesystem::path& package_path) {
  if (svp::package::probe_package(package_path).has_svp_extension) return false;
  const auto mimetype =
      svp::package::read_package_entry(package_path, std::string{kMimetypeEntry});
  return mimetype.has_value() && mimetype.value() == svp::package::kSvpiMimetype;
}

VoiceSourceTimelines::VoiceSourceTimelines(EmbeddingSourceLayers& layers, bool sidecar,
                                           const nlohmann::json* processor)
    : layers_(layers), sidecar_(sidecar) {
  if (processor == nullptr) return;
  const auto sources = processor->find("sources");
  if (sources == processor->end() || !sources->is_array()) return;
  named_ = true;
  for (const auto& source : *sources) {
    const auto ref = json_string_field(source, "source_audio_ref");
    if (!ref.has_value()) {
      named_ = false;
      continue;
    }
    if (!refs_.insert(*ref).second) {
      repeated_ = true;
      continue;
    }
    if (const auto timeline = recorded_timeline(source)) recorded_.emplace(*ref, *timeline);
  }
}

std::optional<selection::VoiceSampleTimeline> VoiceSourceTimelines::confirmed(
    const std::string& ref) {
  const auto recorded = recorded_.find(ref);
  if (recorded == recorded_.end()) return std::nullopt;
  const auto [entry, added] = confirmed_.try_emplace(ref, false);
  if (added) entry->second = confirms(ref, recorded->second);
  return entry->second ? std::optional{recorded->second} : std::nullopt;
}

bool VoiceSourceTimelines::confirms(const std::string& ref,
                                    const selection::VoiceSampleTimeline& timeline) {
  if (timeline.sample_rate_hz != selection::kVoiceContractSampleRateHz) {
    return false;
  }
  if (!sidecar_) {
    if (package_ == nullptr) {
      package_ = open_zip_archive(layers_.package_path());
      ++work_.packages_opened;
    }
    const auto wav = packaged_wav_extent(package_, ref);
    return wav.has_value() && wav->sample_rate_hz == timeline.sample_rate_hz &&
           wav->sample_count == timeline.analyzed_sample_count;
  }
  if (!layers_.has_entry(kWaveformEntry)) return true;
  // Wide enough for any recorded count: 2^63 * 1e6 stays below 2^83.
  return static_cast<__int128>(timeline.analyzed_sample_count) * kMicrosecondsPerSecond /
             timeline.sample_rate_hz <=
         waveform_end_us();
}

// The media time the waveform records reach. The builder ends the last one at
// its sample count in whole microseconds, rounded down.
std::int64_t VoiceSourceTimelines::waveform_end_us() {
  if (!waveform_end_us_.has_value()) {
    ++work_.waveform_scans;
    std::int64_t end_us = 0;
    for (const auto& record : layers_.layer(kWaveformEntry, "id").records) {
      end_us = std::max(end_us, json_integer_field(record.value, "end_us").value_or(0));
    }
    waveform_end_us_ = end_us;
  }
  return *waveform_end_us_;
}

}  // namespace svp::validation::speaker_voice
