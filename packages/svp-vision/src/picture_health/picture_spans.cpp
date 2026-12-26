#include "svp/vision/picture_health/picture_spans.hpp"

#include "svp/vision/dense_scan/dense_scan_policy.hpp"
#include "svp/vision/picture_health/picture_health_policy.hpp"
#include "svp/vision/picture_health/visual_field.hpp"

#include <algorithm>
#include <functional>
#include <tuple>

namespace svp::vision::picture_health {
namespace {

using dense_scan::kBytesPerPixel;
using dense_scan::kRasterCells;

// A span must not be empty (RC2 §7 rule 3): a frame whose length cannot be
// told from the source lasts this long.
constexpr std::int64_t kShortestFrameUs = 1;

double area(std::uint32_t cells) {
  return static_cast<double>(cells) / static_cast<double>(kRasterCells);
}

bool is_black(const PictureFrameMeasure& frame) {
  return static_cast<std::uint64_t>(frame.black_cells) * 100 >=
         static_cast<std::uint64_t>(kBlackAreaPercent) * kRasterCells;
}

bool is_frozen(const PictureFrameMeasure& frame) {
  return frame.held_delta && *frame.held_delta <= kFreezeDeltaCeiling;
}

bool is_crushed(const PictureFrameMeasure& frame) {
  // A black picture is all floor; it is reported as black instead.
  return !is_black(frame) && frame.crushed_field;
}

bool is_clipped(const PictureFrameMeasure& frame) { return frame.clipped_field; }

struct Scan {
  const std::vector<PictureFrameMeasure>& frames;
  const std::vector<std::optional<FrameInterval>>& intervals;
  std::size_t first_timed = 0;
  std::size_t last_timed = 0;
};

// Frames [first, last] as a span of `kind`, without its measurements.
PictureSpan span_over(const Scan& scan, SpanKind kind, std::size_t first, std::size_t last) {
  PictureSpan span;
  span.kind = kind;
  span.start_us = scan.intervals[first]->start_us;
  span.end_us = scan.intervals[last]->end_us;
  span.first_frame = first;
  span.frame_count = last - first + 1;
  span.starts_at_head = first == scan.first_timed;
  span.ends_at_tail = last == scan.last_timed;
  double luma = 0.0;
  for (std::size_t frame = first; frame <= last; ++frame) luma += scan.frames[frame].luma_mean;
  span.luma_mean = luma / static_cast<double>(span.frame_count);
  return span;
}

// Runs of timed frames that all meet `condition`, as [first, last] pairs.
std::vector<std::pair<std::size_t, std::size_t>> runs(
    const Scan& scan, const std::function<bool(const PictureFrameMeasure&)>& condition) {
  std::vector<std::pair<std::size_t, std::size_t>> found;
  std::optional<std::size_t> open;
  for (std::size_t frame = 0; frame < scan.frames.size(); ++frame) {
    const bool member = scan.intervals[frame].has_value() && condition(scan.frames[frame]);
    if (member && !open) open = frame;
    if (!member && open) {
      found.emplace_back(*open, frame - 1);
      open.reset();
    }
  }
  if (open) found.emplace_back(*open, scan.frames.size() - 1);
  return found;
}

bool long_enough(const PictureSpan& span, std::int64_t minimum_us) {
  return span.end_us - span.start_us >= minimum_us;
}

void add_black_spans(const Scan& scan, std::vector<PictureSpan>& spans) {
  for (const auto& [first, last] : runs(scan, is_black)) {
    PictureSpan span = span_over(scan, SpanKind::black, first, last);
    if (!long_enough(span, kBlackMinimumDurationUs)) continue;
    std::uint32_t fewest_black = static_cast<std::uint32_t>(kRasterCells);
    double brightest = 0.0;
    for (std::size_t frame = first; frame <= last; ++frame) {
      fewest_black = std::min(fewest_black, scan.frames[frame].black_cells);
      brightest = std::max(brightest, scan.frames[frame].luma_max);
    }
    span.measurements = {{"black_area_min", area(fewest_black)}, {"luma_max", brightest}};
    spans.push_back(std::move(span));
  }
}

void add_freeze_spans(const Scan& scan, std::vector<PictureSpan>& spans) {
  for (auto [first, last] : runs(scan, is_frozen)) {
    double largest = 0.0;
    for (std::size_t frame = first; frame <= last; ++frame) {
      largest = std::max(largest, *scan.frames[frame].held_delta);
    }
    // The first repeat matches the frame before it, where the held picture
    // starts.
    if (first > 0 && scan.intervals[first - 1]) --first;
    PictureSpan span = span_over(scan, SpanKind::freeze, first, last);
    if (!long_enough(span, kFreezeMinimumDurationUs)) continue;
    span.measurements = {{"delta_max", largest}};
    spans.push_back(std::move(span));
  }
}

void add_exposure_spans(const Scan& scan, SpanKind kind, std::vector<PictureSpan>& spans) {
  const bool crushed = kind == SpanKind::crushed;
  const auto cells_of = [crushed](const PictureFrameMeasure& frame) {
    return crushed ? frame.crushed_cells : frame.clipped_cells;
  };
  for (const auto& [first, last] : runs(scan, crushed ? is_crushed : is_clipped)) {
    PictureSpan span = span_over(scan, kind, first, last);
    if (!long_enough(span, kExposureMinimumDurationUs)) continue;
    std::uint32_t most = 0;
    std::uint64_t total = 0;
    for (std::size_t frame = first; frame <= last; ++frame) {
      most = std::max(most, cells_of(scan.frames[frame]));
      total += cells_of(scan.frames[frame]);
    }
    const double mean = static_cast<double>(total) /
                        (static_cast<double>(span.frame_count) * static_cast<double>(kRasterCells));
    span.measurements = crushed
                            ? nlohmann::json{{"crushed_area_max", area(most)},
                                             {"crushed_area_mean", mean}}
                            : nlohmann::json{{"clipped_area_max", area(most)},
                                             {"clipped_area_mean", mean}};
    spans.push_back(std::move(span));
  }
}

// A field placement flashes in every window of kFlashWindowUs, from one of
// its transitions, that holds more than kFlashTransitionsAllowed of its
// transitions; its windows that share a transition form one run. Runs of
// any placements that share a frame form one flash span.
void add_flash_spans(const Scan& scan, const std::vector<FlashTransition>& all,
                     std::vector<PictureSpan>& spans) {
  std::vector<const FlashTransition*> timed;
  for (const FlashTransition& transition : all) {
    if (scan.intervals[transition.frame_index]) timed.push_back(&transition);
  }
  const auto start_of = [&](std::size_t transition) {
    return scan.intervals[timed[transition]->frame_index]->start_us;
  };

  // A run of one placement, as positions in `timed`.
  struct Run {
    std::size_t first = 0;
    std::size_t last = 0;
    std::size_t transitions = 0;
    std::size_t window_max = 0;
  };
  std::vector<Run> runs;
  std::vector<std::size_t> own;
  for (std::size_t placement = 0; placement < kFieldPlacements; ++placement) {
    own.clear();
    for (std::size_t transition = 0; transition < timed.size(); ++transition) {
      if (timed[transition]->placements[placement]) own.push_back(transition);
    }
    if (own.size() <= static_cast<std::size_t>(kFlashTransitionsAllowed)) continue;
    // Runs of this placement, as positions in `own`.
    std::vector<Run> placement_runs;
    std::size_t window_end = 0;
    for (std::size_t first = 0; first < own.size(); ++first) {
      window_end = std::max(window_end, first);
      while (window_end + 1 < own.size() &&
             start_of(own[window_end + 1]) - start_of(own[first]) < kFlashWindowUs) {
        ++window_end;
      }
      const std::size_t count = window_end - first + 1;
      if (count <= static_cast<std::size_t>(kFlashTransitionsAllowed)) continue;
      if (!placement_runs.empty() && first <= placement_runs.back().last) {
        placement_runs.back().last = window_end;
        placement_runs.back().window_max = std::max(placement_runs.back().window_max, count);
      } else {
        placement_runs.push_back(Run{first, window_end, 0, count});
      }
    }
    for (const Run& run : placement_runs) {
      runs.push_back(Run{own[run.first], own[run.last], run.last - run.first + 1,
                         run.window_max});
    }
  }

  std::sort(runs.begin(), runs.end(),
            [](const Run& left, const Run& right) { return left.first < right.first; });
  std::vector<Run> merged;
  for (const Run& run : runs) {
    if (!merged.empty() && run.first <= merged.back().last) {
      Run& span = merged.back();
      span.last = std::max(span.last, run.last);
      span.transitions = std::max(span.transitions, run.transitions);
      span.window_max = std::max(span.window_max, run.window_max);
    } else {
      merged.push_back(run);
    }
  }

  for (const Run& run : merged) {
    PictureSpan span = span_over(scan, SpanKind::flash, timed[run.first]->frame_index,
                                 timed[run.last]->frame_index);
    double change = 0.0;
    double field = 0.0;
    for (std::size_t transition = run.first; transition <= run.last; ++transition) {
      change = std::max(change, timed[transition]->luminance_change);
      field = std::max(field, timed[transition]->field_area);
    }
    span.measurements = {{"transition_count", run.transitions},
                         {"transitions_per_window_max", run.window_max},
                         {"luminance_change_max", change},
                         {"field_area_max", field}};
    spans.push_back(std::move(span));
  }
}

}  // namespace

PictureFrameMeasure measure_picture(const dense_scan::DenseScanFrame& frame,
                                    const dense_scan::FrameSignals& signals,
                                    std::optional<double> held_delta) {
  PictureFrameMeasure measure;
  measure.luma_mean = signals.luma_mean;
  measure.luma_min = signals.luma_min;
  measure.luma_max = signals.luma_max;
  measure.black_cells = dense_scan::cells_at_or_below(signals.luma_histogram,
                                                      kBlackLumaCeilingCode);
  measure.crushed_cells = dense_scan::cells_at_or_below(signals.luma_histogram,
                                                        kCrushedLumaCeilingCode);
  measure.clipped_cells = dense_scan::cells_at_or_above(signals.luma_histogram,
                                                        kClippedLumaFloorCode);
  measure.held_delta = held_delta;
  if (measure.crushed_cells > 0 || measure.clipped_cells > 0) {
    std::vector<int> crushed(kRasterCells, 0);
    std::vector<int> clipped(kRasterCells, 0);
    for (std::size_t cell = 0; cell < kRasterCells; ++cell) {
      const std::size_t at = cell * kBytesPerPixel;
      const int luma = dense_scan::luma_code(frame.rgb[at], frame.rgb[at + 1], frame.rgb[at + 2]);
      crushed[cell] = luma <= kCrushedLumaCeilingCode ? 1 : 0;
      clipped[cell] = luma >= kClippedLumaFloorCode ? 1 : 0;
    }
    measure.crushed_field = any_full_field(crushed);
    measure.clipped_field = any_full_field(clipped);
  }
  return measure;
}

std::vector<std::optional<FrameInterval>> frame_intervals(
    const std::vector<std::optional<std::int64_t>>& frame_pts_us,
    std::optional<std::int64_t> nominal_frame_duration_us) {
  const std::size_t count = frame_pts_us.size();
  // The time of the next timed frame after each frame.
  std::vector<std::optional<std::int64_t>> next_start(count);
  for (std::size_t frame = count; frame-- > 1;) {
    next_start[frame - 1] = frame_pts_us[frame] ? frame_pts_us[frame] : next_start[frame];
  }
  std::vector<std::optional<FrameInterval>> intervals(count);
  std::optional<std::int64_t> last_gap;
  for (std::size_t frame = 0; frame < count; ++frame) {
    if (!frame_pts_us[frame]) continue;
    const std::int64_t start = *frame_pts_us[frame];
    const std::optional<std::int64_t> next = next_start[frame];
    std::int64_t end = 0;
    if (next && *next > start) {
      end = *next;
      last_gap = end - start;
    } else if (nominal_frame_duration_us) {
      end = start + *nominal_frame_duration_us;
    } else {
      end = start + last_gap.value_or(kShortestFrameUs);
    }
    intervals[frame] = FrameInterval{start, end};
  }
  return intervals;
}

std::vector<PictureSpan> find_picture_spans(
    const std::vector<PictureFrameMeasure>& frames,
    const std::vector<std::optional<FrameInterval>>& intervals,
    const std::vector<FlashTransition>& transitions) {
  std::vector<PictureSpan> spans;
  const auto first_timed =
      std::find_if(intervals.begin(), intervals.end(), [](const auto& at) { return at.has_value(); });
  if (first_timed == intervals.end()) return spans;
  const auto last_timed =
      std::find_if(intervals.rbegin(), intervals.rend(), [](const auto& at) { return at.has_value(); });
  const Scan scan{frames, intervals,
                  static_cast<std::size_t>(first_timed - intervals.begin()),
                  static_cast<std::size_t>(intervals.rend() - last_timed - 1)};

  add_black_spans(scan, spans);
  add_freeze_spans(scan, spans);
  add_flash_spans(scan, transitions, spans);
  add_exposure_spans(scan, SpanKind::crushed, spans);
  add_exposure_spans(scan, SpanKind::clipped, spans);
  std::sort(spans.begin(), spans.end(), [](const PictureSpan& left, const PictureSpan& right) {
    return std::tie(left.start_us, left.kind, left.end_us) <
           std::tie(right.start_us, right.kind, right.end_us);
  });
  return spans;
}

}  // namespace svp::vision::picture_health
