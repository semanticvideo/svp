#include "speaker_voice/exclusive_speech.hpp"

#include <algorithm>

namespace svp::validation::speaker_voice {
namespace {

namespace selection = svp::audio::voice_selection;

// One of `speaker`'s ranges starts or ends at `sample`.
struct Boundary {
  std::int64_t sample = 0;
  std::size_t speaker = 0;
  bool starts = false;
};

}  // namespace

ExclusiveSpeech exclusive_speech(const std::vector<SpeakerInterval>& intervals,
                                 std::size_t speaker_count,
                                 const selection::VoiceSampleTimeline& timeline) {
  ExclusiveSpeech result;
  result.ranges.resize(speaker_count);
  std::vector<Boundary> boundaries;
  boundaries.reserve(2 * intervals.size());
  for (const auto& interval : intervals) {
    ++result.work.converted_intervals;
    if (const auto range =
            selection::sample_range_inside(interval.start_us, interval.end_us, timeline)) {
      boundaries.push_back({range->start, interval.speaker, true});
      boundaries.push_back({range->end, interval.speaker, false});
    }
  }
  std::sort(boundaries.begin(), boundaries.end(),
            [](const Boundary& left, const Boundary& right) { return left.sample < right.sample; });

  // A speaker's own ranges may overlap, so each speaker counts its open
  // ranges and is active while it has any. With one active speaker the sum of
  // the active speaker numbers is that speaker. Counts may pass below zero
  // between two boundaries at one sample, which is why only the state after
  // all of them is read.
  std::vector<std::int64_t> open(speaker_count, 0);
  std::size_t active = 0;
  std::size_t active_sum = 0;
  for (std::size_t index = 0; index < boundaries.size();) {
    const std::int64_t sample = boundaries[index].sample;
    for (; index < boundaries.size() && boundaries[index].sample == sample; ++index) {
      ++result.work.swept_boundaries;
      const auto& boundary = boundaries[index];
      const bool was_active = open[boundary.speaker] > 0;
      open[boundary.speaker] += boundary.starts ? 1 : -1;
      const bool is_active = open[boundary.speaker] > 0;
      if (is_active && !was_active) {
        ++active;
        active_sum += boundary.speaker;
      } else if (was_active && !is_active) {
        --active;
        active_sum -= boundary.speaker;
      }
    }
    if (active != 1) continue;
    // The active speaker's range is still open, so another boundary follows.
    const std::int64_t end = boundaries[index].sample;
    auto& ranges = result.ranges[active_sum];
    if (!ranges.empty() && ranges.back().end == sample) {
      ranges.back().end = end;
    } else {
      ranges.push_back({.start = sample, .end = end});
    }
  }
  return result;
}

}  // namespace svp::validation::speaker_voice
