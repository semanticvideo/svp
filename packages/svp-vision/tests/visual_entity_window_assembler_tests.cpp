#include "svp/vision/visual_entity_identity_reconciliation.hpp"
#include "svp/vision/visual_entity_window_assembler.hpp"

#include <cstdint>
#include <iostream>
#include <string_view>
#include <vector>

namespace {

int failures = 0;

void check(bool condition, std::string_view message) {
  if (condition) return;
  std::cerr << "FAILED: " << message << '\n';
  ++failures;
}

svp::vision::TrackedRegion region(
    std::string entity_id,
    std::int64_t timestamp_us,
    double x0,
    double x1,
    double area) {
  svp::vision::TrackedRegion value;
  value.entity_id = std::move(entity_id);
  value.frame_id = "frame_" + std::to_string(timestamp_us);
  value.timestamp_us = timestamp_us;
  value.box_norm[0] = x0;
  value.box_norm[1] = 0.2;
  value.box_norm[2] = x1;
  value.box_norm[3] = 0.8;
  value.screen_area_ratio = area;
  value.mask_width = 4;
  value.mask_height = 4;
  value.mask_pixels.assign(16, 1);
  value.candidate_source = "motion";
  return value;
}

svp::vision::EntityTrackResult window(
    std::vector<svp::vision::TrackedRegion> regions) {
  svp::vision::EntityTrackResult result;
  result.processor_id = "proc_visual_entity_tracker_0001";
  result.runtime = "opencv";
  result.execution_provider = "cpu";
  result.regions = std::move(regions);
  return result;
}

svp::vision::VisualEntityWindowAssemblerOptions in_memory_options() {
  svp::vision::VisualEntityWindowAssemblerOptions options;
  options.retain_artifacts_in_memory = true;
  return options;
}

svp::vision::TrackedRegion detector_region(
    std::string entity_id,
    std::int64_t timestamp_us,
    std::vector<float> embedding) {
  auto value = region(std::move(entity_id), timestamp_us, 0.2, 0.6, 0.24);
  value.candidate_source = "objectness_detector";
  value.embedding = std::move(embedding);
  return value;
}

void test_overlap_preserves_identity_and_deduplicates_regions() {
  svp::vision::VisualEntityWindowAssembler assembler(in_memory_options());
  assembler.append_window(
      window({region("local_a", 0, 0.1, 0.4, 0.18),
              region("local_a", 200000, 0.12, 0.42, 0.18),
              region("local_a", 400000, 0.14, 0.44, 0.18)}),
      {0, 200000, 400000}, 0, -1);
  assembler.append_window(
      window({region("different_local_id", 200000, 0.12, 0.42, 0.18),
              region("different_local_id", 400000, 0.14, 0.44, 0.18),
              region("different_local_id", 600000, 0.16, 0.46, 0.18)}),
      {200000, 400000, 600000}, 200000, 400000);

  auto result = assembler.finish();
  check(result.tracker_result.entities.size() == 1,
        "overlap maps the same object to one entity");
  check(result.tracker_result.tracks.size() == 1,
        "overlap maps the same object to one track");
  check(result.tracker_result.regions.size() == 4,
        "overlap observations are emitted once");
  check(result.masks.size() == 4, "retained masks remain aligned to regions");
}

// A cadence that does not divide the window advance starts the next window
// between two ticks of the previous one, so the shared moments are sampled a
// few microseconds apart. Identity must still hand off.
void test_overlap_hands_off_identity_between_offset_sample_grids() {
  constexpr std::int64_t interval = 333333;
  constexpr std::int64_t offset = 19;
  svp::vision::VisualEntityWindowAssembler assembler(in_memory_options());
  assembler.append_window(
      window({region("local_a", 0, 0.10, 0.40, 0.18),
              region("local_a", interval, 0.12, 0.42, 0.18),
              region("local_a", 2 * interval, 0.14, 0.44, 0.18)}),
      {0, interval, 2 * interval}, 0, -1);
  assembler.append_window(
      window({region("local_b", interval + offset, 0.12, 0.42, 0.18),
              region("local_b", 2 * interval + offset, 0.14, 0.44, 0.18),
              region("local_b", 3 * interval + offset, 0.16, 0.46, 0.18)}),
      {interval + offset, 2 * interval + offset, 3 * interval + offset},
      interval + offset, 2 * interval + offset);

  auto result = assembler.finish();
  check(result.tracker_result.entities.size() == 1,
        "offset overlap samples keep one entity");
  check(result.tracker_result.tracks.size() == 1,
        "offset overlap samples keep one track");
  check(result.tracker_result.regions.size() == 4,
        "offset overlap observations are emitted once");
}

void test_same_moment_is_nearest_sample_within_half_interval() {
  using svp::vision::identity_reconciliation::samples_show_same_moment;
  check(samples_show_same_moment(1000, 1000, 0),
        "equal times are one moment without a cadence");
  check(!samples_show_same_moment(1000, 1001, 0),
        "without a cadence only equal times are one moment");
  check(samples_show_same_moment(1000, 1049, 100) &&
            samples_show_same_moment(1049, 1000, 100),
        "samples under half an interval apart are one moment");
  check(!samples_show_same_moment(1000, 1050, 100),
        "samples half an interval apart are not one moment");
}

void test_distinct_overlap_regions_do_not_merge() {
  svp::vision::VisualEntityWindowAssembler assembler(in_memory_options());
  assembler.append_window(
      window({region("left", 0, 0.05, 0.25, 0.12),
              region("left", 200000, 0.05, 0.25, 0.12),
              region("left", 400000, 0.05, 0.25, 0.12)}),
      {0, 200000, 400000}, 0, -1);
  assembler.append_window(
      window({region("right", 0, 0.70, 0.90, 0.12),
              region("right", 200000, 0.70, 0.90, 0.12),
              region("right", 400000, 0.70, 0.90, 0.12),
              region("right", 600000, 0.70, 0.90, 0.12),
              region("right", 800000, 0.70, 0.90, 0.12),
              region("right", 1000000, 0.70, 0.90, 0.12)}),
      {0, 200000, 400000, 600000, 800000, 1000000}, 0, 400000);

  auto result = assembler.finish();
  check(result.tracker_result.entities.size() == 2,
        "spatially distinct objects remain separate");
}

void test_singletons_and_full_frame_regions_are_suppressed() {
  svp::vision::VisualEntityWindowAssembler assembler(in_memory_options());
  assembler.append_window(
      window({region("singleton", 0, 0.1, 0.3, 0.12),
              region("background", 0, 0.0, 1.0, 1.0),
              region("background", 200000, 0.0, 1.0, 1.0)}),
      {0, 200000}, 0, -1);

  auto result = assembler.finish();
  check(result.tracker_result.entities.empty(),
        "unsupported and full-frame candidates are not entities");
  check(result.masks.empty(), "discarded entities do not retain masks");
}

void test_appearance_reacquires_detector_object_after_gap() {
  svp::vision::VisualEntityWindowAssembler assembler(in_memory_options());
  assembler.append_window(
      window({detector_region("before", 0, {1.0F, 0.0F}),
              detector_region("before", 200000, {0.99F, 0.01F}),
              detector_region("before", 400000, {})}),
      {0, 200000, 400000}, 0, -1);
  assembler.append_window(
      window({detector_region("after", 2000000, {0.99F, 0.01F}),
              detector_region("after", 2200000, {}),
              detector_region("after", 2400000, {})}),
      {2000000, 2200000, 2400000}, 2000000, 400000);

  const auto result = assembler.finish();
  check(result.tracker_result.entities.size() == 1,
        "strong detector appearance evidence reacquires after a gap");
  check(result.tracker_result.tracks.size() == 2,
        "reacquired appearance starts a new uninterrupted track");
  if (result.tracker_result.tracks.size() == 2) {
    check(result.tracker_result.tracks[0].entity_id ==
              result.tracker_result.tracks[1].entity_id,
          "reacquired tracks retain one semantic entity identity");
  }
}

void test_appearance_does_not_merge_distinct_detector_objects() {
  svp::vision::VisualEntityWindowAssembler assembler(in_memory_options());
  assembler.append_window(
      window({detector_region("before", 0, {1.0F, 0.0F}),
              detector_region("before", 200000, {0.99F, 0.01F}),
              detector_region("before", 400000, {})}),
      {0, 200000, 400000}, 0, -1);
  assembler.append_window(
      window({detector_region("after", 2000000, {0.0F, 1.0F}),
              detector_region("after", 2200000, {}),
              detector_region("after", 2400000, {})}),
      {2000000, 2200000, 2400000}, 2000000, 400000);

  const auto result = assembler.finish();
  check(result.tracker_result.entities.size() == 2,
        "appearance disagreement keeps detector objects separate");
}

void test_appearance_reconciles_fragments_inside_one_window() {
  svp::vision::VisualEntityWindowAssembler assembler(in_memory_options());
  assembler.append_window(
      window({detector_region("before", 0, {1.0F, 0.0F}),
              detector_region("before", 200000, {0.99F, 0.01F}),
              detector_region("before", 400000, {}),
              detector_region("after", 2000000, {0.99F, 0.01F}),
              detector_region("after", 2200000, {1.0F, 0.0F}),
              detector_region("after", 2400000, {})}),
      {0, 200000, 400000, 2000000, 2200000, 2400000}, 0, -1);

  const auto result = assembler.finish();
  check(result.tracker_result.entities.size() == 1,
        "strong bidirectional appearance evidence reconciles local fragments");
  check(result.tracker_result.tracks.size() == 2,
        "reconciled local fragments remain separate appearance tracks");
}

void test_detector_category_prevents_appearance_merge() {
  svp::vision::VisualEntityWindowAssembler assembler(in_memory_options());
  auto before_a = detector_region("before", 0, {1.0F, 0.0F});
  auto before_b = detector_region("before", 200000, {0.99F, 0.01F});
  auto before_c = detector_region("before", 400000, {});
  auto after_a = detector_region("after", 2000000, {0.88F, 0.475F});
  auto after_b = detector_region("after", 2200000, {0.88F, 0.475F});
  auto after_c = detector_region("after", 2400000, {});
  before_a.detector_category_index = 1;
  before_b.detector_category_index = 1;
  before_c.detector_category_index = 1;
  after_a.detector_category_index = 2;
  after_b.detector_category_index = 2;
  after_c.detector_category_index = 2;
  assembler.append_window(
      window({std::move(before_a), std::move(before_b), std::move(before_c),
              std::move(after_a), std::move(after_b), std::move(after_c)}),
      {0, 200000, 400000, 2000000, 2200000, 2400000}, 0, -1);

  const auto result = assembler.finish();
  check(result.tracker_result.entities.size() == 2,
        "detector category disagreement keeps similar fragments separate");
}

void test_local_fragment_scale_disagreement_prevents_merge() {
  svp::vision::VisualEntityWindowAssembler assembler(in_memory_options());
  auto after_a = detector_region("after", 2000000, {1.0F, 0.0F});
  auto after_b = detector_region("after", 2200000, {0.99F, 0.01F});
  auto after_c = detector_region("after", 2400000, {});
  after_a.screen_area_ratio = 0.05;
  after_b.screen_area_ratio = 0.05;
  after_c.screen_area_ratio = 0.05;
  assembler.append_window(
      window({detector_region("before", 0, {1.0F, 0.0F}),
              detector_region("before", 200000, {0.99F, 0.01F}),
              detector_region("before", 400000, {}),
              std::move(after_a), std::move(after_b), std::move(after_c)}),
      {0, 200000, 400000, 2000000, 2200000, 2400000}, 0, -1);

  const auto result = assembler.finish();
  check(result.tracker_result.entities.size() == 2,
        "scale disagreement keeps similar local fragments separate");
}

void test_moderate_appearance_does_not_merge_across_immediate_cut() {
  svp::vision::VisualEntityWindowAssembler assembler(in_memory_options());
  assembler.append_window(
      window({detector_region("before", 0, {1.0F, 0.0F}),
              detector_region("before", 200000, {0.99F, 0.01F}),
              detector_region("before", 400000, {}),
              detector_region("after", 600000, {0.88F, 0.475F}),
              detector_region("after", 800000, {0.88F, 0.475F}),
              detector_region("after", 1000000, {})}),
      {0, 200000, 400000, 600000, 800000, 1000000}, 0, -1);

  const auto result = assembler.finish();
  check(result.tracker_result.entities.size() == 2,
        "moderate appearance evidence cannot merge adjacent scene objects");
}

void test_detected_cut_splits_one_local_track_without_losing_identity() {
  svp::vision::VisualEntityWindowAssembler assembler(in_memory_options());
  assembler.append_window(
      window({detector_region("continuous_local", 0, {1.0F, 0.0F}),
              detector_region("continuous_local", 200000, {0.99F, 0.01F}),
              detector_region("continuous_local", 400000, {}),
              detector_region("continuous_local", 600000, {0.99F, 0.01F}),
              detector_region("continuous_local", 800000, {1.0F, 0.0F}),
              detector_region("continuous_local", 1000000, {})}),
      {0, 200000, 400000, 600000, 800000, 1000000}, 0, -1,
      {600000});

  const auto result = assembler.finish();
  check(result.tracker_result.entities.size() == 1,
        "appearance preserves identity across a detected cut");
  check(result.tracker_result.tracks.size() == 2,
        "a detected cut splits one carried local track into two tracks");
}

void test_motion_group_reacquires_across_bounded_proposal_gap() {
  svp::vision::VisualEntityWindowAssembler assembler(in_memory_options());
  auto before_a = region("before", 0, 0.0, 1.0, 1.0);
  auto before_b = region("before", 200000, 0.0, 1.0, 1.0);
  auto before_c = region("before", 400000, 0.0, 1.0, 1.0);
  auto after_a = region("after", 1400000, 0.0, 1.0, 1.0);
  auto after_b = region("after", 1600000, 0.0, 1.0, 1.0);
  auto after_c = region("after", 1800000, 0.0, 1.0, 1.0);
  for (auto* item : {&before_a, &before_b, &before_c,
                     &after_a, &after_b, &after_c}) {
    item->candidate_source = "motion_group";
  }
  assembler.append_window(
      window({std::move(before_a), std::move(before_b), std::move(before_c),
              std::move(after_a), std::move(after_b), std::move(after_c)}),
      {0, 200000, 400000, 1400000, 1600000, 1800000}, 0, -1);

  const auto result = assembler.finish();
  check(result.tracker_result.entities.size() == 1,
        "matching motion groups reacquire across a bounded proposal gap");
  check(result.tracker_result.tracks.size() == 2,
        "reacquired motion groups retain the proposal gap as a track break");
  if (!result.tracker_result.entities.empty()) {
    check(result.tracker_result.entities.front().entity_type ==
              "visual_entity",
          "motion groups use a conforming RC2 entity type");
  }
}

void test_streams_finalized_artifacts_before_finish() {
  std::size_t emitted_regions = 0;
  std::size_t emitted_masks = 0;
  svp::vision::VisualEntityWindowAssemblerOptions options;
  options.handoff_retention_us = 400000;
  options.artifact_sink = [&](const auto& regions, const auto& masks) {
    emitted_regions += regions.size();
    emitted_masks += masks.size();
  };
  svp::vision::VisualEntityWindowAssembler assembler(options);
  assembler.append_window(
      window({region("streamed", 0, 0.1, 0.4, 0.18),
              region("streamed", 200000, 0.1, 0.4, 0.18),
              region("streamed", 400000, 0.1, 0.4, 0.18),
              region("streamed", 600000, 0.1, 0.4, 0.18),
              region("streamed", 800000, 0.1, 0.4, 0.18)}),
      {0, 200000, 400000, 600000, 800000}, 0, -1);
  check(emitted_regions == 2 && emitted_masks == 2,
        "regions older than handoff retention stream before finish");

  const auto result = assembler.finish();
  check(emitted_regions == 5 && emitted_masks == 5,
        "finish flushes the retained handoff tail");
  check(result.tracker_result.regions.empty() && result.masks.empty(),
        "streaming mode does not retain heavy artifacts in memory");
  check(result.tracker_result.entities.size() == 1,
        "streaming preserves compact entity aggregates");
}

}  // namespace

int main() {
  test_overlap_preserves_identity_and_deduplicates_regions();
  test_overlap_hands_off_identity_between_offset_sample_grids();
  test_same_moment_is_nearest_sample_within_half_interval();
  test_distinct_overlap_regions_do_not_merge();
  test_singletons_and_full_frame_regions_are_suppressed();
  test_appearance_reacquires_detector_object_after_gap();
  test_appearance_does_not_merge_distinct_detector_objects();
  test_appearance_reconciles_fragments_inside_one_window();
  test_detector_category_prevents_appearance_merge();
  test_local_fragment_scale_disagreement_prevents_merge();
  test_moderate_appearance_does_not_merge_across_immediate_cut();
  test_detected_cut_splits_one_local_track_without_losing_identity();
  test_motion_group_reacquires_across_bounded_proposal_gap();
  test_streams_finalized_artifacts_before_finish();
  return failures == 0 ? 0 : 1;
}
