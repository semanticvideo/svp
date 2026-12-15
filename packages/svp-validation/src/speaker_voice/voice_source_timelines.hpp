#pragma once

// The timelines a voice processor record gives its sources, and whether the
// package itself confirms them, so that no check computes on numbers only the
// record claims.

#include "embedding_source_layers.hpp"
#include "svp/audio/voice_selection/voice_sample_range.hpp"

#include <nlohmann/json.hpp>
#include <zip.h>

#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>

namespace svp::validation::speaker_voice {

// A .svpi or embedded sidecar, which carries no replayable audio. Decided
// from the package's declared type, never from which entries are missing; a
// .svp is a full package whatever its mimetype entry claims.
[[nodiscard]] bool is_sidecar_package(const std::filesystem::path& package_path);

// What confirming every source read: at most one of each, however many
// sources a record lists.
struct VoiceSourceWork {
  std::size_t packages_opened = 0;
  std::size_t waveform_scans = 0;
};

class VoiceSourceTimelines {
 public:
  // `processor` is nullptr for a package without one voice processor record.
  VoiceSourceTimelines(EmbeddingSourceLayers& layers, bool sidecar,
                       const nlohmann::json* processor);

  // The distinct source_audio_ref values the record lists.
  [[nodiscard]] const std::set<std::string>& refs() const { return refs_; }
  // False when sources is absent or a source names no audio.
  [[nodiscard]] bool named() const { return named_; }
  [[nodiscard]] bool repeated() const { return repeated_; }

  // The recorded timeline of `ref` when the packaged audio confirms it,
  // otherwise nullopt. In a full package that is the packaged WAV, which RC2
  // §10.3 requires: the same sample rate and sample count. A sidecar is
  // checked against its waveform records instead, which span the analysis
  // audio: the samples must be at the voice contract rate and end within
  // them. A sidecar may leave those records out; the recorded extent then
  // stands, which is safe because no check does work in proportion to it.
  // Each source is confirmed once.
  [[nodiscard]] std::optional<svp::audio::voice_selection::VoiceSampleTimeline> confirmed(
      const std::string& ref);

  [[nodiscard]] const VoiceSourceWork& work() const { return work_; }

 private:
  [[nodiscard]] bool confirms(
      const std::string& ref, const svp::audio::voice_selection::VoiceSampleTimeline& timeline);
  [[nodiscard]] std::int64_t waveform_end_us();

  EmbeddingSourceLayers& layers_;
  bool sidecar_ = false;
  bool named_ = false;
  bool repeated_ = false;
  std::set<std::string> refs_;
  // Claims until confirmed() has checked them.
  std::map<std::string, svp::audio::voice_selection::VoiceSampleTimeline> recorded_;
  std::map<std::string, bool> confirmed_;
  std::optional<std::int64_t> waveform_end_us_;
  // Opened once for every packaged WAV.
  std::shared_ptr<zip_t> package_;
  VoiceSourceWork work_;
};

}  // namespace svp::validation::speaker_voice
