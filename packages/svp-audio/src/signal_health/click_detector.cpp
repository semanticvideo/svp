#include "click_detector.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace svp::audio::signal_health {

ClickDetector::ClickDetector(const ClickDetectorSettings& settings)
    : settings_(settings) {
  if (settings_.guard_samples < 0 || settings_.background_samples < 1) {
    throw std::invalid_argument(
        "click detector needs a non-negative guard and a background span");
  }
  // Holds every e value from the far edge of the left background to the far
  // edge of the right background of the candidate being decided.
  ring_.assign(static_cast<std::size_t>(
                   2 * (settings_.guard_samples + settings_.background_samples) + 2),
               0.0);
}

double ClickDetector::e_at(std::int64_t index) const {
  return ring_[static_cast<std::size_t>(index) % ring_.size()];
}

std::optional<std::int64_t> ClickDetector::push(float sample) {
  const double x = static_cast<double>(sample);
  const std::int64_t index = samples_seen_;
  samples_seen_ += 1;
  if (index >= kFirstDifferenceIndex) {
    const double e = x - 2.0 * previous_ + before_previous_;
    ring_[static_cast<std::size_t>(index) % ring_.size()] = e;
    newest_ = index;
    const std::int64_t right_first = candidate_ + settings_.guard_samples + 1;
    const std::int64_t right_last =
        candidate_ + settings_.guard_samples + settings_.background_samples;
    if (index >= right_first && index <= right_last) {
      right_sum_ += e * e;
      right_count_ += 1;
    }
  }
  before_previous_ = previous_;
  previous_ = x;

  if (newest_ >= 0 &&
      newest_ >= candidate_ + settings_.guard_samples + settings_.background_samples) {
    return decide_and_advance();
  }
  return std::nullopt;
}

std::vector<std::int64_t> ClickDetector::finish() {
  std::vector<std::int64_t> clicks;
  while (newest_ >= 0 && candidate_ <= newest_) {
    if (const auto click = decide_and_advance()) {
      clicks.push_back(*click);
    }
  }
  return clicks;
}

std::optional<std::int64_t> ClickDetector::decide_and_advance() {
  const std::int64_t c = candidate_;
  const std::int64_t guard = settings_.guard_samples;
  const std::int64_t span = settings_.background_samples;

  std::optional<std::int64_t> click;
  const double e = e_at(c);
  const std::int64_t background_count = left_count_ + right_count_;
  if (background_count > 0 && std::fabs(e) >= settings_.minimum_level_linear) {
    // Running sums can drift a hair below zero after loud samples leave.
    const double background_power =
        std::max(0.0, left_sum_ + right_sum_) /
        static_cast<double>(background_count);
    if (e * e > settings_.threshold_power_ratio * background_power) {
      if (!last_detection_.has_value() || c - *last_detection_ > guard) {
        click = c;
      }
      last_detection_ = c;
    }
  }

  // Slide both backgrounds one sample to the right.
  const std::int64_t left_enter = c - guard;
  if (left_enter >= kFirstDifferenceIndex) {
    const double value = e_at(left_enter);
    left_sum_ += value * value;
    left_count_ += 1;
  }
  const std::int64_t left_leave = c - guard - span;
  if (left_leave >= kFirstDifferenceIndex) {
    const double value = e_at(left_leave);
    left_sum_ -= value * value;
    left_count_ -= 1;
  }
  const std::int64_t right_leave = c + guard + 1;
  if (right_leave <= newest_) {
    const double value = e_at(right_leave);
    right_sum_ -= value * value;
    right_count_ -= 1;
  }
  const std::int64_t right_enter = c + guard + span + 1;
  if (right_enter <= newest_) {
    const double value = e_at(right_enter);
    right_sum_ += value * value;
    right_count_ += 1;
  }
  candidate_ = c + 1;
  return click;
}

}  // namespace svp::audio::signal_health
