// How observations become final speakers (speaker_grouping.hpp), on made-up
// voices whose likeness is exact: no recording and no model.

#include "sherpa_diarization/speaker_grouping.hpp"

#include <cassert>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <map>
#include <set>
#include <utility>
#include <vector>

namespace {

using namespace svp::audio;
using namespace svp::audio::sherpa_diarization_internal;

using Overlaps = std::set<std::pair<std::int32_t, std::int32_t>>;
using Speakers = std::vector<std::int32_t>;

// Clear of a threshold without naming a value of its own.
constexpr double kClear = 0.05;

// A recording of people whose voices match exactly as it says: any two
// measurements of one person have the similarity `own` (unless match_own says
// otherwise for them), and any two of different people `between`.
class Recording {
 public:
  Recording(double own, double between) : own_(own), between_(between) {}

  // `person`'s measurements match each other at `own` from here on.
  void match_own(int person, double own) { own_of_[person] = own; }

  // `person` talks for `clean` samples nobody overlaps, right after whoever
  // talked last. Returns the observation.
  std::int32_t talk(int person, std::int64_t clean) {
    const auto special = own_of_.find(person);
    const double own = special == own_of_.end() ? own_ : special->second;
    std::vector<float> voice(kDimension, 0.0f);
    voice[0] = static_cast<float>(std::sqrt(between_));
    voice[1 + static_cast<std::size_t>(person)] = static_cast<float>(std::sqrt(own - between_));
    // What only this measurement has.
    voice.at(kPeople + 1 + observations.size()) = static_cast<float>(std::sqrt(1.0 - own));
    SpeakerObservation& observation = add(clean);
    observation.voice.status = DiarizationEmbeddingStatus::embedded;
    observation.voice.embedding = std::move(voice);
    observation.voice.sample_ranges = {{0, clean}};
    return last();
  }

  // Somebody talks for `samples` without giving a voice.
  std::int32_t talk_without_voice(DiarizationEmbeddingStatus status, std::int64_t samples) {
    SpeakerObservation& observation = add(samples);
    observation.voice.status = status;
    if (status == DiarizationEmbeddingStatus::extractor_failed) {
      observation.voice.sample_ranges = {{0, samples}};
    }
    return last();
  }

  // The last observation talks at the same time as `other`.
  void over(std::int32_t other) {
    const SpeakerObservation& below = observations[static_cast<std::size_t>(other)];
    SpeakerObservation& observation = observations.back();
    const float length = observation.last_end_sec - observation.first_start_sec;
    observation.first_start_sec = below.first_start_sec;
    observation.last_end_sec = below.first_start_sec + length;
    overlapping.emplace(other, last());
  }

  void pause(float seconds) { now_ += seconds; }

  [[nodiscard]] Speakers speakers() const {
    return group_speaker_observations(observations, overlapping);
  }

  std::vector<SpeakerObservation> observations;
  Overlaps overlapping;

 private:
  static constexpr std::size_t kPeople = 8;
  static constexpr std::size_t kDimension = 512;

  SpeakerObservation& add(std::int64_t samples) {
    SpeakerObservation observation;
    observation.first_start_sec = now_;
    now_ += static_cast<float>(samples) / static_cast<float>(kDiarizationSampleRate);
    observation.last_end_sec = now_;
    observations.push_back(observation);
    return observations.back();
  }
  [[nodiscard]] std::int32_t last() const {
    return static_cast<std::int32_t>(observations.size()) - 1;
  }

  double own_;
  std::map<int, double> own_of_;
  double between_;
  float now_ = 0.0f;
};

constexpr std::int64_t kStarts = kMinVoiceToStartSpeakerSamples;
constexpr std::int64_t kTooShort = kMinVoiceToStartSpeakerSamples - 1;
// How loosely one person's measurements may match in a recording.
constexpr double kOwnMatches[] = {0.95, 0.7, 0.5};

// What counts is the match relative to each voice's own, not its size.
void test_people_are_told_apart_relative_to_their_own_match() {
  for (const double own : kOwnMatches) {
    for (const bool same : {false, true}) {
      const double share = kMinRelativeVoiceMatch + (same ? kClear : -kClear);
      Recording recording(own, own * share);
      for (int turn = 0; turn < 12; ++turn) recording.talk(turn % 3, kStarts);
      const Speakers speakers = recording.speakers();
      for (int turn = 0; turn < 12; ++turn) {
        assert(speakers[static_cast<std::size_t>(turn)] == (same ? 0 : turn % 3));
      }
    }
  }
}

// One person always sounds alike and the other varies. The match between them
// is enough for the one who varies, not for the one who does not.
void test_match_must_reach_both_voices_own() {
  const double tight = kOwnMatches[0];
  const double loose = kOwnMatches[2];
  const double between = kMinRelativeVoiceMatch * (tight + loose) / 2.0;
  assert(between > kMinVoiceMatch && between < loose);
  for (const int varies : {0, 1}) {
    Recording recording(tight, between);
    recording.match_own(varies, loose);
    for (int turn = 0; turn < 8; ++turn) recording.talk(turn % 2, kStarts);
    assert((recording.speakers() == Speakers{0, 1, 0, 1, 0, 1, 0, 1}));
  }
  // Two people who both vary that much would be one voice.
  Recording both(loose, between);
  for (int turn = 0; turn < 8; ++turn) both.talk(turn % 2, kStarts);
  assert(both.speakers() == Speakers(8, 0));
}

void test_one_person_across_many_pieces_stays_one() {
  for (const double own : kOwnMatches) {
    Recording recording(own, 0.0);
    for (int piece = 0; piece < 200; ++piece) recording.talk(0, kStarts + 1000 * (piece % 7));
    assert(recording.speakers() == Speakers(200, 0));
  }
}

// Two single measurements have no own match: only the floor decides.
void test_floor_between_single_measurements() {
  for (const bool joins : {false, true}) {
    Recording recording(1.0, kMinVoiceMatch + (joins ? kClear : -kClear));
    recording.talk(0, kMinSpeakerSpeechSamples);
    recording.talk(1, kMinSpeakerSpeechSamples);
    assert(recording.speakers() == (joins ? Speakers{0, 0} : Speakers{0, 1}));
  }
}

// The floor also holds for voices that barely match themselves.
void test_floor_holds_for_loose_voices() {
  const double own = kMinVoiceMatch + kClear;
  const double between = kMinVoiceMatch - kClear;
  assert(between > own * kMinRelativeVoiceMatch);
  Recording recording(own, between);
  for (int turn = 0; turn < 8; ++turn) recording.talk(turn % 2, kStarts);
  assert((recording.speakers() == Speakers{0, 1, 0, 1, 0, 1, 0, 1}));
}

// Two voices that could not match better still are two people when they talk
// at once, and so are the groups they belong to.
void test_people_who_overlap_stay_apart() {
  Recording recording(1.0, 1.0);
  const std::int32_t first = recording.talk(0, kMinSpeakerSpeechSamples);
  const std::int32_t second = recording.talk(1, kMinSpeakerSpeechSamples);
  recording.over(first);
  const Speakers speakers = recording.speakers();
  assert(speakers[static_cast<std::size_t>(first)] != speakers[static_cast<std::size_t>(second)]);

  // Without the overlap the same voices are one person, pause or none.
  Recording apart(1.0, 1.0);
  apart.talk(0, kMinSpeakerSpeechSamples);
  apart.talk(1, kMinSpeakerSpeechSamples);
  assert((apart.speakers() == Speakers{0, 0}));
}

void test_short_speech_starts_nobody_and_goes_to_the_closest_voice() {
  Recording recording(0.9, 0.1);
  for (int turn = 0; turn < 4; ++turn) recording.talk(turn % 2, kStarts);
  recording.talk(1, kTooShort);
  recording.talk(0, kTooShort);
  // Many short turns never add up to a speaker.
  for (int turn = 0; turn < 5; ++turn) recording.talk(2, kTooShort);
  const Speakers speakers = recording.speakers();
  assert(speakers[4] == 1 && speakers[5] == 0);
  assert(std::set<std::int32_t>(speakers.begin(), speakers.end()).size() == 2);
}

void test_a_group_with_little_speech_is_no_speaker() {
  for (const std::int64_t speech : {kMinSpeakerSpeechSamples - 1, kMinSpeakerSpeechSamples}) {
    Recording recording(0.9, 0.1);
    recording.talk(0, kMinSpeakerSpeechSamples);
    recording.talk(1, speech);
    const bool speaker = speech >= kMinSpeakerSpeechSamples;
    assert(recording.speakers() == (speaker ? Speakers{0, 1} : Speakers{0, 0}));
  }
}

// With no observation long enough to start a speaker, every voice takes part.
void test_nobody_says_enough_to_start_a_speaker() {
  Recording recording(0.9, 0.1);
  const std::int64_t turns = 2 * (kMinSpeakerSpeechSamples / kTooShort + 1);
  for (int turn = 0; turn < turns; ++turn) recording.talk(turn % 2, kTooShort);
  const Speakers speakers = recording.speakers();
  for (std::size_t turn = 0; turn < speakers.size(); ++turn) {
    assert(speakers[turn] == static_cast<std::int32_t>(turn % 2));
  }
}

void test_nobody_says_enough_to_be_a_speaker() {
  Recording recording(0.9, 0.1);
  recording.talk(0, kStarts);
  recording.talk(1, kStarts + 1);
  assert((recording.speakers() == Speakers{0, 0}));
}

void test_one_observation_and_none() {
  for (const std::int64_t speech : {kMinSpeakerSpeechSamples, kTooShort}) {
    Recording recording(0.9, 0.1);
    recording.talk(0, speech);
    assert((recording.speakers() == Speakers{0}));
  }
  assert(Recording(0.9, 0.1).speakers().empty());
}

// Speech without a voice goes to whoever talks closest to it, but not to
// somebody it talks over while there is anybody else.
void test_speech_without_a_voice_goes_to_the_closest_in_time() {
  for (const DiarizationEmbeddingStatus status :
       {DiarizationEmbeddingStatus::below_minimum, DiarizationEmbeddingStatus::extractor_failed}) {
    Recording recording(0.9, 0.1);
    recording.talk(0, kMinSpeakerSpeechSamples);
    recording.pause(10.0f);
    recording.talk_without_voice(status, kTooShort);
    recording.talk(1, kMinSpeakerSpeechSamples);
    assert((recording.speakers() == Speakers{0, 1, 1}));
  }

  Recording over_one(0.9, 0.1);
  over_one.talk(0, kMinSpeakerSpeechSamples);
  over_one.pause(10.0f);
  const std::int32_t second = over_one.talk(1, kMinSpeakerSpeechSamples);
  over_one.talk_without_voice(DiarizationEmbeddingStatus::below_minimum, kTooShort);
  over_one.over(second);
  assert((over_one.speakers() == Speakers{0, 1, 0}));

  Recording over_everybody(0.9, 0.1);
  const std::int32_t only = over_everybody.talk(0, kMinSpeakerSpeechSamples);
  over_everybody.talk_without_voice(DiarizationEmbeddingStatus::below_minimum, kTooShort);
  over_everybody.over(only);
  assert((over_everybody.speakers() == Speakers{0, 0}));
}

// Somebody never heard alone goes to the voice heard under the others, starts
// no speaker however long they talk, and has no voice of their own.
void test_overlapped_speech_only_finds_the_closest_voice() {
  Recording recording(0.9, 0.1);
  const std::int32_t first = recording.talk(0, kMinSpeakerSpeechSamples);
  const std::int32_t second = recording.talk(1, kMinSpeakerSpeechSamples);
  for (const std::int32_t heard : {first, second}) {
    recording.talk_without_voice(DiarizationEmbeddingStatus::below_minimum,
                                 2 * kMinSpeakerSpeechSamples);
    recording.observations.back().overlapped_voice =
        recording.observations[static_cast<std::size_t>(heard)].voice.embedding;
    recording.over(first);
  }
  assert((recording.speakers() == Speakers{0, 1, 0, 1}));
}

void test_no_voice_at_all() {
  Recording recording(0.9, 0.1);
  for (const DiarizationEmbeddingStatus status :
       {DiarizationEmbeddingStatus::not_computed, DiarizationEmbeddingStatus::below_minimum,
        DiarizationEmbeddingStatus::extractor_failed}) {
    recording.talk_without_voice(status, kMinSpeakerSpeechSamples);
  }
  recording.over(0);
  assert(recording.speakers() == Speakers(3, 0));
}

// Speakers are numbered by when they first talk, not by which observation
// comes first.
void test_speakers_are_numbered_as_they_first_talk() {
  Recording recording(0.9, 0.1);
  for (int turn = 0; turn < 6; ++turn) recording.talk(turn % 3, kMinSpeakerSpeechSamples);
  std::swap(recording.observations[0], recording.observations[5]);
  assert((recording.speakers() == Speakers{2, 1, 2, 0, 1, 0}));
}

}  // namespace

int main() {
  test_people_are_told_apart_relative_to_their_own_match();
  test_match_must_reach_both_voices_own();
  test_one_person_across_many_pieces_stays_one();
  test_floor_between_single_measurements();
  test_floor_holds_for_loose_voices();
  test_people_who_overlap_stay_apart();
  test_short_speech_starts_nobody_and_goes_to_the_closest_voice();
  test_a_group_with_little_speech_is_no_speaker();
  test_nobody_says_enough_to_start_a_speaker();
  test_nobody_says_enough_to_be_a_speaker();
  test_one_observation_and_none();
  test_speech_without_a_voice_goes_to_the_closest_in_time();
  test_overlapped_speech_only_finds_the_closest_voice();
  test_no_voice_at_all();
  test_speakers_are_numbered_as_they_first_talk();
  return 0;
}
