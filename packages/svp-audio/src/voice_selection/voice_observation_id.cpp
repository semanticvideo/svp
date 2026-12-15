#include "svp/audio/voice_selection/voice_observation_id.hpp"

#include <iomanip>
#include <sstream>

namespace svp::audio::voice_selection {
namespace {

// RC2 §16.2.8 rule 1: the window index takes at least six digits, the
// observation ordinal at least four.
constexpr int kIndexDigits = 6;
constexpr int kOrdinalDigits = 4;

}  // namespace

std::string window_voice_observation_id(std::int64_t window_index,
                                        std::int64_t observation_ordinal) {
  std::ostringstream id;
  id << std::setfill('0') << "voiceobs_w" << std::setw(kIndexDigits) << window_index << '_'
     << std::setw(kOrdinalDigits) << observation_ordinal;
  return id.str();
}

}  // namespace svp::audio::voice_selection
