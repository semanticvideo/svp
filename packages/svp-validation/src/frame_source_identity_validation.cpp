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
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace svp::validation {
namespace {

using svp::package::kFramesEntry;

constexpr __int128 kMicrosecondsPerSecond = 1'000'000;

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
  // Reducing a fraction turns its signs, which the smallest integer cannot.
  if (timebase->find('-') != std::string::npos) return std::nullopt;
  const auto parsed = svp::media::parse_rational(*timebase);
  if (!parsed || parsed->numerator <= 0 || parsed->denominator <= 0 ||
      parsed->numerator > kLargestTimebaseTerm || parsed->denominator > kLargestTimebaseTerm ||
      svp::media::format_rational(*parsed) != *timebase) {
    return std::nullopt;
  }
  return SourceFrame{.pts = *pts, .pts_us = *pts_us, .timebase = *timebase};
}

// The presentation starts that give a source frame its pts_us, from `first` to
// `last`, in halves of 1 / timebase.denominator microseconds.
struct StartRange {
  __int128 first = 0;
  __int128 last = 0;

  [[nodiscard]] bool holds(__int128 start) const { return first <= start && start <= last; }
};

// Rounding moves a time by half a microsecond at most, and by exactly half
// only to an even one (RC2 §7 rule 11).
StartRange start_range(const SourceFrame& frame) {
  const auto timebase = *svp::media::parse_rational(frame.timebase);
  const __int128 start = 2 * (static_cast<__int128>(frame.pts) * timebase.numerator *
                                  kMicrosecondsPerSecond -
                              static_cast<__int128>(frame.pts_us) * timebase.denominator);
  const __int128 rounding = timebase.denominator - (frame.pts_us % 2 == 0 ? 0 : 1);
  return {.first = start - rounding, .last = start + rounding};
}

// The start that is right for most of `ranges`. The package states none to
// compare with, and this one holds whichever record is damaged.
__int128 common_start(const std::vector<StartRange>& ranges) {
  std::vector<__int128> firsts;
  std::vector<__int128> lasts;
  for (const StartRange& range : ranges) {
    firsts.push_back(range.first);
    lasts.push_back(range.last);
  }
  std::sort(firsts.begin(), firsts.end());
  std::sort(lasts.begin(), lasts.end());
  __int128 best = firsts.front();
  std::size_t most = 0;
  std::size_t ended = 0;
  for (std::size_t begun = 0; begun < firsts.size(); ++begun) {
    while (lasts[ended] < firsts[begun]) ++ended;
    if (begun + 1 - ended > most) {
      most = begun + 1 - ended;
      best = firsts[begun];
    }
  }
  return best;
}

// The timebase most of one stream's frames state.
std::string common_timebase(const std::vector<SourceFrame>& frames) {
  std::map<std::string_view, std::size_t> counts;
  for (const SourceFrame& frame : frames) ++counts[frame.timebase];
  return std::string{std::max_element(counts.begin(), counts.end(),
                                      [](const auto& left, const auto& right) {
                                        return left.second < right.second;
                                      })
                         ->first};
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
    for (const auto& [stream, source_frames] : frames_) check_clock(source_frames);
  }

 private:
  void finding(const JsonLineRecord& record, std::string cause) {
    findings_.add(kCodeFrameSourceIdentity, record_report_path(kFramesEntry, record.line),
                  std::move(cause), json_string_field(record.value, "id").value_or(""));
  }

  // All frames of one stream count their time from one presentation start, in
  // one timebase.
  void check_clock(const std::vector<SourceFrame>& frames) {
    const std::string timebase = common_timebase(frames);
    std::vector<StartRange> ranges;
    for (const SourceFrame& frame : frames) {
      if (frame.timebase == timebase) ranges.push_back(start_range(frame));
    }
    const __int128 start = common_start(ranges);
    for (const SourceFrame& frame : frames) {
      if (frame.timebase != timebase || !start_range(frame).holds(start)) {
        finding(*frame.record,
                "a source frame's pts_us does not follow from its pts and timebase as the other "
                "records' do");
      }
    }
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
      frames_[json_string_field(record.value, "source_stream_id").value_or("")].push_back(
          std::move(*frame));
    }
  }

  EmbeddingFindingAggregator& findings_;
  // By the source stream their records name.
  std::map<std::string, std::vector<SourceFrame>> frames_;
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
