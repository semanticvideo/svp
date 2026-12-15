// run_sherpa_diarization from a WAV to words, over the controlled
// sherpa-onnx: who the speakers are never depends on how sherpa-onnx numbers
// them, and nobody's voice is measured while somebody else talks.

#include "controlled_sherpa.hpp"

#include "svp/audio/sherpa_diarization.hpp"

#include <algorithm>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <functional>
#include <numeric>
#include <set>
#include <string>
#include <vector>

namespace {

namespace fs = std::filesystem;
using namespace svp::audio;
using namespace svp::audio::sherpa_diarization_internal;
using svp::audio::test::ControlledSherpa;
using svp::audio::test::together;

constexpr std::int32_t kDimension = 16;
constexpr std::int64_t kSecond = kDiarizationSampleRate;
constexpr std::int16_t kAnn = 1;
constexpr std::int16_t kBen = 2;
constexpr std::int16_t kCat = 3;

struct Turn {
  std::int64_t samples = 0;
  std::int16_t level = 0;
};

// A scratch directory with a WAV and the model files diarization looks for.
class Scene {
 public:
  explicit Scene(const std::vector<Turn>& turns)
      : root_(fs::temp_directory_path() / fs::path("svp-diarization-speakers-tests")),
        turns_(turns) {
    fs::remove_all(root_);
    fs::create_directories(root_ / "sherpa-onnx-pyannote-segmentation-3-0");
    std::ofstream(root_ / "sherpa-onnx-pyannote-segmentation-3-0" / "model.onnx") << "model";
    std::ofstream(root_ / "3dspeaker_speech_eres2net_base_sv_zh-cn_3dspeaker_16k.onnx") << "model";
    write_wav();
  }
  ~Scene() { fs::remove_all(root_); }
  Scene(const Scene&) = delete;
  Scene& operator=(const Scene&) = delete;

  // One word in the middle of every turn somebody takes.
  [[nodiscard]] std::vector<AsrWord> words() const {
    std::vector<AsrWord> words;
    std::int64_t start = 0;
    for (const Turn& turn : turns_) {
      if (turn.level != 0) {
        words.push_back({.text = "word",
                         .start_us = microseconds(start + turn.samples / 3),
                         .end_us = microseconds(start + 2 * turn.samples / 3),
                         .confidence = 0.5});
      }
      start += turn.samples;
    }
    return words;
  }

  [[nodiscard]] SherpaDiarizationResult diarize() const {
    SherpaDiarizationResult result = run_sherpa_diarization(
        wav(), root_, {.segmentation = 1, .embedding = 1}, words());
    assert(result.ran);
    return result;
  }

  // Who talks at sample `sample`.
  [[nodiscard]] std::int16_t level_at(std::int64_t sample) const {
    for (const Turn& turn : turns_) {
      if (sample < turn.samples) return turn.level;
      sample -= turn.samples;
    }
    return 0;
  }

 private:
  static std::int64_t microseconds(std::int64_t samples) {
    return samples * 1'000'000 / kDiarizationSampleRate;
  }
  [[nodiscard]] fs::path wav() const { return root_ / "audio.wav"; }

  void write_wav() const {
    std::vector<std::int16_t> samples;
    for (const Turn& turn : turns_) {
      samples.insert(samples.end(), static_cast<std::size_t>(turn.samples), turn.level);
    }
    const auto bytes = static_cast<std::uint32_t>(samples.size() * sizeof(std::int16_t));
    std::ofstream output(wav(), std::ios::binary);
    const auto number = [&](std::uint32_t value, int size) {
      for (int index = 0; index < size; ++index) output.put(static_cast<char>(value >> (8 * index)));
    };
    output << "RIFF";
    number(36 + bytes, 4);
    output << "WAVEfmt ";
    number(16, 4);
    number(1, 2);
    number(1, 2);
    number(kDiarizationSampleRate, 4);
    number(kDiarizationSampleRate * 2, 4);
    number(2, 2);
    number(16, 2);
    output << "data";
    number(bytes, 4);
    output.write(reinterpret_cast<const char*>(samples.data()), bytes);
  }

  fs::path root_;
  std::vector<Turn> turns_;
};

// Three people without a pause between them, sometimes over each other, in
// turns that never line up with the pieces, over more than one window.
std::vector<Turn> lively_talk() {
  std::vector<Turn> turns;
  for (int round = 0; round < 30; ++round) {
    turns.insert(turns.end(), {{2 * kSecond + 700, kAnn},
                               {3 * kSecond / 10, together(kAnn, kBen)},
                               {3 * kSecond + 1300, kBen},
                               {kSecond / 2, together(kBen, kCat)},
                               {2 * kSecond, kCat},
                               {3 * kSecond / 4, kAnn},
                               {2 * kSecond + 100, kCat}});
  }
  return turns;
}

bool same_segments(const std::vector<SherpaDiarizationSegment>& left,
                   const std::vector<SherpaDiarizationSegment>& right) {
  return std::equal(left.begin(), left.end(), right.begin(), right.end(),
                    [](const auto& a, const auto& b) {
                      return a.start_sec == b.start_sec && a.end_sec == b.end_sec &&
                             a.speaker_id == b.speaker_id;
                    });
}

bool same_observations(const std::vector<DiarizationVoiceObservation>& left,
                       const std::vector<DiarizationVoiceObservation>& right) {
  return std::equal(left.begin(), left.end(), right.begin(), right.end(),
                    [](const auto& a, const auto& b) {
                      return a.window_index == b.window_index &&
                             a.observation_ordinal == b.observation_ordinal &&
                             a.sampled_ranges == b.sampled_ranges && a.status == b.status &&
                             a.embedding == b.embedding && a.final_tracks == b.final_tracks;
                    });
}

std::int32_t speaker_count(const SherpaDiarizationResult& result) {
  std::set<std::int32_t> speakers;
  for (const auto& segment : result.segments) speakers.insert(segment.speaker_id);
  return static_cast<std::int32_t>(speakers.size());
}

void test_speaker_numbers_never_matter() {
  const Scene scene(lively_talk());
  ControlledSherpa sherpa(kDimension);
  const SherpaDiarizationResult expected = scene.diarize();
  assert(sherpa.diarization_calls > kDiarizationWindowSamples / kMaxDiarizationChunkSamples);
  assert(expected.final_speaker_count == 3);

  const std::vector<std::function<std::vector<std::int32_t>(std::size_t, std::size_t)>> labelings{
      [](std::size_t, std::size_t speakers) {
        std::vector<std::int32_t> labels(speakers);
        std::iota(labels.rbegin(), labels.rend(), 0);
        return labels;
      },
      // Another rotation in every piece.
      [](std::size_t call, std::size_t speakers) {
        std::vector<std::int32_t> labels(speakers);
        for (std::size_t speaker = 0; speaker < speakers; ++speaker) {
          labels[speaker] = static_cast<std::int32_t>((speaker + call) % speakers);
        }
        return labels;
      }};
  for (const auto& labeling : labelings) {
    sherpa.speaker_labels = labeling;
    sherpa.diarization_calls = 0;
    const SherpaDiarizationResult actual = scene.diarize();
    assert(actual.final_speaker_count == expected.final_speaker_count);
    assert(actual.preliminary_cluster_count == expected.preliminary_cluster_count);
    assert(same_segments(actual.segments, expected.segments));
    assert(same_segments(actual.preliminary_segments, expected.preliminary_segments));
    assert(same_observations(actual.voice_observations, expected.voice_observations));
    assert(actual.final_speaker_fingerprints == expected.final_speaker_fingerprints);
    assert(actual.segment_fingerprint_similarities == expected.segment_fingerprint_similarities);
    assert(actual.word_speaker_assignments == expected.word_speaker_assignments);
  }
}

// A piece's end can cut somebody's speech to less than diarization keeps as a
// segment, and nothing then says they talk over the rest of it.
constexpr auto kUnseenAtEdge =
    static_cast<std::int64_t>(kMinClippedSegmentDuration * kDiarizationSampleRate) + 1;

// Every observation is one person, measured only while nobody else talks,
// and every person has one speaker of their own.
void test_each_voice_is_measured_alone() {
  const Scene scene(lively_talk());
  const ControlledSherpa sherpa(kDimension);
  const SherpaDiarizationResult result = scene.diarize();
  std::set<std::pair<std::int16_t, std::int32_t>> speaker_of_person;
  for (const DiarizationVoiceObservation& observation : result.voice_observations) {
    assert(observation.final_tracks.size() == 1);
    for (const DiarizationSampleRange& range : observation.sampled_ranges) {
      assert(range.end - range.start <= kMaxDiarizationChunkSamples);
      for (std::int64_t sample = range.start + kUnseenAtEdge; sample < range.end - kUnseenAtEdge;
           ++sample) {
        const std::int16_t person = scene.level_at(sample);
        assert(person == kAnn || person == kBen || person == kCat);
        speaker_of_person.emplace(person, observation.final_tracks.front());
      }
    }
  }
  assert((speaker_of_person ==
          std::set<std::pair<std::int16_t, std::int32_t>>{{kAnn, 0}, {kBen, 1}, {kCat, 2}}));
}

// Back and forth without a pause: the piece's numbers carry nobody over.
void test_talk_without_pauses_is_not_merged() {
  std::vector<Turn> turns;
  for (int round = 0; round < 10; ++round) {
    turns.push_back({4 * kSecond, round % 2 == 0 ? kAnn : kBen});
  }
  const Scene scene(turns);
  const ControlledSherpa sherpa(kDimension);
  const SherpaDiarizationResult result = scene.diarize();
  assert(result.final_speaker_count == 2 && speaker_count(result) == 2);
  for (std::size_t word = 0; word < result.word_speaker_assignments.size(); ++word) {
    assert(result.word_speaker_assignments[word] ==
           (word % 2 == 0 ? "speaker_0001" : "speaker_0002"));
  }
}

void test_one_person_is_one_speaker_however_long() {
  const Scene scene({{320 * kSecond, kAnn}, {12 * kSecond, 0}, {40 * kSecond, kAnn}});
  const ControlledSherpa sherpa(kDimension);
  const SherpaDiarizationResult result = scene.diarize();
  assert(result.final_speaker_count == 1 && speaker_count(result) == 1);
  assert(result.voice_observations.size() > 1);
}

// Nobody is ever heard alone, or no voice can be measured: every word still
// has a speaker.
void test_no_voice_to_go_by() {
  {
    const Scene scene({{12 * kSecond, together(kAnn, kBen)}});
    const ControlledSherpa sherpa(kDimension);
    const SherpaDiarizationResult result = scene.diarize();
    assert(sherpa.diarization_calls > 0 && result.final_speaker_count == 1);
    for (const DiarizationVoiceObservation& observation : result.voice_observations) {
      assert(observation.status == DiarizationEmbeddingStatus::below_minimum &&
             observation.sampled_ranges.empty());
    }
  }
  for (const bool loads : {false, true}) {
    const Scene scene({{4 * kSecond, kAnn}, {4 * kSecond, kBen}});
    ControlledSherpa sherpa(kDimension);
    sherpa.extractor_loads = loads;
    sherpa.extractor_returns = false;
    const SherpaDiarizationResult result = scene.diarize();
    assert(result.final_speaker_count == 1 && speaker_count(result) == 1);
    assert(result.blockers.empty() == loads);
    for (const DiarizationVoiceObservation& observation : result.voice_observations) {
      assert(observation.status == (loads ? DiarizationEmbeddingStatus::extractor_failed
                                          : DiarizationEmbeddingStatus::not_computed));
    }
  }
}

void test_no_speech() {
  const Scene scene({{20 * kSecond, 0}});
  const ControlledSherpa sherpa(kDimension);
  const SherpaDiarizationResult result = scene.diarize();
  assert(result.final_speaker_count == 0 && result.segments.empty() &&
         result.voice_observations.empty());
}

}  // namespace

int main() {
  test_speaker_numbers_never_matter();
  test_each_voice_is_measured_alone();
  test_talk_without_pauses_is_not_merged();
  test_one_person_is_one_speaker_however_long();
  test_no_voice_to_go_by();
  test_no_speech();
  return 0;
}
