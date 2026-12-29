#include "svp/vision/shot_detection/blend_windows.hpp"

#include <algorithm>
#include <array>
#include <optional>
#include <tuple>

namespace svp::vision::shot_detection {
namespace {

// The window frames tested as mixes: a quarter, a half and three quarters of
// the way through.
constexpr std::size_t kWindowParts = 4;
constexpr std::array<std::size_t, 3> kTestedParts{1, 2, 3};
constexpr std::size_t kMiddlePart = 1;

}  // namespace

BlendWindows::BlendWindows(const ScanHistory& history, const SourceFrameCounts& counts)
    : history_(history), counts_(counts) {}

bool BlendWindows::blends(std::size_t start, std::size_t end) const {
  const std::size_t length = end - start;
  std::array<double, kTestedParts.size()> shares{};
  for (std::size_t part = 0; part < kTestedParts.size(); ++part) {
    const std::size_t middle = start + kTestedParts[part] * length / kWindowParts;
    const BlendFit fit = blend_fit(history_.kept(start), history_.kept(middle), history_.kept(end));
    if (fit.residual > kBlendMaxResidual) return false;
    shares[part] = fit.share;
  }
  return shares[kMiddlePart] >= kBlendMinMiddleShare &&
         shares[kMiddlePart] <= kBlendMaxMiddleShare &&
         std::is_sorted(shares.begin(), shares.end());
}

bool BlendWindows::stands_out(std::size_t start, std::size_t end, double change) const {
  const std::size_t length = end - start;
  std::optional<double> steadier;
  const auto measure = [&](std::size_t from, std::size_t to) {
    if (history_.dark(from) != history_.dark(to)) return;
    const double side = content_between(history_.kept(from), history_.kept(to));
    steadier = steadier ? std::min(*steadier, side) : side;
  };
  if (start >= length) measure(start - length, start);
  if (end + length < history_.size()) measure(end, end + length);
  return !steadier || change >= kAdaptiveRatio * *steadier;
}

void BlendWindows::test_window(std::size_t start, std::size_t end) {
  // A blend between black and a picture is a fade (dark_transitions.hpp).
  if (history_.dark(start) != history_.dark(end)) return;
  const double change = content_between(history_.kept(start), history_.kept(end));
  if (change < kBlendMinContent || !blends(start, end) || !stands_out(start, end, change)) return;
  windows_.push_back({.boundary = blend_boundary(history_, start, end),
                      .start = start,
                      .end = end,
                      .change = change});
}

void BlendWindows::frame_added() {
  // A window is tested once the window after it has been scanned too.
  const std::size_t newest = history_.size() - 1;
  for (const std::size_t length : counts_.blend_windows) {
    if (newest < 2 * length) continue;
    test_window(newest - 2 * length, newest - length);
  }
}

void BlendWindows::finish() {
  // Windows that end within one window of the source's end have no window
  // after them.
  const std::size_t size = history_.size();
  for (const std::size_t length : counts_.blend_windows) {
    for (std::size_t end = std::max(length, size > length ? size - length : 0); end < size; ++end) {
      test_window(end - length, end);
    }
  }
  std::sort(windows_.begin(), windows_.end(), [](const Window& left, const Window& right) {
    return std::tie(left.boundary, left.start, left.end) <
           std::tie(right.boundary, right.start, right.end);
  });
  std::vector<std::vector<Window>> groups;
  for (const Window& window : windows_) {
    if (!groups.empty() &&
        window.boundary - groups.back().back().boundary < counts_.min_shot) {
      groups.back().push_back(window);
    } else {
      groups.push_back({window});
    }
  }
  for (const std::vector<Window>& group : groups) {
    Transition transition{.first = group.front().start + 1,
                          .last = group.front().end - 1,
                          .boundary = group[group.size() / 2].boundary,
                          .out = CutType::cross_dissolve,
                          .in = CutType::cross_dissolve,
                          .change = 0.0};
    for (const Window& window : group) {
      transition.first = std::min(transition.first, window.start + 1);
      transition.last = std::max(transition.last, window.end - 1);
      transition.change = std::max(transition.change, window.change);
    }
    transitions_.push_back(transition);
  }
  windows_.clear();
}

}  // namespace svp::vision::shot_detection
