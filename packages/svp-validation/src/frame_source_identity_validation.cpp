#include "frame_source_identity_validation.hpp"

#include "embedding_finding_aggregator.hpp"
#include "json_record_fields.hpp"
#include "svp/media/rational.hpp"
#include "svp/package/entity_primary_crop_policy.hpp"
#include "svp/package/frame_source_identity.hpp"
#include "svp/validation/code_registry.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace svp::validation {
namespace {

using svp::package::kFramesEntry;

constexpr __int128 kMicrosecondsPerSecond = 1'000'000;
// Two times that are each rounded to a microsecond may differ from their
// exact distance by less than this.
constexpr __int128 kPairRoundingUs = 1;

// A stream timebase has 32-bit terms, which also keeps the arithmetic below
// far from its limits.
constexpr std::int64_t kLargestTimebaseTerm = std::numeric_limits<std::int32_t>::max();

struct SourceFrame {
  std::int64_t pts = 0;
  std::int64_t pts_us = 0;
  std::string timebase;
  // The frame record that lists it.
  const JsonLineRecord* record = nullptr;
};

bool has_exactly(const nlohmann::json& value, std::initializer_list<std::string_view> fields) {
  return value.is_object() && value.size() == fields.size() &&
         std::all_of(fields.begin(), fields.end(),
                     [&value](std::string_view field) { return json_has_field(value, field); });
}

bool valid_stages(const nlohmann::json& value) {
  if (!value.is_array() || value.empty()) return false;
  const std::string* previous = nullptr;
  for (const nlohmann::json& stage : value) {
    if (!stage.is_string()) return false;
    const auto& name = stage.get_ref<const std::string&>();
    const auto& known = svp::package::kFrameSamplingStages;
    if (std::find(known.begin(), known.end(), name) == known.end()) return false;
    if (previous != nullptr && *previous >= name) return false;
    previous = &name;
  }
  return true;
}

std::optional<SourceFrame> read_source_frame(const nlohmann::json& value) {
  if (!has_exactly(value, {"pts", "timebase", "pts_us", "sampled_by"}) ||
      !valid_stages(value.at("sampled_by"))) {
    return std::nullopt;
  }
  const auto pts = json_integer_field(value, "pts");
  const auto pts_us = json_integer_field(value, "pts_us");
  const auto timebase = json_string_field(value, "timebase");
  if (!pts || !pts_us || *pts_us < 0 || !timebase) return std::nullopt;
  const auto parsed = svp::media::parse_rational(*timebase);
  if (!parsed || parsed->numerator <= 0 || parsed->denominator <= 0 ||
      parsed->numerator > kLargestTimebaseTerm || parsed->denominator > kLargestTimebaseTerm ||
      svp::media::format_rational(*parsed) != *timebase) {
    return std::nullopt;
  }
  return SourceFrame{.pts = *pts, .pts_us = *pts_us, .timebase = *timebase};
}

// Both times are counted from one presentation start, so their distance in
// microseconds is their distance in ticks (RC2 §7 rules 8-11).
bool same_clock(const SourceFrame& left, const SourceFrame& right) {
  if (left.timebase != right.timebase) return false;
  const auto timebase = *svp::media::parse_rational(left.timebase);
  const __int128 ticks = static_cast<__int128>(right.pts) - left.pts;
  const __int128 span_us = static_cast<__int128>(right.pts_us) - left.pts_us;
  const __int128 error = ticks * timebase.numerator * kMicrosecondsPerSecond -
                         span_us * timebase.denominator;
  const __int128 limit = kPairRoundingUs * timebase.denominator;
  return error <= limit && error >= -limit;
}

// The frame whose presentation start, as its own two times imply it, is the
// median of the package. No start is stated to compare with, and this one is
// right as long as most are, whichever record is damaged.
const SourceFrame& reference_frame(const std::vector<SourceFrame>& frames) {
  std::vector<std::pair<__int128, std::size_t>> starts;
  for (std::size_t index = 0; index < frames.size(); ++index) {
    const auto timebase = *svp::media::parse_rational(frames[index].timebase);
    starts.emplace_back(static_cast<__int128>(frames[index].pts) * timebase.numerator *
                                kMicrosecondsPerSecond / timebase.denominator -
                            frames[index].pts_us,
                        index);
  }
  const auto middle = starts.begin() + static_cast<std::ptrdiff_t>(starts.size() / 2);
  std::nth_element(starts.begin(), middle, starts.end());
  return frames[middle->second];
}

class FrameSourceIdentityCheck {
 public:
  explicit FrameSourceIdentityCheck(EmbeddingFindingAggregator& findings) : findings_(findings) {}

  void run(const SourceLayer& frames) {
    const auto field = svp::package::kFrameSourceIdentityField;
    const auto stated = [field](const JsonLineRecord& record) {
      return json_has_field(record.value, field);
    };
    // A package whose builder states no source frames makes no claim to check.
    if (std::none_of(frames.records.begin(), frames.records.end(), stated)) return;
    for (const JsonLineRecord& record : frames.records) {
      if (stated(record)) {
        check(record, record.value.at(std::string{field}));
      } else {
        finding(record, "a frame record has no source_identity although others have one");
      }
    }
    if (frames_.empty()) return;
    const SourceFrame& reference = reference_frame(frames_);
    for (const SourceFrame& frame : frames_) {
      if (!same_clock(reference, frame)) {
        finding(*frame.record,
                "a source frame's pts_us does not follow from its pts and timebase as the other "
                "records' do");
      }
    }
  }

 private:
  void finding(const JsonLineRecord& record, std::string cause) {
    findings_.add(kCodeFrameSourceIdentity, record_report_path(kFramesEntry, record.line),
                  std::move(cause), json_string_field(record.value, "id").value_or(""));
  }

  void check(const JsonLineRecord& record, const nlohmann::json& identity) {
    if (!has_exactly(identity, {"version", "pts_us_basis", "source_frames"}) ||
        json_string_field(identity, "version") != svp::package::kFrameSourceIdentityVersion ||
        json_string_field(identity, "pts_us_basis") != svp::package::kFramePtsBasisRequested ||
        !identity.at("source_frames").is_array()) {
      finding(record, "source_identity is not of the form its version defines");
      return;
    }
    std::optional<std::int64_t> previous_pts;
    for (const nlohmann::json& value : identity.at("source_frames")) {
      auto frame = read_source_frame(value);
      if (!frame) {
        finding(record, "source_identity lists an invalid source frame");
        continue;
      }
      if (previous_pts && frame->pts <= *previous_pts) {
        finding(record, "source_identity lists source frames out of pts order");
      }
      previous_pts = frame->pts;
      frame->record = &record;
      frames_.push_back(std::move(*frame));
    }
  }

  EmbeddingFindingAggregator& findings_;
  std::vector<SourceFrame> frames_;
};

}  // namespace

void add_frame_source_identity_findings(ValidationReport& report,
                                        const ValidationCodeRegistry& registry,
                                        EmbeddingSourceLayers& layers) {
  EmbeddingFindingAggregator findings;
  FrameSourceIdentityCheck(findings).run(layers.layer(kFramesEntry, "id"));
  findings.flush(report, registry);
}

}  // namespace svp::validation
