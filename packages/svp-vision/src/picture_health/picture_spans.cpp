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

// The timed frames in time order, ties in decode order; spans are runs of
// these positions.
struct Scan {
  const std::vector<PictureFrameMeasure>& frames;
  const std::vector<std::optional<FrameInterval>>& intervals;
  std::vector<std::size_t> order;
  // Each frame's place in `order`; empty for an untimed frame.
  std::vector<std::optional<std::size_t>> position;
  FrameInterval range;

  [[nodiscard]] const PictureFrameMeasure& at(std::size_t place) const {
    return frames[order[place]];
  }
  [[nodiscard]] const FrameInterval& interval(std::size_t place) const {
    return *intervals[order[place]];
  }
};

Scan scan_in_time_order(const std::vector<PictureFrameMeasure>& frames,
                        const std::vector<std::optional<FrameInterval>>& intervals,
                        const FrameInterval& range) {
  Scan scan{frames, intervals, {}, std::vector<std::optional<std::size_t>>(intervals.size()),
            range};
  for (std::size_t frame = 0; frame < intervals.size(); ++frame) {
    if (intervals[frame]) scan.order.push_back(frame);
  }
  std::stable_sort(scan.order.begin(), scan.order.end(), [&](std::size_t left, std::size_t right) {
    return intervals[left]->start_us < intervals[right]->start_us;
  });
  for (std::size_t place = 0; place < scan.order.size(); ++place) {
    scan.position[scan.order[place]] = place;
  }
  return scan;
}

// Positions [first, last] as a span of `kind`, without its measurements.
PictureSpan span_over(const Scan& scan, SpanKind kind, std::size_t first, std::size_t last) {
  PictureSpan span;
  span.kind = kind;
  span.start_us = scan.interval(first).start_us;
  span.end_us = scan.interval(first).end_us;
  span.first_frame = scan.order[first];
  span.frame_count = last - first + 1;
  double luma = 0.0;
  for (std::size_t place = first; place <= last; ++place) {
    span.end_us = std::max(span.end_us, scan.interval(place).end_us);
    luma += scan.at(place).luma_mean;
  }
  span.luma_mean = luma / static_cast<double>(span.frame_count);
  span.starts_at_head = span.start_us == scan.range.start_us;
  span.ends_at_tail = span.end_us == scan.range.end_us;
  return span;
}

// Runs of positions whose frames all meet `condition`, as [first, last] pairs.
std::vector<std::pair<std::size_t, std::size_t>> runs(
    const Scan& scan, const std::function<bool(const PictureFrameMeasure&)>& condition) {
  std::vector<std::pair<std::size_t, std::size_t>> found;
  std::optional<std::size_t> open;
  for (std::size_t place = 0; place < scan.order.size(); ++place) {
    const bool member = condition(scan.at(place));
    if (member && !open) open = place;
    if (!member && open) {
      found.emplace_back(*open, place - 1);
      open.reset();
    }
  }
  if (open) found.emplace_back(*open, scan.order.size() - 1);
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
    for (std::size_t place = first; place <= last; ++place) {
      fewest_black = std::min(fewest_black, scan.at(place).black_cells);
      brightest = std::max(brightest, scan.at(place).luma_max);
    }
    span.measurements = {{"black_area_min", area(fewest_black)}, {"luma_max", brightest}};
    spans.push_back(std::move(span));
  }
}

void add_freeze_spans(const Scan& scan, std::vector<PictureSpan>& spans) {
  for (auto [first, last] : runs(scan, is_frozen)) {
    double largest = 0.0;
    for (std::size_t place = first; place <= last; ++place) {
      largest = std::max(largest, *scan.at(place).held_delta);
    }
    // The first repeat matches the frame decoded before it, where the held
    // picture starts.
    if (first > 0 && scan.order[first - 1] + 1 == scan.order[first]) --first;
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
    for (std::size_t place = first; place <= last; ++place) {
      most = std::max(most, cells_of(scan.at(place)));
      total += cells_of(scan.at(place));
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
// any placements that share a frame form one flash span, which records what
// its runs' own transitions measured.
void add_flash_spans(const Scan& scan, const std::vector<FlashTransition>& all,
                     std::vector<PictureSpan>& spans) {
  // Each placement's timed transitions, in time order.
  struct Own {
    std::size_t place = 0;
    std::int64_t start_us = 0;
    std::uint8_t cells = 0;
    float luminance_change = 0.0F;
  };
  std::vector<std::vector<Own>> own(kFieldPlacements);
  for (const FlashTransition& transition : all) {
    const auto& place = scan.position[transition.frame_index];
    if (!place) continue;
    for (const FieldTransition& field : transition.fields) {
      own[field.placement].push_back(Own{*place, scan.interval(*place).start_us, field.cells,
                                         field.luminance_change});
    }
  }
  for (std::vector<Own>& transitions : own) {
    std::sort(transitions.begin(), transitions.end(),
              [](const Own& left, const Own& right) { return left.place < right.place; });
  }

  // A run, or a span of merged runs, as positions.
  struct Run {
    std::size_t first = 0;
    std::size_t last = 0;
    std::size_t transitions = 0;
    std::size_t window_max = 0;
    std::uint8_t cells_max = 0;
    double luminance_change_max = 0.0;
  };
  std::vector<Run> runs;
  for (std::vector<Own>& transitions : own) {
    if (transitions.size() > static_cast<std::size_t>(kFlashTransitionsAllowed)) {
      // Runs of this placement, as positions in `transitions`.
      std::vector<Run> placement_runs;
      std::size_t window_end = 0;
      for (std::size_t first = 0; first < transitions.size(); ++first) {
        window_end = std::max(window_end, first);
        while (window_end + 1 < transitions.size() &&
               transitions[window_end + 1].start_us - transitions[first].start_us <
                   kFlashWindowUs) {
          ++window_end;
        }
        const std::size_t count = window_end - first + 1;
        if (count <= static_cast<std::size_t>(kFlashTransitionsAllowed)) continue;
        if (!placement_runs.empty() && first <= placement_runs.back().last) {
          placement_runs.back().last = window_end;
          placement_runs.back().window_max = std::max(placement_runs.back().window_max, count);
        } else {
          placement_runs.push_back(Run{.first = first, .last = window_end, .window_max = count});
        }
      }
      for (Run run : placement_runs) {
        for (std::size_t at = run.first; at <= run.last; ++at) {
          run.cells_max = std::max(run.cells_max, transitions[at].cells);
          run.luminance_change_max = std::max<double>(run.luminance_change_max,
                                                      transitions[at].luminance_change);
        }
        run.transitions = run.last - run.first + 1;
        run.first = transitions[run.first].place;
        run.last = transitions[run.last].place;
        runs.push_back(run);
      }
    }
    transitions = {};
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
      span.cells_max = std::max(span.cells_max, run.cells_max);
      span.luminance_change_max = std::max(span.luminance_change_max, run.luminance_change_max);
    } else {
      merged.push_back(run);
    }
  }

  for (const Run& run : merged) {
    PictureSpan span = span_over(scan, SpanKind::flash, run.first, run.last);
    span.measurements = {{"transition_count", run.transitions},
                         {"transitions_per_window_max", run.window_max},
                         {"luminance_change_max", run.luminance_change_max},
                         {"field_area_max", static_cast<double>(run.cells_max) / kFieldCells}};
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
  std::vector<std::size_t> timed;
  for (std::size_t frame = 0; frame < frame_pts_us.size(); ++frame) {
    if (frame_pts_us[frame]) timed.push_back(frame);
  }
  std::stable_sort(timed.begin(), timed.end(), [&](std::size_t left, std::size_t right) {
    return *frame_pts_us[left] < *frame_pts_us[right];
  });
  // The next later time after each position, found from the end.
  std::vector<std::optional<std::int64_t>> next_later(timed.size());
  for (std::size_t place = timed.size(); place-- > 1;) {
    const std::int64_t later = *frame_pts_us[timed[place]];
    next_later[place - 1] =
        later > *frame_pts_us[timed[place - 1]] ? std::optional(later) : next_later[place];
  }
  std::vector<std::optional<FrameInterval>> intervals(frame_pts_us.size());
  std::optional<std::int64_t> last_gap;
  for (std::size_t place = 0; place < timed.size(); ++place) {
    const std::int64_t start = *frame_pts_us[timed[place]];
    std::int64_t end = 0;
    if (next_later[place]) {
      end = *next_later[place];
      last_gap = end - start;
    } else if (nominal_frame_duration_us) {
      end = start + *nominal_frame_duration_us;
    } else {
      end = start + last_gap.value_or(kShortestFrameUs);
    }
    intervals[timed[place]] = FrameInterval{start, end};
  }
  return intervals;
}

std::optional<FrameInterval> scan_range(
    const std::vector<std::optional<FrameInterval>>& intervals) {
  std::optional<FrameInterval> range;
  for (const std::optional<FrameInterval>& interval : intervals) {
    if (!interval) continue;
    if (!range) {
      range = interval;
      continue;
    }
    range->start_us = std::min(range->start_us, interval->start_us);
    range->end_us = std::max(range->end_us, interval->end_us);
  }
  return range;
}

std::vector<PictureSpan> find_picture_spans(
    const std::vector<PictureFrameMeasure>& frames,
    const std::vector<std::optional<FrameInterval>>& intervals,
    const std::vector<FlashTransition>& transitions) {
  std::vector<PictureSpan> spans;
  const std::optional<FrameInterval> range = scan_range(intervals);
  if (!range) return spans;
  const Scan scan = scan_in_time_order(frames, intervals, *range);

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
