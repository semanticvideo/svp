// Owned by Wave 2 area B (scenes and shot coverage).
#include "shot_keyframe_embedding_validation.hpp"

#include "embedding_coverage_activation.hpp"

#include <map>
#include <string>

namespace svp::validation {
namespace {

using svp::package::EmbeddingCoverageCategory;
using svp::package::EmbeddingInputKind;

constexpr std::string_view kShotsEntry = "timeline/shots.jsonl";
constexpr std::string_view kFramesEntry = "timeline/frames.jsonl";

ExpectedEmbeddingSources shot_keyframe_sources(EmbeddingCoverageContext& context) {
  return every_source_record(context, kShotsEntry, EmbeddingInputKind::shot_keyframe);
}

// The shot keyframe is the shot's designated start frame, sampled at that
// frame's time (RC2 §16.2.2).
void check_row(const EmbeddingRowCheck& check) {
  const auto frame_ref = json_string_field(check.row.value, "source_frame_ref");
  const auto designated = json_string_field(check.source, "start_frame_id");
  const auto* frame =
      frame_ref.has_value() ? check.layers.layer(kFramesEntry, "id").find(*frame_ref) : nullptr;
  if (!designated.has_value() || frame_ref != designated || frame == nullptr ||
      json_integer_field(frame->value, "pts_us") != check.row.sample_time_us) {
    check.reference.unresolved("shot_keyframe row does not use its shot's designated frame and time");
  }
}

// One declared keyframe per shot (RC2 §16.2.3): a second shot_keyframe row
// for a shot, in any set, declares another keyframe.
void check_category(const EmbeddingCategoryCheck& check) {
  if (check.state == EmbeddingCategoryState::omitted_by_request ||
      !built_embedding_coverage_activation().active(EmbeddingCoverageCategory::shot_keyframe)) {
    return;
  }
  std::map<std::string, std::size_t> rows_per_shot;
  EmbeddingFindingAggregator findings;
  for (const auto& row : check.records.rows) {
    if (row.kind == EmbeddingInputKind::shot_keyframe && ++rows_per_shot[row.input_ref] == 2) {
      findings.add(kCodeEmbeddingRecordInvalid, record_report_path(kEmbeddingIndexEntry, row.line),
                   "shot has more than one shot_keyframe embedding", row.input_ref);
    }
  }
  findings.flush(check.report, check.registry);
}

}  // namespace

EmbeddingCategoryValidation shot_keyframe_embedding_validation() {
  return {.category = EmbeddingCoverageCategory::shot_keyframe,
          .enumerator = shot_keyframe_sources,
          .check_row = check_row,
          .check_category = check_category,
          .own_records_entry = {}};
}

}  // namespace svp::validation
