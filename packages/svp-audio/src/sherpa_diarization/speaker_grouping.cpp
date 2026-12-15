#include "speaker_grouping.hpp"

#include "voice_clusters.hpp"

#include <algorithm>
#include <cstddef>
#include <map>
#include <numeric>

namespace svp::audio::sherpa_diarization_internal {
namespace {

constexpr std::int32_t kUngrouped = -1;

bool has_voice(const SpeakerObservation& observation) {
  return observation.voice.status == DiarizationEmbeddingStatus::embedded;
}

std::int64_t clean_samples(const SpeakerObservation& observation) {
  std::int64_t total = 0;
  for (const DiarizationSampleRange& range : observation.voice.sample_ranges) {
    total += range.end - range.start;
  }
  return total;
}

// The observations speakers are made from (step 1).
std::vector<std::size_t> founding_observations(const std::vector<SpeakerObservation>& observations) {
  std::vector<std::size_t> voiced;
  std::vector<std::size_t> founding;
  for (std::size_t index = 0; index < observations.size(); ++index) {
    if (!has_voice(observations[index])) continue;
    voiced.push_back(index);
    if (clean_samples(observations[index]) >= kMinVoiceToStartSpeakerSamples) {
      founding.push_back(index);
    }
  }
  return founding.empty() ? voiced : founding;
}

// Groups of observation indices joined by voice.
std::vector<std::vector<std::size_t>> voice_groups(
    const std::vector<SpeakerObservation>& observations, const std::vector<std::size_t>& founding,
    const std::set<std::pair<std::int32_t, std::int32_t>>& overlapping) {
  std::vector<const std::vector<float>*> voices;
  std::map<std::int32_t, std::size_t> position;
  for (const std::size_t index : founding) {
    position.emplace(static_cast<std::int32_t>(index), voices.size());
    voices.push_back(&observations[index].voice.embedding);
  }
  std::vector<std::pair<std::size_t, std::size_t>> apart;
  for (const auto& [left, right] : overlapping) {
    const auto a = position.find(left);
    const auto b = position.find(right);
    if (a != position.end() && b != position.end()) apart.emplace_back(a->second, b->second);
  }
  std::vector<std::vector<std::size_t>> groups = join_voices(
      voices, apart,
      {.min_match = kMinVoiceMatch, .min_relative_match = kMinRelativeVoiceMatch});
  for (std::vector<std::size_t>& group : groups) {
    for (std::size_t& member : group) member = founding[member];
  }
  return groups;
}

// The groups that are speakers (step 2).
std::vector<std::vector<std::size_t>> speaker_groups(
    const std::vector<SpeakerObservation>& observations,
    std::vector<std::vector<std::size_t>> groups) {
  std::vector<std::vector<std::size_t>> speakers;
  std::size_t most_speech = 0;
  std::int64_t most_samples = -1;
  for (std::size_t group = 0; group < groups.size(); ++group) {
    std::int64_t samples = 0;
    for (const std::size_t member : groups[group]) samples += clean_samples(observations[member]);
    if (samples > most_samples) {
      most_samples = samples;
      most_speech = group;
    }
    if (samples >= kMinSpeakerSpeechSamples) speakers.push_back(groups[group]);
  }
  if (speakers.empty()) speakers.push_back(std::move(groups[most_speech]));
  return speakers;
}

// The mean voice of a speaker, each measurement weighted by its speech.
std::vector<float> speaker_voice(const std::vector<SpeakerObservation>& observations,
                                 const std::vector<std::size_t>& members) {
  std::vector<float> voice(observations[members.front()].voice.embedding.size(), 0.0f);
  for (const std::size_t member : members) {
    const auto weight = static_cast<float>(clean_samples(observations[member])) /
                        static_cast<float>(kDiarizationSampleRate);
    for (std::size_t dimension = 0; dimension < voice.size(); ++dimension) {
      voice[dimension] += weight * observations[member].voice.embedding[dimension];
    }
  }
  normalize_embedding(voice);
  return voice;
}

// Silence between two observations; 0 when their extents meet.
float seconds_apart(const SpeakerObservation& left, const SpeakerObservation& right) {
  return std::max({0.0f, right.first_start_sec - left.last_end_sec,
                   left.first_start_sec - right.last_end_sec});
}

// Places the observations that are no speaker's founding member (step 3).
class ClosestSpeaker {
 public:
  ClosestSpeaker(const std::vector<SpeakerObservation>& observations,
                 const std::vector<std::vector<std::size_t>>& speakers,
                 const std::set<std::pair<std::int32_t, std::int32_t>>& overlapping)
      : observations_(observations),
        founder_of_(observations.size(), kUngrouped),
        talks_over_(observations.size()) {
    for (std::size_t speaker = 0; speaker < speakers.size(); ++speaker) {
      voices_.push_back(speaker_voice(observations, speakers[speaker]));
      for (const std::size_t member : speakers[speaker]) {
        founder_of_[member] = static_cast<std::int32_t>(speaker);
      }
    }
    for (const auto& [left, right] : overlapping) {
      const std::int32_t left_speaker = founder_of_.at(static_cast<std::size_t>(left));
      const std::int32_t right_speaker = founder_of_.at(static_cast<std::size_t>(right));
      if (right_speaker != kUngrouped) {
        talks_over_[static_cast<std::size_t>(left)].insert(right_speaker);
      }
      if (left_speaker != kUngrouped) {
        talks_over_[static_cast<std::size_t>(right)].insert(left_speaker);
      }
    }
  }

  [[nodiscard]] std::int32_t of(std::size_t observation) const {
    if (founder_of_[observation] != kUngrouped) return founder_of_[observation];
    const SpeakerObservation& spoken = observations_[observation];
    if (has_voice(spoken)) return by_voice(spoken.voice.embedding);
    if (!spoken.overlapped_voice.empty()) return by_voice(spoken.overlapped_voice);
    return by_time(observation);
  }

 private:
  [[nodiscard]] std::int32_t by_voice(const std::vector<float>& voice) const {
    std::size_t closest = 0;
    float best = 0.0f;
    for (std::size_t speaker = 0; speaker < voices_.size(); ++speaker) {
      const float match = cosine_similarity(voices_[speaker], voice);
      if (speaker == 0 || match > best) {
        best = match;
        closest = speaker;
      }
    }
    return static_cast<std::int32_t>(closest);
  }

  [[nodiscard]] std::int32_t by_time(std::size_t observation) const {
    const std::set<std::int32_t>& over = talks_over_[observation];
    const bool over_all = over.size() == voices_.size();
    std::int32_t closest = kUngrouped;
    float least = 0.0f;
    for (std::size_t other = 0; other < founder_of_.size(); ++other) {
      const std::int32_t speaker = founder_of_[other];
      if (speaker == kUngrouped || (!over_all && over.contains(speaker))) continue;
      const float apart = seconds_apart(observations_[observation], observations_[other]);
      if (closest == kUngrouped || apart < least) {
        least = apart;
        closest = speaker;
      }
    }
    return closest;
  }

  const std::vector<SpeakerObservation>& observations_;
  std::vector<std::vector<float>> voices_;
  std::vector<std::int32_t> founder_of_;
  std::vector<std::set<std::int32_t>> talks_over_;
};

// Renumbers speakers in the order they first talk.
void number_by_first_speech(const std::vector<SpeakerObservation>& observations,
                            std::vector<std::int32_t>& speaker_of) {
  std::vector<std::size_t> by_start(observations.size());
  std::iota(by_start.begin(), by_start.end(), std::size_t{0});
  std::stable_sort(by_start.begin(), by_start.end(), [&](std::size_t left, std::size_t right) {
    return observations[left].first_start_sec < observations[right].first_start_sec;
  });
  std::map<std::int32_t, std::int32_t> number;
  for (const std::size_t observation : by_start) {
    number.emplace(speaker_of[observation], static_cast<std::int32_t>(number.size()));
  }
  for (std::int32_t& speaker : speaker_of) speaker = number.at(speaker);
}

}  // namespace

std::vector<std::int32_t> group_speaker_observations(
    const std::vector<SpeakerObservation>& observations,
    const std::set<std::pair<std::int32_t, std::int32_t>>& overlapping) {
  std::vector<std::int32_t> speaker_of(observations.size(), 0);
  const std::vector<std::size_t> founding = founding_observations(observations);
  if (founding.empty()) return speaker_of;

  const std::vector<std::vector<std::size_t>> speakers =
      speaker_groups(observations, voice_groups(observations, founding, overlapping));
  const ClosestSpeaker closest(observations, speakers, overlapping);
  for (std::size_t observation = 0; observation < observations.size(); ++observation) {
    speaker_of[observation] = closest.of(observation);
  }
  number_by_first_speech(observations, speaker_of);
  return speaker_of;
}

}  // namespace svp::audio::sherpa_diarization_internal
