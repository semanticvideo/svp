#include "piece_speakers.hpp"

#include <algorithm>
#include <cstdint>
#include <map>
#include <tuple>
#include <utility>

namespace svp::audio::sherpa_diarization_internal {
namespace {

bool earlier(const SherpaDiarizationSegment& left, const SherpaDiarizationSegment& right) {
  return std::tie(left.start_sec, left.end_sec) < std::tie(right.start_sec, right.end_sec);
}

// `segments` without the time `other` covers.
SpeakerSegments without(const SpeakerSegments& segments, const SherpaDiarizationSegment& other) {
  SpeakerSegments remaining;
  for (const SherpaDiarizationSegment& segment : segments) {
    if (other.end_sec <= segment.start_sec || other.start_sec >= segment.end_sec) {
      remaining.push_back(segment);
      continue;
    }
    if (other.start_sec > segment.start_sec) {
      SherpaDiarizationSegment before = segment;
      before.end_sec = other.start_sec;
      remaining.push_back(before);
    }
    if (other.end_sec < segment.end_sec) {
      SherpaDiarizationSegment after = segment;
      after.start_sec = other.end_sec;
      remaining.push_back(after);
    }
  }
  return remaining;
}

}  // namespace

std::vector<SpeakerSegments> piece_speakers(const SpeakerSegments& segments) {
  std::map<std::int32_t, SpeakerSegments> by_label;
  for (const SherpaDiarizationSegment& segment : segments) {
    by_label[segment.speaker_id].push_back(segment);
  }
  std::vector<SpeakerSegments> speakers;
  speakers.reserve(by_label.size());
  for (auto& [label, spoken] : by_label) {
    std::sort(spoken.begin(), spoken.end(), earlier);
    speakers.push_back(std::move(spoken));
  }
  std::sort(speakers.begin(), speakers.end(),
            [](const SpeakerSegments& left, const SpeakerSegments& right) {
              return std::lexicographical_compare(left.begin(), left.end(), right.begin(),
                                                  right.end(), earlier);
            });
  for (std::size_t speaker = 0; speaker < speakers.size(); ++speaker) {
    for (SherpaDiarizationSegment& segment : speakers[speaker]) {
      segment.speaker_id = static_cast<std::int32_t>(speaker);
    }
  }
  return speakers;
}

bool speakers_overlap(const SpeakerSegments& left, const SpeakerSegments& right) {
  for (const SherpaDiarizationSegment& a : left) {
    for (const SherpaDiarizationSegment& b : right) {
      if (a.start_sec < b.end_sec && b.start_sec < a.end_sec) return true;
    }
  }
  return false;
}

SpeakerSegments clean_speech(const std::vector<SpeakerSegments>& speakers, std::size_t speaker) {
  SpeakerSegments clean = speakers.at(speaker);
  for (std::size_t other = 0; other < speakers.size(); ++other) {
    if (other == speaker) continue;
    for (const SherpaDiarizationSegment& segment : speakers[other]) {
      clean = without(clean, segment);
    }
  }
  std::erase_if(clean, [](const SherpaDiarizationSegment& segment) {
    return segment.end_sec - segment.start_sec < kMinClippedSegmentDuration;
  });
  return clean;
}

}  // namespace svp::audio::sherpa_diarization_internal
