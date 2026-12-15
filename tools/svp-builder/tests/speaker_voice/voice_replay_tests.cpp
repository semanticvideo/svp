// The validator's one-pass replay of speaker evidence against the plain
// definition of RC2 §16.2.8 policy steps 1 and 2, on random evidence, and
// how much work it does as a package grows.

#include "embedding_source_layers.hpp"
#include "embedding_test_package.hpp"
#include "speaker_voice/exclusive_speech.hpp"
#include "speaker_voice/voice_package.hpp"
#include "speaker_voice/voice_package_checks.hpp"
#include "speaker_voice/voice_package_contents.hpp"
#include "speaker_voice/voice_scenarios.hpp"
#include "speaker_voice/voice_sidecar.hpp"
#include "speaker_voice/voice_staging.hpp"
#include "speaker_voice/waveform_evidence.hpp"

#include "svp/audio/voice_selection/speaker_voice_selection.hpp"
#include "svp/package/package_layout.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <filesystem>
#include <functional>
#include <iostream>
#include <map>
#include <random>
#include <set>
#include <string>
#include <vector>

namespace {

namespace selection = svp::audio::voice_selection;
namespace voice = svp::validation::speaker_voice;
using namespace svp::builder::test;
using svp::validation::test::BuiltPackage;
using svp::validation::test::require;
using selection::SampleRange;

// --- The reference ---------------------------------------------------------------

std::vector<SampleRange> ranges_of(const std::vector<voice::SpeakerInterval>& intervals,
                                   const std::function<bool(std::size_t)>& wanted,
                                   const selection::VoiceSampleTimeline& timeline) {
  std::vector<SampleRange> ranges;
  for (const auto& interval : intervals) {
    if (!wanted(interval.speaker)) continue;
    if (const auto range =
            selection::sample_range_inside(interval.start_us, interval.end_us, timeline)) {
      ranges.push_back(*range);
    }
  }
  return ranges;
}

// Marks who speaks at every sample, then reads off where only `speaker` does.
std::vector<SampleRange> marked_exclusive_ranges(
    const std::vector<voice::SpeakerInterval>& intervals, std::size_t speaker,
    const selection::VoiceSampleTimeline& timeline) {
  std::vector<std::set<std::size_t>> speaking(
      static_cast<std::size_t>(timeline.analyzed_sample_count));
  for (const auto& interval : intervals) {
    if (const auto range =
            selection::sample_range_inside(interval.start_us, interval.end_us, timeline)) {
      for (auto sample = range->start; sample < range->end; ++sample) {
        speaking[static_cast<std::size_t>(sample)].insert(interval.speaker);
      }
    }
  }
  std::vector<SampleRange> ranges;
  for (std::int64_t sample = 0; sample < timeline.analyzed_sample_count; ++sample) {
    if (speaking[static_cast<std::size_t>(sample)] != std::set<std::size_t>{speaker}) continue;
    if (!ranges.empty() && ranges.back().end == sample) {
      ++ranges.back().end;
    } else {
      ranges.push_back({.start = sample, .end = sample + 1});
    }
  }
  return ranges;
}

// One speaker against everyone else, as the producer selects.
selection::SpeakerVoiceSelection producer_selection(
    const std::vector<voice::SpeakerInterval>& intervals, std::size_t speaker,
    const selection::VoiceSampleTimeline& timeline) {
  return selection::select_speaker_voice_samples(
      ranges_of(intervals, [&](std::size_t other) { return other == speaker; }, timeline),
      ranges_of(intervals, [&](std::size_t other) { return other != speaker; }, timeline),
      timeline.analyzed_sample_count, kVoicePolicy);
}

void require_same_selection(const std::vector<SampleRange>& exclusive,
                            const selection::SpeakerVoiceSelection& expected,
                            const selection::VoiceSampleTimeline& timeline,
                            const std::string& what) {
  const auto actual = selection::select_speaker_voice_samples(
      exclusive, {}, timeline.analyzed_sample_count, kVoicePolicy);
  require(actual.selected_ranges == expected.selected_ranges &&
              actual.eligible_sample_count == expected.eligible_sample_count &&
              actual.selected_sample_count == expected.selected_sample_count &&
              actual.meets_minimum == expected.meets_minimum,
          what + ": the selection is the producer's");
}

// --- Random evidence -------------------------------------------------------------

// Intervals whose ends are multiples of `step` samples from `origin`, so that
// ranges often touch, coincide, and reach past both ends of the audio.
std::vector<voice::SpeakerInterval> random_intervals(std::mt19937& random, std::size_t speakers,
                                                     std::size_t count, std::int64_t steps,
                                                     std::int64_t step_us) {
  std::uniform_int_distribution<std::size_t> speaker(0, speakers - 1);
  std::uniform_int_distribution<std::int64_t> start(-1, steps);
  std::uniform_int_distribution<std::int64_t> length(0, steps / 3 + 1);
  std::vector<voice::SpeakerInterval> intervals;
  for (std::size_t index = 0; index < count; ++index) {
    const std::int64_t first = start(random);
    intervals.push_back({.speaker = speaker(random),
                         .start_us = first * step_us,
                         .end_us = (first + length(random)) * step_us});
  }
  return intervals;
}

void compare(const std::vector<voice::SpeakerInterval>& intervals, std::size_t speakers,
             const selection::VoiceSampleTimeline& timeline, bool mark, const std::string& what) {
  const auto speech = voice::exclusive_speech(intervals, speakers, timeline);
  for (std::size_t speaker = 0; speaker < speakers; ++speaker) {
    const std::string who = what + ", speaker " + std::to_string(speaker);
    if (mark) {
      require(speech.ranges[speaker] == marked_exclusive_ranges(intervals, speaker, timeline),
              who + ": exclusive speech is where nobody else speaks");
    }
    require_same_selection(speech.ranges[speaker],
                           producer_selection(intervals, speaker, timeline), timeline, who);
  }
}

constexpr std::int64_t kRate = selection::kVoiceContractSampleRateHz;

void test_random_evidence() {
  std::mt19937 random(223);
  for (int round = 0; round < 2000; ++round) {
    const std::size_t speakers = 1 + random() % 6;
    const std::size_t count = random() % 16;
    const std::string what = "round " + std::to_string(round);
    // A few samples, compared sample by sample. 125 us is two samples.
    compare(random_intervals(random, speakers, count, 24, 125), speakers,
            {.sample_rate_hz = kRate, .media_time_origin_us = 0, .analyzed_sample_count = 40},
            true, what + " of samples");
    // Whole minutes across several selection windows, on an origin whose
    // conversion rounds.
    compare(random_intervals(random, speakers, count, 40, 20'000'000), speakers,
            {.sample_rate_hz = kRate,
             .media_time_origin_us = 33,
             .analyzed_sample_count = 700 * kRate},
            false, what + " of minutes");
  }
}

void test_overlaps_and_touching_ranges() {
  const selection::VoiceSampleTimeline timeline{
      .sample_rate_hz = kRate, .media_time_origin_us = 0, .analyzed_sample_count = 12 * kRate};
  const auto second = [](std::int64_t count) { return count * 1'000'000; };
  // Three speak during [4, 5); speaker 0's two ranges touch at 2, and speaker
  // 2 starts where speaker 1 ends.
  const std::vector<voice::SpeakerInterval> intervals{
      {0, second(0), second(2)}, {0, second(2), second(5)}, {1, second(3), second(6)},
      {2, second(4), second(5)}, {2, second(6), second(8)}};
  const auto speech = voice::exclusive_speech(intervals, 3, timeline);
  require(speech.ranges[0] == std::vector<SampleRange>{{0, 3 * kRate}} &&
              speech.ranges[1] == std::vector<SampleRange>{{5 * kRate, 6 * kRate}} &&
              speech.ranges[2] == std::vector<SampleRange>{{6 * kRate, 8 * kRate}},
          "three speakers, touching ranges");
  compare(intervals, 3, timeline, true, "three speakers");
}

// --- Packages --------------------------------------------------------------------

using PackageUse = std::function<void(voice::VoicePackage&)>;

// Hands over the validator's view of the package at `path`.
void read_package(const std::filesystem::path& path, const PackageUse& use) {
  const auto layout = svp::package::read_package_layout(path);
  require(layout.has_value(), "package readable");
  svp::validation::EmbeddingSourceLayers layers{path, layout.value()};
  voice::VoicePackage package{layers};
  use(package);
}

void with_package(const VoicePackageContents& contents, const std::string& name,
                  const PackageUse& use) {
  const BuiltPackage built{name, voice_package_spec(contents)};
  read_package(built.package(), use);
}

std::string speaker_id(std::size_t number) {
  std::string digits = std::to_string(number + 1);
  return "speaker_" + std::string(4 - std::min<std::size_t>(4, digits.size()), '0') + digits;
}

// `speakers` speakers on `microphones` microphone streams, in turn, each
// with `count / speakers` random words.
struct MicrophoneEvidence {
  VoicePackageContents contents;
  // By microphone, with the speaker numbers of the whole package.
  std::map<std::size_t, std::vector<voice::SpeakerInterval>> intervals;
};

MicrophoneEvidence microphone_evidence(std::mt19937& random, std::size_t speakers,
                                       std::size_t microphones, std::size_t count) {
  MicrophoneEvidence evidence{.contents = microphone_package(), .intervals = {}};
  auto& contents = evidence.contents;
  const auto speaker_row = contents.speakers.front();
  const auto word_row = contents.words.front();
  contents.speakers.clear();
  contents.words.clear();
  for (std::size_t number = 0; number < speakers; ++number) {
    auto row = speaker_row;
    row["id"] = speaker_id(number);
    row["source_audio_stream_id"] = microphone_stream_id(static_cast<int>(number % microphones));
    contents.speakers.push_back(row);
  }
  constexpr std::int64_t kSteps = 30;
  for (const auto& interval :
       random_intervals(random, speakers, count, kSteps, 1'000'000 * 3 / kSteps)) {
    auto word = word_row;
    word["id"] = "word_" + std::to_string(contents.words.size());
    word["speaker_id"] = speaker_id(interval.speaker);
    word["start_us"] = interval.start_us;
    word["end_us"] = interval.end_us;
    contents.words.push_back(word);
    evidence.intervals[interval.speaker % microphones].push_back(interval);
  }
  // The rows are never committed: only the evidence is read back.
  contents.voice_rows.clear();
  contents.chunks.clear();
  return evidence;
}

// Speakers on different microphones never overlap; on one microphone they do.
void test_random_microphones() {
  std::mt19937 random(224);
  constexpr std::size_t kMicrophones = 3;
  const selection::VoiceSampleTimeline timeline{
      .sample_rate_hz = kRate, .media_time_origin_us = 0, .analyzed_sample_count = kAnalyzedSamples};
  for (int round = 0; round < 25; ++round) {
    const std::size_t speakers = kMicrophones + random() % 7;
    const auto evidence = microphone_evidence(random, speakers, kMicrophones, 4 * speakers);
    const std::string what = "microphone round " + std::to_string(round);
    with_package(evidence.contents, "replay-microphones", [&](voice::VoicePackage& package) {
      voice::WaveformEvidence replay{package};
      require(replay.readable(), what + ": evidence readable");
      for (std::size_t number = 0; number < speakers; ++number) {
        const auto* ranges = replay.exclusive_ranges(speaker_id(number));
        require(ranges != nullptr, what + ": the speaker's microphone is confirmed");
        const auto stream = evidence.intervals.find(number % kMicrophones);
        require_same_selection(
            *ranges,
            producer_selection(stream != evidence.intervals.end()
                                   ? stream->second
                                   : std::vector<voice::SpeakerInterval>{},
                               number, timeline),
            timeline, what + ", speaker " + std::to_string(number));
      }
    });
  }
}

// Every interval is converted and swept once however many speakers ask, on
// one waveform and on several.
void test_work_grows_with_the_records() {
  std::mt19937 random(225);
  for (const std::size_t microphones : {std::size_t{1}, std::size_t{3}}) {
    for (const std::size_t speakers : {std::size_t{50}, std::size_t{100}, std::size_t{400}}) {
      const std::size_t intervals = 3 * speakers;
      const auto evidence = microphone_evidence(random, speakers, microphones, intervals);
      with_package(evidence.contents, "replay-growth", [&](voice::VoicePackage& package) {
        voice::WaveformEvidence replay{package};
        for (std::size_t number = 0; number < speakers; ++number) {
          require(replay.exclusive_ranges(speaker_id(number)) != nullptr, "evidence confirmed");
        }
        require(replay.work().converted_intervals == intervals &&
                    replay.work().swept_boundaries <= 2 * intervals,
                std::to_string(speakers) + " speakers convert and sweep each interval once");
      });
    }
  }
}

// Several sources open a full package once, and scan a sidecar's waveform
// records once.
void test_sources_share_one_read() {
  const auto confirm_all = [](voice::VoicePackage& package) {
    require(package.timelines().refs().size() > 1, "several sources");
    for (const auto& ref : package.timelines().refs()) {
      require(package.timelines().confirmed(ref).has_value(), ref + " is confirmed");
    }
    return package.timelines().work();
  };
  with_package(microphone_package(), "replay-sources", [&](voice::VoicePackage& package) {
    const auto work = confirm_all(package);
    require(work.packages_opened == 1 && work.waveform_scans == 0, "the package is opened once");
  });
  auto contents = microphone_package();
  contents.waveform = {
      {{"id", "waveform_000001"}, {"start_us", 0}, {"end_us", sample_time_us(kAnalyzedSamples)}}};
  with_voice_sidecar(contents, "replay-sidecar-sources", [&](const std::filesystem::path& path) {
    read_package(path, [&](voice::VoicePackage& package) {
      const auto work = confirm_all(package);
      require(work.packages_opened == 0 && work.waveform_scans == 1,
              "the waveform records are scanned once");
    });
  });
}

}  // namespace

int main() {
  try {
    test_overlaps_and_touching_ranges();
    test_random_evidence();
    test_random_microphones();
    test_work_grows_with_the_records();
    test_sources_share_one_read();
  } catch (const std::exception& error) {
    std::cerr << "FAILED: " << error.what() << '\n';
    return 1;
  }
  return 0;
}
