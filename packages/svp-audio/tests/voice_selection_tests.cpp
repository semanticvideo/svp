#include "svp/audio/voice_selection/speaker_voice_selection.hpp"
#include "svp/audio/voice_selection/voice_observation_evidence.hpp"
#include "svp/audio/voice_selection/voice_sample_range.hpp"
#include "svp/audio/voice_selection/voice_selection_policy.hpp"

#include <algorithm>
#include <cassert>
#include <cstdint>
#include <limits>
#include <vector>

namespace {

using namespace svp::audio::voice_selection;

constexpr auto kPolicy = kBoundedFinalSpeakerPcmV1;
// Large enough that clamping never interferes unless a test asks for it.
constexpr std::int64_t kWideExtent = 10 * kPolicy.window_grid_samples;

VoiceSampleTimeline contract_timeline(std::int64_t origin_us = 0,
                                      std::int64_t analyzed = kWideExtent) {
  return VoiceSampleTimeline{.sample_rate_hz = kVoiceContractSampleRateHz,
                             .media_time_origin_us = origin_us,
                             .analyzed_sample_count = analyzed};
}

// Microseconds covered by `samples` samples at the contract rate.
std::int64_t microseconds_of(std::int64_t samples) {
  return samples * 1'000'000 / kVoiceContractSampleRateHz;
}

void test_policy_bounds() {
  assert(check_voice_selection_policy(kPolicy) == VoiceSelectionPolicyDefect::none);

  auto below_floor = kPolicy;
  below_floor.min_selected_speech_samples = kVoiceExtractorContentFloorSamples - 1;
  assert(check_voice_selection_policy(below_floor) ==
         VoiceSelectionPolicyDefect::selected_minimum_below_extractor_floor);

  auto at_floor = kPolicy;
  at_floor.min_selected_speech_samples = kVoiceExtractorContentFloorSamples;
  assert(check_voice_selection_policy(at_floor) == VoiceSelectionPolicyDefect::none);

  auto span_over_visit = kPolicy;
  span_over_visit.min_span_samples = kPolicy.max_samples_per_window_visit + 1;
  assert(check_voice_selection_policy(span_over_visit) ==
         VoiceSelectionPolicyDefect::span_minimum_above_visit_cap);

  auto visit_over_file = kPolicy;
  visit_over_file.max_samples_per_window_visit = kPolicy.max_file_samples + 1;
  assert(check_voice_selection_policy(visit_over_file) ==
         VoiceSelectionPolicyDefect::visit_cap_above_file_cap);

  auto visit_over_grid = kPolicy;
  visit_over_grid.window_grid_samples = kPolicy.max_samples_per_window_visit - 1;
  assert(check_voice_selection_policy(visit_over_grid) ==
         VoiceSelectionPolicyDefect::visit_cap_above_window_grid);

  auto minimum_over_file = kPolicy;
  minimum_over_file.min_selected_speech_samples = kPolicy.max_file_samples + 1;
  assert(check_voice_selection_policy(minimum_over_file) ==
         VoiceSelectionPolicyDefect::selected_minimum_above_file_cap);

  auto zero = kPolicy;
  zero.window_grid_samples = 0;
  assert(check_voice_selection_policy(zero) == VoiceSelectionPolicyDefect::nonpositive_value);
}

void test_sample_range_rounds_inward_and_clamps() {
  const auto timeline = contract_timeline();
  const std::int64_t sample_us = microseconds_of(2) / 2;  // 62 us, below one sample period

  // Whole samples inside the interval only: start up, end down.
  const auto inside = sample_range_inside(sample_us, 3 * sample_us + 2, timeline);
  assert(inside.has_value());
  assert((*inside == SampleRange{.start = 1, .end = 3}));

  // An interval that holds no whole sample is empty.
  assert(!sample_range_inside(1, sample_us, timeline).has_value());

  // Exact sample boundaries are kept as is.
  const auto exact = sample_range_inside(0, microseconds_of(2), timeline);
  assert(exact.has_value() && (*exact == SampleRange{.start = 0, .end = 2}));

  // The media-time origin is applied before rounding.
  const std::int64_t origin = 1'000'000;
  const auto shifted =
      sample_range_inside(origin, origin + microseconds_of(2), contract_timeline(origin));
  assert(shifted.has_value() && (*shifted == SampleRange{.start = 0, .end = 2}));

  // Clamped to the analyzed extent.
  const auto clamped =
      sample_range_inside(-microseconds_of(10), microseconds_of(500), contract_timeline(0, 100));
  assert(clamped.has_value() && (*clamped == SampleRange{.start = 0, .end = 100}));
  assert(!sample_range_inside(microseconds_of(200), microseconds_of(300),
                              contract_timeline(0, 100))
              .has_value());

  assert(!sample_range_inside(0, 1'000, VoiceSampleTimeline{}).has_value());
}

void test_media_envelope_rounds_outward() {
  const auto timeline = contract_timeline();
  // Samples 1..3 start at 62.5 us and end at 187.5 us.
  const std::vector<SampleRange> odd{{.start = 1, .end = 3}};
  const auto envelope = media_envelope_of(odd, timeline);
  assert(envelope.has_value());
  assert(envelope->start_us == microseconds_of(2) / 2);
  assert(envelope->end_us == microseconds_of(3) + 1);

  // Sample-aligned ranges map exactly, with the origin applied.
  const std::int64_t origin = 5'000;
  const std::vector<SampleRange> two{{.start = 16'000, .end = 16'800},
                                     {.start = 32'000, .end = 48'000}};
  const auto aligned = media_envelope_of(two, contract_timeline(origin));
  assert(aligned.has_value());
  assert(aligned->start_us == origin + microseconds_of(16'000));
  assert(aligned->end_us == origin + microseconds_of(48'000));

  assert(!media_envelope_of({}, timeline).has_value());
}

void test_single_window_uses_full_budget_over_repeated_visits() {
  const std::vector<SampleRange> speaker{{.start = 0, .end = 2 * kPolicy.max_file_samples}};
  const auto selection = select_speaker_voice_samples(speaker, {}, kWideExtent);
  assert(selection.eligible_sample_count == 2 * kPolicy.max_file_samples);
  assert(selection.selected_sample_count == kPolicy.max_file_samples);
  assert(selection.selected_ranges.size() == 1);
  assert((selection.selected_ranges.front() ==
          SampleRange{.start = 0, .end = kPolicy.max_file_samples}));
  assert(selection.meets_minimum);
}

void test_every_populated_window_contributes_before_any_repeats() {
  const auto grid = kPolicy.window_grid_samples;
  const auto long_span = 2 * kPolicy.max_samples_per_window_visit;
  const std::vector<SampleRange> speaker{{.start = 0, .end = long_span},
                                         {.start = grid, .end = grid + long_span}};
  const auto selection = select_speaker_voice_samples(speaker, {}, kWideExtent);
  const std::vector<SampleRange> expected{
      {.start = 0, .end = kPolicy.max_samples_per_window_visit},
      {.start = grid, .end = grid + kPolicy.max_samples_per_window_visit}};
  assert(selection.selected_ranges == expected);
  assert(selection.selected_sample_count == kPolicy.max_file_samples);
}

void test_overlap_with_other_speakers_is_subtracted() {
  const auto span = kPolicy.min_span_samples;
  // Own evidence [0, 6 spans), another speaker over [2 spans, 3 spans).
  const std::vector<SampleRange> speaker{{.start = 0, .end = 6 * span}};
  const std::vector<SampleRange> other{{.start = 2 * span, .end = 3 * span}};
  const auto selection = select_speaker_voice_samples(speaker, other, kWideExtent);
  assert(selection.eligible_sample_count == 5 * span);
  const std::vector<SampleRange> expected{{.start = 0, .end = 2 * span},
                                          {.start = 3 * span, .end = 6 * span}};
  assert(selection.selected_ranges == expected);
}

void test_short_fragments_and_grid_slivers_are_dropped() {
  const auto span = kPolicy.min_span_samples;
  const std::vector<SampleRange> too_short{{.start = 0, .end = span - 1}};
  const auto none = select_speaker_voice_samples(too_short, {}, kWideExtent);
  assert(none.eligible_sample_count == 0);
  assert(none.selected_ranges.empty());
  assert(!none.meets_minimum);

  // A range crossing the window grid is cut there; the sliver before the
  // boundary is shorter than the span minimum.
  const auto grid = kPolicy.window_grid_samples;
  const std::vector<SampleRange> crossing{{.start = grid - (span - 1), .end = grid + 2 * span}};
  const auto cut = select_speaker_voice_samples(crossing, {}, kWideExtent);
  assert(cut.eligible_sample_count == 2 * span);
  assert((cut.selected_ranges == std::vector<SampleRange>{{.start = grid, .end = grid + 2 * span}}));
}

void test_touching_same_speaker_ranges_are_unioned() {
  const auto half = kPolicy.min_span_samples / 2 + 1;
  const std::vector<SampleRange> touching{{.start = 0, .end = half},
                                          {.start = half, .end = 2 * half}};
  const auto selection = select_speaker_voice_samples(touching, {}, kWideExtent);
  assert(selection.eligible_sample_count == 2 * half);
  assert((selection.selected_ranges == std::vector<SampleRange>{{.start = 0, .end = 2 * half}}));
}

void test_take_shorter_than_span_minimum_is_skipped() {
  const auto grid = kPolicy.window_grid_samples;
  const auto visit = kPolicy.max_samples_per_window_visit;
  // After the first two windows, the remaining budget is below the span
  // minimum, so the third window's take is skipped.
  const auto second = kPolicy.max_file_samples - visit - (kPolicy.min_span_samples - 1);
  const std::vector<SampleRange> speaker{{.start = 0, .end = visit},
                                         {.start = grid, .end = grid + second},
                                         {.start = 2 * grid, .end = 2 * grid + visit}};
  const auto selection = select_speaker_voice_samples(speaker, {}, kWideExtent);
  assert(selection.selected_sample_count == visit + second);
  assert(selection.selected_ranges.size() == 2);
}

void test_insufficient_speech_below_selected_minimum() {
  auto policy = kPolicy;
  policy.min_selected_speech_samples = 3 * kPolicy.min_span_samples;
  const std::vector<SampleRange> speaker{{.start = 0, .end = 2 * kPolicy.min_span_samples}};
  const auto selection = select_speaker_voice_samples(speaker, {}, kWideExtent, policy);
  assert(selection.selected_sample_count == 2 * kPolicy.min_span_samples);
  assert(!selection.meets_minimum);
}

void test_input_order_does_not_change_selection() {
  const auto grid = kPolicy.window_grid_samples;
  std::vector<SampleRange> speaker{{.start = grid + 10, .end = grid + 90'000},
                                   {.start = 0, .end = 30'000},
                                   {.start = 40'000, .end = 120'000},
                                   {.start = 3 * grid, .end = 3 * grid + 5'000}};
  const std::vector<SampleRange> other{{.start = 50'000, .end = 52'000}};
  const auto expected = select_speaker_voice_samples(speaker, other, kWideExtent);
  std::reverse(speaker.begin(), speaker.end());
  const auto reversed = select_speaker_voice_samples(speaker, other, kWideExtent);
  assert(reversed.selected_ranges == expected.selected_ranges);
  assert(reversed.eligible_sample_count == expected.eligible_sample_count);
}

void test_selection_is_clamped_to_analyzed_extent() {
  const std::vector<SampleRange> speaker{{.start = 0, .end = 10 * kPolicy.min_span_samples}};
  const auto extent = 4 * kPolicy.min_span_samples;
  const auto selection = select_speaker_voice_samples(speaker, {}, extent);
  assert(selection.eligible_sample_count == extent);
  assert((selection.selected_ranges == std::vector<SampleRange>{{.start = 0, .end = extent}}));
}

// A range spanning far more windows than the budget reaches: every window's
// samples count as eligible, except the slivers at both ends, and the first
// windows give the selection.
void test_range_over_many_windows() {
  const auto grid = kPolicy.window_grid_samples;
  const auto sliver = kPolicy.min_span_samples - 1;
  constexpr std::int64_t kWindows = 1'000;
  const std::vector<SampleRange> speaker{
      {.start = grid - sliver, .end = (kWindows + 1) * grid + sliver}};
  const auto selection =
      select_speaker_voice_samples(speaker, {}, (kWindows + 2) * grid);
  assert(selection.eligible_sample_count == kWindows * grid);
  const auto visit = kPolicy.max_samples_per_window_visit;
  const std::vector<SampleRange> expected{{.start = grid, .end = grid + visit},
                                          {.start = 2 * grid, .end = 2 * grid + visit}};
  assert(selection.selected_ranges == expected);
}

// Every window but the last gives only its minimum, so the budget reaches as
// many windows as it ever can; the last one it reaches still contributes.
void test_every_window_the_budget_reaches_contributes() {
  const auto grid = kPolicy.window_grid_samples;
  const auto span = kPolicy.min_span_samples;
  const std::int64_t reached = kPolicy.max_file_samples / span;
  std::vector<SampleRange> speaker;
  for (std::int64_t window = 0; window < reached + 5; ++window) {
    speaker.push_back({.start = window * grid, .end = window * grid + span});
  }
  const auto selection = select_speaker_voice_samples(speaker, {}, (reached + 5) * grid);
  assert(selection.eligible_sample_count == (reached + 5) * span);
  assert(selection.selected_sample_count == kPolicy.max_file_samples);
  assert(selection.selected_ranges.back() == speaker[static_cast<std::size_t>(reached - 1)]);
}

// The whole 64-bit range is safe, in time and in memory.
void test_extreme_timelines_are_safe() {
  constexpr auto kMax = std::numeric_limits<std::int64_t>::max();
  constexpr auto kMin = std::numeric_limits<std::int64_t>::min();
  const std::vector<SampleRange> speaker{{.start = 0, .end = kMax}};
  const auto selection = select_speaker_voice_samples(speaker, {}, kMax);
  const auto tail = kMax % kPolicy.window_grid_samples;
  assert(selection.eligible_sample_count ==
         (tail >= kPolicy.min_span_samples ? kMax : kMax - tail));
  assert(selection.selected_sample_count == kPolicy.max_file_samples);

  const VoiceSampleTimeline timeline{.sample_rate_hz = kMax,
                                     .media_time_origin_us = kMin,
                                     .analyzed_sample_count = kMax};
  const auto range = sample_range_inside(kMin, kMax, timeline);
  assert(range.has_value() && (*range == SampleRange{.start = 0, .end = kMax}));
  assert(!media_envelope_of(speaker, contract_timeline(kMax)).has_value());
}

void test_observation_evidence() {
  const auto timeline = contract_timeline();
  const auto minimum = kPolicy.min_selected_speech_samples;
  const std::vector<SampleRange> ranges{{.start = 16'000, .end = 16'000 + minimum},
                                        {.start = 64'000, .end = 64'000 + minimum}};
  VoiceObservationEvidence evidence{
      .sampled_ranges = ranges,
      .sampled_sample_count = 2 * minimum,
      .status = VoiceObservationStatus::embedded,
      .start_us = microseconds_of(16'000),
      .end_us = microseconds_of(64'000 + minimum),
  };
  assert(check_voice_observation_evidence(evidence, timeline) ==
         VoiceObservationEvidenceDefect::none);

  auto wrong_count = evidence;
  wrong_count.sampled_sample_count += 1;
  assert(check_voice_observation_evidence(wrong_count, timeline) ==
         VoiceObservationEvidenceDefect::sample_count_mismatch);

  auto wrong_envelope = evidence;
  wrong_envelope.end_us += 1;
  assert(check_voice_observation_evidence(wrong_envelope, timeline) ==
         VoiceObservationEvidenceDefect::envelope_mismatch);

  auto below_status = evidence;
  below_status.status = VoiceObservationStatus::below_minimum;
  assert(check_voice_observation_evidence(below_status, timeline) ==
         VoiceObservationEvidenceDefect::below_minimum_reaches_minimum);

  const std::vector<SampleRange> short_ranges{{.start = 0, .end = minimum - 1}};
  VoiceObservationEvidence short_embedded{.sampled_ranges = short_ranges,
                                          .sampled_sample_count = minimum - 1,
                                          .status = VoiceObservationStatus::embedded,
                                          .start_us = 0,
                                          .end_us = microseconds_of(minimum - 1) + 1};
  assert(check_voice_observation_evidence(short_embedded, timeline) ==
         VoiceObservationEvidenceDefect::embedded_below_minimum);
  short_embedded.status = VoiceObservationStatus::below_minimum;
  assert(check_voice_observation_evidence(short_embedded, timeline) ==
         VoiceObservationEvidenceDefect::none);

  const std::vector<SampleRange> touching{{.start = 0, .end = minimum},
                                          {.start = minimum, .end = 2 * minimum}};
  auto touching_evidence = evidence;
  touching_evidence.sampled_ranges = touching;
  assert(check_voice_observation_evidence(touching_evidence, timeline) ==
         VoiceObservationEvidenceDefect::ranges_not_canonical);

  const std::vector<SampleRange> reversed{{.start = 5, .end = 5}};
  auto reversed_evidence = evidence;
  reversed_evidence.sampled_ranges = reversed;
  assert(check_voice_observation_evidence(reversed_evidence, timeline) ==
         VoiceObservationEvidenceDefect::empty_range);

  auto outside = evidence;
  assert(check_voice_observation_evidence(outside, contract_timeline(0, 64'000)) ==
         VoiceObservationEvidenceDefect::range_outside_analyzed_extent);

  auto none = evidence;
  none.sampled_ranges = {};
  none.status = VoiceObservationStatus::embedded;
  assert(check_voice_observation_evidence(none, timeline) ==
         VoiceObservationEvidenceDefect::no_sampled_ranges);
  auto fed_nothing = none;
  fed_nothing.status = VoiceObservationStatus::below_minimum;
  fed_nothing.sampled_sample_count = 0;
  assert(check_voice_observation_evidence(fed_nothing, timeline) ==
         VoiceObservationEvidenceDefect::none);
  fed_nothing.sampled_sample_count = 1;
  assert(check_voice_observation_evidence(fed_nothing, timeline) ==
         VoiceObservationEvidenceDefect::sample_count_mismatch);
}

}  // namespace

int main() {
  test_policy_bounds();
  test_sample_range_rounds_inward_and_clamps();
  test_media_envelope_rounds_outward();
  test_single_window_uses_full_budget_over_repeated_visits();
  test_every_populated_window_contributes_before_any_repeats();
  test_overlap_with_other_speakers_is_subtracted();
  test_short_fragments_and_grid_slivers_are_dropped();
  test_touching_same_speaker_ranges_are_unioned();
  test_take_shorter_than_span_minimum_is_skipped();
  test_insufficient_speech_below_selected_minimum();
  test_input_order_does_not_change_selection();
  test_selection_is_clamped_to_analyzed_extent();
  test_range_over_many_windows();
  test_every_window_the_budget_reaches_contributes();
  test_extreme_timelines_are_safe();
  test_observation_evidence();
  return 0;
}
