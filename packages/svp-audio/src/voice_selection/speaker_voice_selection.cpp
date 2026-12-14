#include "svp/audio/voice_selection/speaker_voice_selection.hpp"

#include <algorithm>
#include <map>

namespace svp::audio::voice_selection {
namespace {

// Clamps to the analyzed extent, drops empty ranges, sorts, and unions ranges
// that overlap or touch.
std::vector<SampleRange> canonical_union(std::span<const SampleRange> ranges,
                                         std::int64_t analyzed_sample_count) {
  std::vector<SampleRange> clamped;
  clamped.reserve(ranges.size());
  for (const auto& range : ranges) {
    const SampleRange inside{.start = std::max<std::int64_t>(range.start, 0),
                             .end = std::min(range.end, analyzed_sample_count)};
    if (inside.end > inside.start) {
      clamped.push_back(inside);
    }
  }
  std::sort(clamped.begin(), clamped.end(), [](const SampleRange& left, const SampleRange& right) {
    return left.start != right.start ? left.start < right.start : left.end < right.end;
  });

  std::vector<SampleRange> merged;
  for (const auto& range : clamped) {
    if (!merged.empty() && range.start <= merged.back().end) {
      merged.back().end = std::max(merged.back().end, range.end);
    } else {
      merged.push_back(range);
    }
  }
  return merged;
}

// own minus others; both canonical.
std::vector<SampleRange> subtract(const std::vector<SampleRange>& own,
                                  const std::vector<SampleRange>& others) {
  std::vector<SampleRange> result;
  std::size_t other_index = 0;
  for (const auto& range : own) {
    std::int64_t cursor = range.start;
    while (other_index < others.size() && others[other_index].end <= cursor) {
      ++other_index;
    }
    for (auto index = other_index; index < others.size() && others[index].start < range.end;
         ++index) {
      if (others[index].start > cursor) {
        result.push_back(SampleRange{.start = cursor, .end = others[index].start});
      }
      cursor = std::max(cursor, others[index].end);
    }
    if (cursor < range.end) {
      result.push_back(SampleRange{.start = cursor, .end = range.end});
    }
  }
  return result;
}

// Canonical span order inside one window.
bool ranks_before(const SampleRange& left, const SampleRange& right) {
  if (left.length() != right.length()) {
    return left.length() > right.length();
  }
  if (left.start != right.start) {
    return left.start < right.start;
  }
  return left.end < right.end;
}

void insert_ranked(std::vector<SampleRange>& spans, const SampleRange& span) {
  spans.insert(std::upper_bound(spans.begin(), spans.end(), span, ranks_before), span);
}

}  // namespace

SpeakerVoiceSelection select_speaker_voice_samples(
    std::span<const SampleRange> speaker_ranges,
    std::span<const SampleRange> other_speaker_ranges,
    std::int64_t analyzed_sample_count,
    const SpeakerVoiceSelectionPolicy& policy) {
  SpeakerVoiceSelection selection;
  const auto own = subtract(canonical_union(speaker_ranges, analyzed_sample_count),
                            canonical_union(other_speaker_ranges, analyzed_sample_count));

  // Window index -> ranked spans; std::map keeps windows in start order.
  std::map<std::int64_t, std::vector<SampleRange>> windows;
  for (const auto& range : own) {
    std::int64_t start = range.start;
    while (start < range.end) {
      const std::int64_t window = start / policy.window_grid_samples;
      const std::int64_t window_end = (window + 1) * policy.window_grid_samples;
      const SampleRange piece{.start = start, .end = std::min(range.end, window_end)};
      if (piece.length() >= policy.min_span_samples) {
        insert_ranked(windows[window], piece);
        selection.eligible_sample_count += piece.length();
      }
      start = piece.end;
    }
  }

  std::int64_t budget = policy.max_file_samples;
  std::vector<SampleRange> selected;
  bool took_any = true;
  while (took_any && budget > 0) {
    took_any = false;
    for (auto& [window, spans] : windows) {
      if (spans.empty() || budget == 0) {
        continue;
      }
      const SampleRange span = spans.front();
      const std::int64_t take =
          std::min({span.length(), policy.max_samples_per_window_visit, budget});
      if (take < policy.min_span_samples) {
        continue;
      }
      selected.push_back(SampleRange{.start = span.start, .end = span.start + take});
      budget -= take;
      took_any = true;
      spans.erase(spans.begin());
      const SampleRange suffix{.start = span.start + take, .end = span.end};
      if (suffix.length() >= policy.min_span_samples) {
        insert_ranked(spans, suffix);
      }
    }
  }

  selection.selected_ranges = canonical_union(selected, analyzed_sample_count);
  for (const auto& range : selection.selected_ranges) {
    selection.selected_sample_count += range.length();
  }
  selection.meets_minimum =
      selection.selected_sample_count >= policy.min_selected_speech_samples;
  return selection;
}

}  // namespace svp::audio::voice_selection
