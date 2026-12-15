// Owned by Wave 2 area C (entity primary crops): the area's tests.
//
//   * the shared policy selects reproducible evidence for tracked and
//     OCR-derived entities, whatever the record order;
//   * the tracker's recorded window ownership recovers each region's owning
//     window and ordinal, and the record is the same whether windows are
//     folded inline or decoded elsewhere;
//   * shared-decode crops equal individually prepared crops and keep their
//     placement across lane counts and retries;
//   * on the crop pixel-equality fixtures (with ffmpeg), each replayed crop
//     shows the frame its evidence decoded, through a failed overlap window,
//     a non-aligned long-GOP seek and irregular VFR timestamps;
//   * the validator replays winners and bounds, and with the switch off the
//     join writes no rows or references and records the omission.

#include "embedding_categories/embedding_category_producers.hpp"
#include "embedding_categories/entity_primary_crop_embedding_producer.hpp"
#include "embedding_category_validations.hpp"
#include "embedding_coverage_check.hpp"
#include "embedding_coverage_record.hpp"
#include "embedding_required_sources.hpp"
#include "embedding_test_package.hpp"
#include "package_embedding_stage.hpp"

#include "svp/models/reference_model_set.hpp"
#include "svp/package/embedding_input_kind.hpp"
#include "svp/package/embedding_record_id.hpp"
#include "svp/package/entity_primary_crop_embedding_references.hpp"
#include "svp/package/entity_primary_crop_policy.hpp"
#include "svp/vision/canonical_frame_input.hpp"
#include "svp/vision/entity_crop_batch.hpp"
#include "svp/vision/entity_crop_cut.hpp"
#include "svp/vision/entity_crop_frame_source.hpp"
#include "svp/vision/entity_crop_input.hpp"
#include "svp/vision/visual_entity_frame_decoder.hpp"
#include "svp/vision/visual_entity_window_codec.hpp"
#include "svp/vision/visual_entity_window_fold.hpp"
#include "svp/vision/visual_entity_window_ownership.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <unistd.h>
#include <vector>

namespace {

namespace fs = std::filesystem;
namespace vt = svp::validation::test;
using Category = svp::package::EmbeddingCoverageCategory;
using svp::package::EmbeddingInputKind;
using svp::package::EntityCropEvidenceKind;
using svp::package::EntityPrimaryCrop;
using svp::vision::EntityCropJob;
using svp::vision::EntityCropPixels;
using Json = nlohmann::json;

void require(bool condition, const std::string& what) {
  if (!condition) {
    std::cerr << "FAILED: " << what << '\n';
    std::abort();
  }
}

fs::path make_directory(const std::string& name) {
  auto pattern = (fs::temp_directory_path() / ("entity-crop-" + name + "-XXXXXX")).string();
  require(::mkdtemp(pattern.data()) != nullptr, "temporary directory");
  return fs::path(pattern);
}

void write_lines(const fs::path& path, const std::vector<Json>& records) {
  fs::create_directories(path.parent_path());
  std::ofstream file(path);
  for (const Json& record : records) file << record.dump() << '\n';
}

Json frame(const std::string& id, std::int64_t pts_us, int width, int height) {
  return {{"id", id}, {"pts_us", pts_us}, {"analysis_width", width}, {"analysis_height", height}};
}

Json spatial_region(const std::string& id, const std::string& entity, const std::string& frame_id,
                    Json box) {
  return {{"id", id}, {"entity_id", entity}, {"frame_id", frame_id}, {"box_px", std::move(box)}};
}

Json text_entity(const std::string& id, const std::vector<std::string>& regions) {
  return {{"id", id},
          {"evidence",
           {{"evidence_type", std::string(svp::package::kOcrTextRegionEvidenceType)},
            {"region_ids", regions}}}};
}

// Evidence for three entities on a 100x50 raster:
//   entity_000001 (tracked): equal-area regions on frames at 2000 and 1000 us
//     and a later-ID tie on the 1000 us frame; one region is clamped into the
//     raster, one is on a frame without a raster and one names no frame;
//   entity_000002 (OCR-derived): a 20x20 text region seen on frames at 2000
//     and 500 us, and a smaller one;
//   entity_000003: no evidence.
struct PolicyEvidence {
  std::vector<Json> entities{{{"id", "entity_000001"}, {"track_ids", {"track_000001"}}},
                             text_entity("entity_000002", {"text_region_000001",
                                                           "text_region_000002"}),
                             {{"id", "entity_000003"}}};
  std::vector<Json> regions{
      spatial_region("region_000001", "entity_000001", "frame_000002", {0, 0, 10, 10}),
      spatial_region("region_000002", "entity_000001", "frame_000001", {-5, -5, 10, 10}),
      spatial_region("region_000003", "entity_000001", "frame_000004", {0, 0, 90, 40}),
      spatial_region("region_000004", "entity_000001", "frame_000009", {0, 0, 90, 40}),
      spatial_region("region_000005", "entity_000001", "frame_000001", {90, 40, 130, 60})};
  std::vector<Json> text_regions{
      {{"text_region_id", "text_region_000001"}, {"bbox_px", {0, 0, 20, 20}}},
      {{"text_region_id", "text_region_000002"}, {"bbox_px", {0, 0, 30, 5}}}};
  std::vector<Json> observations{
      {{"text_observation_id", "text_obs_000001"},
       {"text_region_id", "text_region_000001"},
       {"source_frame_ids", {"frame_000002", "frame_000003"}}},
      {{"text_observation_id", "text_obs_000002"},
       {"text_region_id", "text_region_000002"},
       {"source_frame_ids", {"frame_000001"}}}};
  std::vector<Json> frames{frame("frame_000001", 1000, 100, 50),
                           frame("frame_000002", 2000, 100, 50),
                           frame("frame_000003", 500, 100, 50),
                           {{"id", "frame_000004"}, {"pts_us", 0}}};

  [[nodiscard]] std::vector<EntityPrimaryCrop> select() const {
    return svp::package::select_entity_primary_crops({.entities = entities,
                                                      .spatial_regions = regions,
                                                      .text_regions = text_regions,
                                                      .text_observations = observations,
                                                      .frames = frames});
  }
};

void test_policy_selects_reproducible_evidence() {
  PolicyEvidence evidence;
  const auto crops = evidence.select();
  require(crops.size() == 3 && crops[0].entity_id == "entity_000001" &&
              crops[2].entity_id == "entity_000003",
          "one crop per entity, in entity order");

  const auto& tracked = crops[0].winner;
  require(tracked.has_value() && tracked->kind == EntityCropEvidenceKind::spatial_region &&
              tracked->evidence_ref == "region_000002" && tracked->frame_ref == "frame_000001" &&
              tracked->frame_pts_us == 1000 &&
              tracked->box == svp::package::EntityCropBox{0, 0, 10, 10},
          "a tracked entity's area tie goes to the earliest frame, then the smallest region ID, "
          "with its box clamped to the raster");

  const auto& text = crops[1].winner;
  require(text.has_value() && text->kind == EntityCropEvidenceKind::text_region &&
              text->evidence_ref == "text_region_000001" && text->frame_ref == "frame_000003" &&
              text->frame_pts_us == 500 && text->box.area() == 400,
          "an OCR-derived entity takes its largest text region on the earliest observed frame");
  require(!crops[2].winner.has_value(), "an entity without evidence has no winner");

  const auto locators = svp::package::entity_primary_crop_locators(*text);
  require(locators.at("source_evidence_kind") == "text_region" &&
              locators.at("source_evidence_ref") == "text_region_000001" &&
              locators.at("crop_box_px") == Json({0, 0, 20, 20}) &&
              locators.at("sampling_policy_id") ==
                  svp::package::entity_crop_sampling_policy_id(EntityCropEvidenceKind::text_region),
          "the row locators are the winner's");

  PolicyEvidence reordered;
  for (auto* records : {&reordered.entities, &reordered.regions, &reordered.text_regions,
                        &reordered.observations, &reordered.frames}) {
    std::reverse(records->begin(), records->end());
  }
  auto reordered_crops = reordered.select();
  std::reverse(reordered_crops.begin(), reordered_crops.end());
  require(reordered_crops == crops, "record order does not change any winner");

  PolicyEvidence malformed;
  malformed.regions.push_back(
      spatial_region("region_000006", "entity_000001", "frame_000001", {0.5, 0, 10, 10}));
  bool threw = false;
  try {
    (void)malformed.select();
  } catch (const svp::package::EntityPrimaryCropEvidenceError&) {
    threw = true;
  }
  require(threw, "a box with a non-integer coordinate is malformed evidence");
}

// The decode that replays `owner`'s window.
svp::vision::EntityCropWindowReplay window_replay(
    const svp::vision::VisualEntityWindowOwnership& ownership,
    const svp::vision::VisualEntityRegionOwner& owner) {
  return {.window_index = owner.window_index,
          .timestamps_us = ownership.windows[owner.window_index].timestamps_us,
          .output_ordinal = owner.output_ordinal};
}

// The failed_overlap_window fixture's tracking plan: medium quality over 22 s.
Json tracker_processor(const std::vector<std::size_t>& succeeded) {
  return {{"id", "proc_visual_entity_tracker_0001"},
          {"parameters",
           {{"visual_entity_sampling",
             {{"sample_interval_us", 333333},
              {"window_duration_us", 20000000},
              {"window_overlap_us", 1000000}}},
            {"window_ownership",
             {{"duration_us", 22000000}, {"succeeded_window_indices", succeeded}}}}}};
}

void test_window_ownership_recovers_the_owning_window() {
  using svp::vision::read_visual_entity_window_ownership;
  using svp::vision::visual_entity_region_owner;
  require(!read_visual_entity_window_ownership(Json{{"other", 1}}).has_value(),
          "parameters without window_ownership have no ownership");

  const auto ownership =
      read_visual_entity_window_ownership(tracker_processor({1}).at("parameters"));
  require(ownership.has_value() && ownership->windows.size() == 2,
          "the plan is rebuilt from the recorded duration and sampling");
  const auto owner = visual_entity_region_owner(*ownership, 19'000'000);
  require(owner == svp::vision::VisualEntityRegionOwner{.window_index = 1, .output_ordinal = 0},
          "after a failed window, the next succeeded window owns the overlap");
  require(!visual_entity_region_owner(*ownership, 333'333).has_value(),
          "a time only the failed window samples has no owner");

  const auto all =
      read_visual_entity_window_ownership(tracker_processor({0, 1}).at("parameters"));
  const auto early = visual_entity_region_owner(*all, 19'333'314);
  require(early == svp::vision::VisualEntityRegionOwner{.window_index = 0, .output_ordinal = 58},
          "the first succeeded window owns its own samples");
  require(!visual_entity_region_owner(*all, 19'000'000).has_value(),
          "a later window emits nothing up to the previous window's end");

  bool threw = false;
  try {
    (void)read_visual_entity_window_ownership(tracker_processor({1, 0}).at("parameters"));
  } catch (const svp::vision::VisualEntityWindowOwnershipError&) {
    threw = true;
  }
  require(threw, "succeeded windows out of order are malformed");
}

// The fold of the same window outcomes records the same window_ownership
// whether the outcomes are folded as they come (inline tracking) or are
// decoded elsewhere in reverse order and shipped through the codec (split
// tracking).
void test_fold_window_ownership_is_independent_of_route() {
  svp::vision::VisualEntityPipelineOptions options;
  options.assembly.retain_artifacts_in_memory = true;
  svp::vision::VisualEntityPipelinePlan plan;
  plan.sampling = {.sample_interval_us = 500'000,
                   .window_duration_us = 2'000'000,
                   .window_overlap_us = 500'000};
  plan.duration_us = 5'000'000;
  plan.windows = svp::vision::make_visual_entity_sampling_plan(plan.duration_us, plan.sampling);
  require(plan.windows.size() >= 3, "the plan has at least three windows");

  const auto outcome_of = [](std::size_t index) {
    svp::vision::VisualEntityWindowOutcome outcome;
    outcome.status = index == 0 ? svp::vision::VisualEntityWindowStatus::decode_failed
                                : svp::vision::VisualEntityWindowStatus::tracked;
    return outcome;
  };
  svp::vision::VisualEntityWindowFold inline_fold(options, plan, {}, nullptr);
  for (std::size_t index = 0; index < plan.windows.size(); ++index) {
    inline_fold.append(index, outcome_of(index));
  }
  std::vector<std::vector<std::uint8_t>> shipped(plan.windows.size());
  for (std::size_t step = 0; step < plan.windows.size(); ++step) {
    const std::size_t index = plan.windows.size() - 1 - step;
    shipped[index] = svp::vision::encode_visual_entity_window_outcome(outcome_of(index));
  }
  svp::vision::VisualEntityWindowFold split_fold(options, plan, {}, nullptr);
  for (std::size_t index = 0; index < shipped.size(); ++index) {
    split_fold.append(index, svp::vision::decode_visual_entity_window_outcome(shipped[index]));
  }
  const Json inline_record =
      inline_fold.finish().assembled.tracker_result.parameters_json.at("window_ownership");
  const Json split_record =
      split_fold.finish().assembled.tracker_result.parameters_json.at("window_ownership");
  std::vector<std::size_t> expected;
  for (std::size_t index = 1; index < plan.windows.size(); ++index) expected.push_back(index);
  require(inline_record == split_record, "inline and split folds record the same ownership");
  require(inline_record.at("duration_us") == plan.duration_us &&
              inline_record.at("succeeded_window_indices") == Json(expected),
          "the record holds the plan duration and the ascending succeeded windows");
}

// A frame whose every pixel is a function of its time and position, the same
// on every decode.
svp::vision::ColorRasterFrame synthetic_frame(std::int64_t time_us, int width, int height) {
  svp::vision::ColorRasterFrame frame{"", time_us, width, height, false, {}};
  for (int y = 0; y < height; ++y) {
    for (int x = 0; x < width; ++x) {
      frame.pixels.push_back({static_cast<std::uint8_t>((time_us / 1000 + x) % 251),
                              static_cast<std::uint8_t>((time_us / 7 + y) % 241),
                              static_cast<std::uint8_t>((x * 3 + y * 5) % 239)});
    }
  }
  return frame;
}

// A frame source over synthetic frames that counts decodes and can cut the
// first window decode short.
struct CountingSource {
  std::atomic<int> window_decodes{0};
  std::atomic<int> seek_decodes{0};
  std::atomic<bool> fail_first_window{false};

  svp::vision::EntityCropFrameSource source() {
    return {.decode_window =
                [this](const std::vector<std::int64_t>& timestamps,
                       std::span<const std::size_t> ordinals, int width, int height) {
                  ++window_decodes;
                  std::size_t count = timestamps.size();
                  if (fail_first_window.exchange(false)) count = 1;
                  std::vector<svp::vision::ColorRasterFrame> frames;
                  for (const std::size_t ordinal : ordinals) {
                    if (ordinal >= count) break;
                    frames.push_back(synthetic_frame(timestamps[ordinal], width, height));
                  }
                  return frames;
                },
            .decode_seek = [this](std::int64_t seek, int width, int height)
                -> std::optional<svp::vision::ColorRasterFrame> {
              ++seek_decodes;
              return synthetic_frame(seek, width, height);
            }};
  }
};

std::vector<EntityCropJob> synthetic_jobs() {
  const svp::vision::EntityCropWindowReplay window0{0, {0, 500'000, 1'000'000}, 0};
  auto window0_late = window0;
  window0_late.output_ordinal = 2;
  const svp::vision::EntityCropWindowReplay window1{1, {1'500'000, 2'000'000}, 1};
  const auto job = [](auto decode, int x0, int y0, int x1, int y1) {
    return EntityCropJob{.decode = decode, .raster_width = 32, .raster_height = 16,
                         .x0 = x0, .y0 = y0, .x1 = x1, .y1 = y1};
  };
  return {job(window0, 0, 0, 8, 8),
          job(svp::vision::EntityCropSampleSeek{700'000}, 4, 4, 20, 12),
          job(window0_late, 10, 2, 30, 16),
          job(window1, 1, 1, 2, 2),
          job(svp::vision::EntityCropSampleSeek{700'000}, 0, 0, 32, 16),
          job(window0_late, 0, 0, 5, 3),
          job(svp::vision::EntityCropSampleSeek{900'000}, 3, 3, 9, 9)};
}

std::map<std::size_t, EntityCropPixels> crop_all(std::span<const EntityCropJob> jobs,
                                                 const svp::vision::EntityCropFrameSource& source,
                                                 std::size_t lanes) {
  std::map<std::size_t, EntityCropPixels> crops;
  std::mutex mutex;
  const auto missing = svp::vision::run_entity_crop_batch(
      jobs, source, {.parallel_groups = lanes, .can_start_parallel_group = {},
                     .can_start_decode = {}},
      [&](std::size_t index, EntityCropPixels&& pixels) {
        std::scoped_lock lock(mutex);
        require(crops.emplace(index, std::move(pixels)).second, "each job is cropped once");
      });
  require(missing.empty(), "every job yields a crop");
  return crops;
}

void test_shared_decode_matches_individual_crops_in_order() {
  const auto jobs = synthetic_jobs();
  CountingSource counting;
  const auto shared = crop_all(jobs, counting.source(), 1);
  require(counting.window_decodes == 2 && counting.seek_decodes == 2,
          "one decode serves each window and each seek time");

  for (std::size_t index = 0; index < jobs.size(); ++index) {
    CountingSource alone;
    const auto individual = crop_all(std::span(jobs).subspan(index, 1), alone.source(), 1);
    require(individual.at(0) == shared.at(index),
            "job " + std::to_string(index) + " cropped alone equals its shared-decode crop");
    const auto& job = jobs[index];
    require(shared.at(index).width == job.x1 - job.x0 &&
                shared.at(index).height == job.y1 - job.y0,
            "the crop is exactly the half-open box");
  }

  for (const std::size_t lanes : {std::size_t{2}, std::size_t{4}, std::size_t{16}}) {
    CountingSource parallel;
    require(crop_all(jobs, parallel.source(), lanes) == shared,
            "the crops keep their jobs with " + std::to_string(lanes) + " lanes");
  }

  CountingSource retried;
  retried.fail_first_window = true;
  require(crop_all(jobs, retried.source(), 1) == shared,
          "a window decode cut short retries its missing jobs alone with the same crops");
  require(retried.window_decodes == 4, "only the two jobs the short decode missed are retried");

  svp::vision::EntityCropFrameSource failing = counting.source();
  failing.decode_seek = [](std::int64_t, int, int) {
    return std::optional<svp::vision::ColorRasterFrame>();
  };
  std::size_t delivered = 0;
  const auto missing = svp::vision::run_entity_crop_batch(
      jobs, failing, {}, [&](std::size_t, EntityCropPixels&&) { ++delivered; });
  require(missing == std::vector<std::size_t>({1, 4, 6}) && delivered == 4,
          "jobs whose frame never decodes are reported, in job order");
}

void test_crop_fit_input_follows_the_contract() {
  const auto registry = svp::models::load_reference_model_set(
      fs::path(SVP_SOURCE_DIR) / "spec" / "registries" / "reference-model-set.json");
  bool found = false;
  int side = 0;
  for (const auto& model : registry.models) {
    for (const auto& contract : model.embedding_contracts) {
      if (contract.preprocessing_id != svp::vision::kEntityCropPreprocessingId) continue;
      found = true;
      const auto& fill = contract.input.at("fill_rgb");
      require(fill == Json({svp::vision::kEntityCropFillRgb[0], svp::vision::kEntityCropFillRgb[1],
                            svp::vision::kEntityCropFillRgb[2]}),
              "the crop fill is the registry's fill_rgb");
      side = contract.input.at("input_width_px").get<int>();
      require(contract.input.at("input_height_px") == side, "the crop input is square");
    }
  }
  require(found, "the registry declares the crop contract");

  // A white 10x40 portrait crop: width max(1, floor((10 * 224 + 20) / 40)) = 56,
  // centered at x = floor((224 - 56) / 2) = 84.
  const EntityCropPixels white{10, 40, std::vector<svp::vision::Srgb8Pixel>(400, {255, 255, 255})};
  const auto input = svp::vision::entity_crop_fit_model_input(white);
  require(input.size() == static_cast<std::size_t>(3 * side * side),
          "a CHW model input at the registry's input side");
  const float fill_red = input[0];
  const auto red_at = [&](int x, int y) { return input[static_cast<std::size_t>(y * side + x)]; };
  require(red_at(83, 100) == fill_red && red_at(140, 100) == fill_red,
          "columns outside the fitted width are fill");
  require(red_at(84, 0) > fill_red && red_at(139, side - 1) > fill_red,
          "the fitted crop spans the full height and its computed width");

  const EntityCropPixels wide{448, 224, std::vector<svp::vision::Srgb8Pixel>(448 * 224, {0, 0, 0})};
  const auto wide_input = svp::vision::entity_crop_fit_model_input(wide);
  const auto wide_red = [&](int x, int y) {
    return wide_input[static_cast<std::size_t>(y * side + x)];
  };
  require(wide_red(100, 55) == wide_input[0] && wide_red(100, 56) < wide_input[0] &&
              wide_red(100, 167) < wide_input[0] && wide_red(100, 168) == wide_input[0],
          "a 2:1 crop fills rows 56 through 167");
}

// The identity a fixture frame shows (identity_encoding of the fixture
// manifest): row 0 of the top band holds sync [1,0], the identity's bits MSB
// first and sync [0,1]; row 1 is its complement. -1 when the band does not
// read.
int read_identity(const EntityCropPixels& frame, const Json& encoding) {
  const int source_width = encoding.at("source_raster")[0].get<int>();
  const int cell_px = encoding.at("band").at("cell_px").get<int>();
  const int columns = encoding.at("band").at("columns").get<int>();
  const int bits = encoding.at("identity_bits").get<int>();
  const double scale = static_cast<double>(frame.width) / source_width;
  const auto cell = [&](int row, int column) {
    const int x0 = static_cast<int>((column * cell_px + cell_px / 4.0) * scale);
    const int x1 = static_cast<int>((column * cell_px + cell_px * 3 / 4.0) * scale);
    const int y0 = static_cast<int>((row * cell_px + cell_px / 4.0) * scale);
    const int y1 = static_cast<int>((row * cell_px + cell_px * 3 / 4.0) * scale);
    double luma = 0;
    int count = 0;
    for (int y = y0; y < y1; ++y) {
      for (int x = x0; x < x1; ++x) {
        const auto& p = frame.pixels[static_cast<std::size_t>(y) * frame.width + x];
        luma += 0.299 * p.r + 0.587 * p.g + 0.114 * p.b;
        ++count;
      }
    }
    return luma / count > 128.0 ? 1 : 0;
  };
  for (int column = 0; column < columns; ++column) {
    if (cell(0, column) == cell(1, column)) return -1;
  }
  if (cell(0, 0) != 1 || cell(0, 1) != 0 || cell(0, columns - 2) != 0 ||
      cell(0, columns - 1) != 1) {
    return -1;
  }
  int identity = 0;
  for (int bit = 0; bit < bits; ++bit) identity = (identity << 1) | cell(0, 2 + bit);
  return identity;
}

EntityCropPixels whole_frame(const svp::vision::ColorRasterFrame& frame) {
  return {frame.width, frame.height, frame.pixels};
}

// A window replay that stops after the last output it needs gives exactly
// the frames the whole replay gives there.
void check_early_stop(const fs::path& media, const fs::path& ffmpeg, int width, int height,
                      const std::vector<std::int64_t>& timestamps, const std::string& name) {
  svp::media::MediaIngestPlan plan;
  plan.source_path = media;
  const auto whole =
      svp::vision::decode_visual_entity_window(plan, ffmpeg, width, height, timestamps).frames;
  const auto check = [&](const std::vector<std::size_t>& ordinals) {
    const auto frames = svp::vision::decode_visual_entity_window_outputs(
        media, ffmpeg, width, height, timestamps, ordinals);
    std::size_t supplied = 0;
    for (const std::size_t ordinal : ordinals) supplied += ordinal < whole.size() ? 1 : 0;
    require(frames.size() == supplied, name + ": the replay supplies what the whole one has");
    for (std::size_t index = 0; index < frames.size(); ++index) {
      require(whole_frame(frames[index]) == whole_frame(whole[ordinals[index]]) &&
                  frames[index].timestamp_us == timestamps[ordinals[index]],
              name + ": output " + std::to_string(ordinals[index]) +
                  " is the same however early the replay stops");
    }
  };
  std::vector<std::size_t> every_other;
  for (std::size_t ordinal = 0; ordinal < timestamps.size(); ++ordinal) {
    check({ordinal});
    if (ordinal % 2 == 0) every_other.push_back(ordinal);
  }
  check(every_other);
}

void check_fixture(const fs::path& directory, const std::string& name,
                   const std::filesystem::path& ffmpeg) {
  std::ifstream manifest_file(directory / (name + ".manifest.json"));
  const Json manifest = Json::parse(manifest_file);
  const Json& encoding = manifest.at("identity_encoding");
  const auto source = svp::vision::ffmpeg_entity_crop_frame_source(
      directory / manifest.at("media").get<std::string>(), ffmpeg);
  const int width = manifest.at("rasters").at("canonical")[0].get<int>();
  const int height = manifest.at("rasters").at("canonical")[1].get<int>();

  // The tracker's ownership as its fold would record it.
  std::vector<std::size_t> succeeded;
  for (const Json& window : manifest.at("tracker_replay")) {
    if (window.at("observed").at("status") == "tracked") {
      succeeded.push_back(window.at("window_index").get<std::size_t>());
    }
  }
  const Json& policy = manifest.at("tracking_policy");
  const Json parameters = {
      {"visual_entity_sampling",
       {{"sample_interval_us", policy.at("sample_interval_us")},
        {"window_duration_us", policy.at("window_duration_us")},
        {"window_overlap_us", policy.at("window_overlap_us")}}},
      {"window_ownership",
       {{"duration_us", manifest.at("timing").at("duration_us")},
        {"succeeded_window_indices", succeeded}}}};
  const auto ownership = svp::vision::read_visual_entity_window_ownership(parameters);
  require(ownership.has_value(), name + ": ownership");

  // Every owned tracker frame and every OCR sample, cropped whole, and the
  // fixture's panel boxes where it names them.
  std::vector<EntityCropJob> jobs;
  std::vector<int> identities;
  for (const Json& window : manifest.at("tracker_replay")) {
    require(ownership->windows.at(window.at("window_index").get<std::size_t>()).timestamps_us.size() ==
                window.at("frame_count").get<std::size_t>(),
            name + ": the rebuilt plan has the fixture's windows");
    for (const Json& ordinal : window.at("ordinals")) {
      if (!ordinal.at("owned").get<bool>()) continue;
      const auto owner =
          svp::vision::visual_entity_region_owner(*ownership, ordinal.at("requested_us"));
      require(owner.has_value() && owner->window_index == window.at("window_index") &&
                  owner->output_ordinal == ordinal.at("ordinal"),
              name + ": the recorded ownership finds the window that emitted " +
                  ordinal.at("requested_us").dump());
      jobs.push_back({.decode = window_replay(*ownership, *owner), .raster_width = width, .raster_height = height,
                      .x0 = 0, .y0 = 0, .x1 = width, .y1 = height});
      identities.push_back(ordinal.at("decoded_identity").get<int>());
    }
  }
  for (const Json& sample : manifest.at("ocr_replay").at("samples")) {
    if (sample.at("exit_status") != 0) continue;
    jobs.push_back({.decode = svp::vision::EntityCropSampleSeek{sample.at("seek_us")},
                    .raster_width = width, .raster_height = height,
                    .x0 = 0, .y0 = 0, .x1 = width, .y1 = height});
    identities.push_back(sample.at("decoded_identity").get<int>());
  }
  require(!jobs.empty(), name + ": the fixture has crops to replay");

  const auto shared = crop_all(jobs, source, 4);
  for (std::size_t index = 0; index < jobs.size(); ++index) {
    require(read_identity(shared.at(index), encoding) == identities[index],
            name + ": crop " + std::to_string(index) + " shows the frame its evidence decoded (" +
                std::to_string(identities[index]) + ")");
  }

  for (const auto& window : ownership->windows) {
    check_early_stop(directory / manifest.at("media").get<std::string>(), ffmpeg, width, height,
                     window.timestamps_us, name);
  }

  // Same-frame groups equal crops prepared alone, for the fixture's own boxes.
  for (const Json& entry : manifest.at("cases")) {
    if (!entry.contains("owned_ordinals") || !entry.at("owned_ordinals").is_array()) continue;
    for (const Json& owned : entry.at("owned_ordinals")) {
      if (!owned.contains("panel_box_canonical")) continue;
      const auto owner =
          svp::vision::visual_entity_region_owner(*ownership, owned.at("requested_us"));
      require(owner.has_value(), name + ": the case's frame has an owner");
      const Json& box = owned.at("panel_box_canonical");
      const EntityCropJob job{.decode = window_replay(*ownership, *owner), .raster_width = width, .raster_height = height,
                              .x0 = box[0], .y0 = box[1], .x1 = box[2], .y1 = box[3]};
      const auto alone = crop_all(std::span(&job, 1), source, 1).at(0);
      std::size_t whole_index = 0;
      while (!(jobs[whole_index].decode == job.decode)) ++whole_index;
      const auto in_group = svp::vision::cut_entity_crop(
          {"", 0, width, height, false, shared.at(whole_index).pixels}, job);
      require(in_group.has_value() && *in_group == alone,
              name + ": the panel cut from the shared decode equals the panel prepared alone");
    }
  }
  std::cout << name << ": " << jobs.size() << " crops replay their evidence frames\n";
}

void test_crop_pixel_equality_fixtures() {
  const char* configured = std::getenv("SVP_ENTITY_CROP_TEST_FFMPEG");
  const fs::path ffmpeg = configured != nullptr ? configured : "ffmpeg";
  if (!svp::vision::ffmpeg_executable_available(ffmpeg)) {
    std::cout << "Skipping crop pixel equality: no ffmpeg (set SVP_ENTITY_CROP_TEST_FFMPEG)\n";
    return;
  }
  const fs::path directory =
      fs::path(SVP_SOURCE_DIR) / "packages" / "svp-vision" / "tests" / "fixtures" /
      "crop_pixel_equality";
  for (const char* name :
       {"vfr_irregular_pts", "nonaligned_seek_long_gop", "failed_overlap_window"}) {
    check_fixture(directory, name, ffmpeg);
  }
}

// Validation: a package with a tracked and an OCR-derived entity.
constexpr std::string_view kTrackedEntity = "entity_000001";
constexpr std::string_view kTextEntity = "entity_000002";

// The entity layers, with primary_embedding_ref on the entities in
// `referenced`, as the join applies it.
void write_entity_layers(const fs::path& staging, const std::vector<std::string>& referenced) {
  write_lines(staging / "timeline" / "frames.jsonl",
              {frame(std::string(vt::kFrameId), vt::kFramePtsUs, 100, 50),
               frame("frame_000007", 500'000, 100, 50), frame("frame_000008", 750'000, 100, 50)});
  std::vector<Json> entities{{{"id", kTrackedEntity}},
                             text_entity(std::string(kTextEntity), {"text_region_000002"})};
  for (Json& entity : entities) {
    const std::string id = entity.at("id");
    if (std::find(referenced.begin(), referenced.end(), id) != referenced.end()) {
      entity["primary_embedding_ref"] =
          svp::package::embedding_record_id(EmbeddingInputKind::entity_primary_crop, id);
    }
  }
  write_lines(staging / "entities" / "entities.jsonl", entities);
  write_lines(staging / "spatial" / "regions.jsonl",
              {spatial_region("region_000001", std::string(kTrackedEntity), "frame_000007",
                              {10, 10, 40, 30}),
               spatial_region("region_000002", std::string(kTrackedEntity), "frame_000008",
                              {0, 0, 20, 20})});
  write_lines(staging / "text" / "text_regions.jsonl",
              {{{"text_region_id", vt::kTextRegionId},
                {"start_us", vt::kTextRegionStartUs},
                {"end_us", vt::kTextRegionEndUs}},
               {{"text_region_id", "text_region_000002"},
                {"start_us", 750'000},
                {"end_us", 750'000},
                {"bbox_px", {5, 5, 25, 15}}}});
  write_lines(staging / "text" / "text_observations.jsonl",
              {{{"text_observation_id", vt::kTextObservationId},
                {"text_region_id", vt::kTextRegionId},
                {"raw_text", "Total 42"},
                {"normalized_text", "total 42"}},
               {{"text_observation_id", "text_obs_000002"},
                {"text_region_id", "text_region_000002"},
                {"raw_text", ""},
                {"normalized_text", ""},
                {"source_frame_ids", {"frame_000008"}}}});
}

vt::FixtureRow crop_row(std::string_view entity, std::string_view evidence_kind,
                        std::string_view evidence_ref, std::string_view frame_id,
                        std::int64_t pts_us, Json box, std::uint32_t seed) {
  vt::FixtureRow fixture;
  fixture.row.id = svp::package::embedding_record_id(EmbeddingInputKind::entity_primary_crop, entity);
  fixture.row.set_id = vt::crop_set().id;
  fixture.row.input_kind = EmbeddingInputKind::entity_primary_crop;
  fixture.row.input_ref = std::string(entity);
  fixture.row.time = svp::package::EmbeddingSample{.sample_time_us = pts_us,
                                                   .source_frame_ref = std::string(frame_id)};
  const auto kind = evidence_kind == "spatial_region" ? EntityCropEvidenceKind::spatial_region
                                                      : EntityCropEvidenceKind::text_region;
  fixture.row.locators = {
      {"source_evidence_kind", std::string(evidence_kind)},
      {"source_evidence_ref", std::string(evidence_ref)},
      {"crop_box_px", std::move(box)},
      {"sampling_policy_id", std::string(svp::package::entity_crop_sampling_policy_id(kind))}};
  fixture.vector = vt::unit_vector(vt::crop_set().dimension, seed);
  return fixture;
}

vt::FixtureRow tracked_row() {
  return crop_row(kTrackedEntity, "spatial_region", "region_000001", "frame_000007", 500'000,
                  {10, 10, 40, 30}, 11);
}

vt::FixtureRow text_row() {
  return crop_row(kTextEntity, "text_region", "text_region_000002", "frame_000008", 750'000,
                  {5, 5, 25, 15}, 12);
}

std::vector<svp::validation::ValidationFinding> entity_findings(
    std::vector<vt::FixtureRow> crop_rows, const std::string& name,
    bool with_entities = true) {
  std::vector<vt::FixtureRow> rows = vt::complete_rows();
  rows.insert(rows.end(), crop_rows.begin(), crop_rows.end());
  vt::PackageSpec spec{.rows = rows, .coverage = vt::coverage_record()};
  std::vector<std::string> referenced;
  for (const auto& row : crop_rows) referenced.push_back(row.row.input_ref);
  if (with_entities) {
    spec.edit_staging = [referenced](const fs::path& staging) {
      write_entity_layers(staging, referenced);
    };
  }
  if (!crop_rows.empty()) spec.sets.push_back(vt::crop_set());
  return vt::embedding_findings(vt::build_and_validate(name, spec));
}

const std::string kIndexPath = "/embeddings/embeddings.index.jsonl";

void test_validator_replays_winners_and_bounds() {
  require(entity_findings({}, "entity-crop-none", false).empty(),
          "a package with no retained entities passes entity crop coverage");

  const auto valid = entity_findings({tracked_row(), text_row()}, "entity-crop-valid");
  for (const auto& finding : valid) std::cerr << finding.code << " " << finding.message << '\n';
  require(valid.empty(), "tracked and OCR-derived crops that replay their evidence pass");

  require(vt::has_finding(entity_findings({tracked_row()}, "entity-crop-missing"),
                          svp::validation::kCodeEmbeddingRequiredCoverageMissing,
                          kIndexPath + "#entity_primary_crop"),
          "a retained entity without its crop is missing coverage");

  const auto wrong_winner = entity_findings(
      {crop_row(kTrackedEntity, "spatial_region", "region_000002", "frame_000008", 750'000,
                {0, 0, 20, 20}, 11),
       text_row()},
      "entity-crop-wrong-winner");
  require(vt::has_code(wrong_winner, svp::validation::kCodeEmbeddingUnresolvedReference),
          "a smaller region than the policy's winner is the wrong evidence");

  auto shifted = tracked_row();
  shifted.row.locators["crop_box_px"] = Json({10, 10, 41, 30});
  require(vt::has_code(entity_findings({shifted, text_row()}, "entity-crop-wrong-bounds"),
                       svp::validation::kCodeEmbeddingRecordInvalid),
          "bounds that differ from the winner's are an invalid record");

  auto late = text_row();
  late.row.time = svp::package::EmbeddingSample{.sample_time_us = 750'001,
                                                .source_frame_ref = "frame_000008"};
  require(vt::has_code(entity_findings({tracked_row(), late}, "entity-crop-wrong-time"),
                       svp::validation::kCodeEmbeddingRecordInvalid),
          "a sample time other than the winner frame's is an invalid record");
}

struct NullSink : svp::builder::BuildProgressSink {
  void emit(const svp::builder::ProgressEvent&) override {}
};

// Staging for the join: the completed transcript every real build has by
// then, and one OCR-derived entity with its text evidence.
void write_join_entities(const fs::path& staging) {
  vt::write_completed_empty_transcript(staging);
  write_lines(staging / "timeline" / "frames.jsonl", {frame("frame_000001", 0, 100, 50)});
  write_lines(staging / "entities" / "entities.jsonl",
              {text_entity("entity_000001", {"text_region_000001"})});
  write_lines(staging / "text" / "text_regions.jsonl",
              {{{"text_region_id", "text_region_000001"}, {"bbox_px", {0, 0, 10, 10}}}});
  write_lines(staging / "text" / "text_observations.jsonl",
              {{{"text_observation_id", "text_obs_000001"},
                {"text_region_id", "text_region_000001"},
                {"source_frame_ids", {"frame_000001"}}}});
}

std::vector<Json> read_lines(const fs::path& path) {
  std::vector<Json> records;
  std::ifstream file(path);
  std::string line;
  while (std::getline(file, line)) {
    if (!line.empty()) records.push_back(Json::parse(line));
  }
  return records;
}

void test_switch_off_writes_nothing_and_records_the_omission() {
  const fs::path staging = make_directory("off");
  write_join_entities(staging);
  svp::builder::BuildPipelineOptions options;
  options.capability_switches.entity_crop_embeddings = false;
  Json output;
  NullSink sink;
  svp::builder::BuildPipelineContext context{options, {}, {}, staging, {}, false, output, {}, sink};
  const auto result = svp::builder::run_package_embedding_stage(
      context, svp::builder::make_package_embedding_settings(options), {});
  require(result.embedding_count == 0, "no crop vector is committed");
  require(read_lines(staging / std::string(svp::package::kEmbeddingIndexPath)).empty(),
          "no entity row is written");
  for (const Json& entity : read_lines(staging / "entities" / "entities.jsonl")) {
    require(!entity.contains("primary_embedding_ref"), "no entity reference is written");
  }
  const Json state = result.coverage_record.at("categories").at("entity_primary_crop");
  require(state.at("state") == "omitted_by_request" &&
              state.at("switch") == "--entity-crop-embeddings",
          "the coverage record names the requested omission");
  fs::remove_all(staging);
}

void test_join_covers_no_entities_and_fails_without_a_crop() {
  const fs::path empty = make_directory("none");
  vt::write_completed_empty_transcript(empty);
  svp::builder::BuildPipelineOptions options;
  Json output;
  NullSink sink;
  svp::builder::BuildPipelineContext none{options, {}, {}, empty, {}, false, output, {}, sink};
  const auto covered = svp::builder::run_package_embedding_stage(
      none, svp::builder::make_package_embedding_settings(options), {});
  require(covered.coverage_record.at("categories").at("entity_primary_crop").at("state") ==
              "enabled",
          "no retained entities is covered with zero vectors");
  fs::remove_all(empty);

  const fs::path staging = make_directory("no-model");
  write_join_entities(staging);
  options.model_cache_dir = staging / "no-model-cache";
  svp::builder::BuildPipelineContext context{options, {}, {}, staging, {}, false, output, {}, sink};
  bool threw = false;
  try {
    (void)svp::builder::run_package_embedding_stage(
        context, svp::builder::make_package_embedding_settings(options), {});
  } catch (const svp::builder::EmbeddingCoverageError& error) {
    threw = error.gap().category == Category::entity_primary_crop &&
            error.gap().missing_count == 1 && !error.producer_blocker().empty();
  }
  require(threw, "an entity whose crop cannot be embedded fails coverage with the blocker");
  fs::remove_all(staging);
}

// A tracker whose windows all failed records window_ownership without
// sampling options. It owns no region, and text-region winners are cropped
// exactly as with no tracker record at all.
void test_all_failed_tracking_keeps_text_crops() {
  svp::vision::VisualEntityPipelineOptions options;
  options.assembly.retain_artifacts_in_memory = true;
  svp::vision::VisualEntityPipelinePlan plan;
  plan.sampling = {.sample_interval_us = 500'000,
                   .window_duration_us = 2'000'000,
                   .window_overlap_us = 500'000};
  plan.duration_us = 5'000'000;
  plan.windows = svp::vision::make_visual_entity_sampling_plan(plan.duration_us, plan.sampling);
  svp::vision::VisualEntityWindowFold fold(options, plan, {}, nullptr);
  for (std::size_t index = 0; index < plan.windows.size(); ++index) {
    svp::vision::VisualEntityWindowOutcome outcome;
    outcome.status = svp::vision::VisualEntityWindowStatus::decode_failed;
    fold.append(index, std::move(outcome));
  }
  const Json parameters = fold.finish().assembled.tracker_result.parameters_json;
  require(parameters.contains(std::string(svp::vision::kVisualEntityWindowOwnershipKey)) &&
              !parameters.contains(std::string(svp::vision::kVisualEntitySamplingKey)),
          "a tracker with no tracked window records ownership without sampling options");
  require(!svp::vision::read_visual_entity_window_ownership(parameters).has_value(),
          "a tracker with no tracked window owns no region");

  svp::builder::BuildPipelineOptions build;
  Json output;
  NullSink sink;
  const fs::path cache = make_directory("all-failed-cache") / "no-model-cache";
  build.model_cache_dir = cache;
  const auto join_blocker = [&](const fs::path& staging) -> std::optional<std::string> {
    svp::builder::BuildPipelineContext context{build, {}, {}, staging, {}, false, output, {}, sink};
    try {
      (void)svp::builder::run_package_embedding_stage(
          context, svp::builder::make_package_embedding_settings(build), {});
    } catch (const svp::builder::EmbeddingCoverageError& error) {
      if (error.gap().category == Category::entity_primary_crop &&
          error.gap().missing_count == 1) {
        return error.producer_blocker();
      }
    } catch (const std::exception&) {
      // Any other failure is not the coverage path the text crop takes.
    }
    return std::nullopt;
  };
  const fs::path untracked = make_directory("untracked");
  write_join_entities(untracked);
  const fs::path failed = make_directory("all-failed");
  write_join_entities(failed);
  write_lines(failed / std::string(svp::package::kProcessorsEntry),
              {{{"id", "proc_visual_entity_tracker_0001"}, {"parameters", parameters}}});
  const auto expected = join_blocker(untracked);
  require(expected.has_value(), "without a model the text crop fails coverage");
  require(join_blocker(failed) == expected,
          "with every window failed, the text crop takes the same path as with no tracker");
  fs::remove_all(untracked);
  fs::remove_all(failed);
  fs::remove_all(cache.parent_path());
}

void test_references_apply_and_roll_back() {
  const fs::path staging = make_directory("refs");
  write_lines(staging / "entities" / "entities.jsonl",
              {{{"id", "entity_000001"}}, {{"id", "entity_000002"}}});
  svp::vision::ProducedEmbedding crop;
  crop.source_id = "entity_000002";
  crop.input_ref = "entity_000002";
  crop.input_kind = "entity_primary_crop";
  svp::vision::ProducedEmbedding other;
  other.source_id = "shot_000001";
  other.input_ref = "shot_000001";
  other.input_kind = "shot_keyframe";
  const std::vector<svp::vision::ProducedEmbedding> committed{other, crop};
  svp::package::apply_entity_primary_crop_embedding_references(staging, committed);
  auto entities = read_lines(staging / "entities" / "entities.jsonl");
  require(!entities[0].contains("primary_embedding_ref") &&
              entities[1].at("primary_embedding_ref") == "embed_entity_000002",
          "only the cropped entity names its row");
  svp::package::remove_entity_primary_crop_embedding_references(staging);
  entities = read_lines(staging / "entities" / "entities.jsonl");
  require(!entities[1].contains("primary_embedding_ref") && entities[1].at("id") == "entity_000002",
          "a later attempt rolls the reference back and keeps the record");
  fs::remove_all(staging);
}

void test_categories_are_registered() {
  for (const Category category : std::array{Category::entity_primary_crop}) {
    const std::string key(svp::package::embedding_coverage_category_info(category).key);
    (void)svp::builder::embedding_category_producer_of(category);
    require(svp::validation::embedding_category_validation(category).category == category,
            key + " has its validation unit");
  }
}

}  // namespace

int main() {
  test_categories_are_registered();
  test_policy_selects_reproducible_evidence();
  test_window_ownership_recovers_the_owning_window();
  test_fold_window_ownership_is_independent_of_route();
  test_shared_decode_matches_individual_crops_in_order();
  test_crop_fit_input_follows_the_contract();
  test_crop_pixel_equality_fixtures();
  test_validator_replays_winners_and_bounds();
  test_switch_off_writes_nothing_and_records_the_omission();
  test_join_covers_no_entities_and_fails_without_a_crop();
  test_all_failed_tracking_keeps_text_crops();
  test_references_apply_and_roll_back();
  std::cout << "All entity crop embedding tests passed.\n";
  return 0;
}
