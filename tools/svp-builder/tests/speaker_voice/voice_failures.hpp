#pragma once

// Every way the controlled sherpa-onnx can be without a working voice
// extractor while it still finds speech. Diarization tells speakers apart by
// voice alone, so each of them means it cannot run.

#include "controlled_sherpa.hpp"

#include <string>
#include <vector>

namespace svp::builder::test {

struct VoiceFailure {
  std::string name;
  // Breaks the stand-in until it is destroyed.
  void (*apply)(svp::audio::test::ControlledSherpa& sherpa);
};

[[nodiscard]] inline std::vector<VoiceFailure> voice_failures() {
  return {{"no embedding API",
           [](svp::audio::test::ControlledSherpa&) {
             svp::audio::sherpa_diarization_internal::get_api().emb_create = nullptr;
           }},
          {"an extractor that does not load",
           [](svp::audio::test::ControlledSherpa& sherpa) { sherpa.extractor_loads = false; }},
          {"an extractor that returns no vector",
           [](svp::audio::test::ControlledSherpa& sherpa) { sherpa.extractor_returns = false; }}};
}

}  // namespace svp::builder::test
