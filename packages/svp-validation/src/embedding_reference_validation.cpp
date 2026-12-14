#include "embedding_reference_validation.hpp"

#include "embedding_finding_aggregator.hpp"
#include "embedding_kind_rules.hpp"
#include "json_record_fields.hpp"

#include <map>
#include <string>
#include <utility>

namespace svp::validation {
namespace {

using svp::package::EmbeddingCoverageCategory;
using svp::package::EmbeddingInputKind;
using svp::package::embedding_coverage_category_of;

constexpr std::string_view kFramesEntry = "timeline/frames.jsonl";
constexpr std::string_view kSpatialRegionsEntry = "spatial/regions.jsonl";
constexpr std::string_view kTextRegionsEntry = "text/text_regions.jsonl";

class RowReference {
 public:
  RowReference(EmbeddingFindingAggregator& findings, const EmbeddingRowRecord& row)
      : findings_(findings),
        path_(record_report_path(kEmbeddingIndexEntry, row.line)),
        subject_(row.id.empty() ? "line " + std::to_string(row.line) : row.id) {}

  void unresolved(std::string cause) const {
    findings_.add(kCodeEmbeddingUnresolvedReference, path_, std::move(cause), subject_);
  }

 private:
  EmbeddingFindingAggregator& findings_;
  std::string path_;
  std::string subject_;
};

bool same_interval(const EmbeddingRowRecord& row, const nlohmann::json& source) {
  return row.start_us.has_value() && row.end_us.has_value() &&
         json_integer_field(source, "start_us") == row.start_us &&
         json_integer_field(source, "end_us") == row.end_us;
}

// The shot keyframe is the shot's designated start frame, sampled at that
// frame's time (RC2 §16.2.2).
void check_shot_keyframe(const EmbeddingRowRecord& row,
                         const nlohmann::json& shot,
                         EmbeddingSourceLayers& layers,
                         const RowReference& reference) {
  const auto frame_ref = json_string_field(row.value, "source_frame_ref");
  const auto designated = json_string_field(shot, "start_frame_id");
  const auto* frame =
      frame_ref.has_value() ? layers.layer(kFramesEntry, "id").find(*frame_ref) : nullptr;
  if (!designated.has_value() || frame_ref != designated || frame == nullptr ||
      json_integer_field(frame->value, "pts_us") != row.sample_time_us) {
    reference.unresolved("shot_keyframe row does not use its shot's designated frame and time");
  }
}

// The crop's frame and source evidence resolve to their layers. Which
// evidence wins, and its bounds, is the entity primary crop policy's check.
void check_entity_crop(const EmbeddingRowRecord& row,
                       EmbeddingSourceLayers& layers,
                       const RowReference& reference) {
  const auto frame_ref = json_string_field(row.value, "source_frame_ref");
  if (!frame_ref.has_value() || layers.layer(kFramesEntry, "id").find(*frame_ref) == nullptr) {
    reference.unresolved("entity_primary_crop source_frame_ref names no frame");
  }
  const auto evidence_kind = json_string_field(row.value, "source_evidence_kind");
  const auto evidence_ref = json_string_field(row.value, "source_evidence_ref");
  if (!evidence_ref.has_value()) {
    return;
  }
  if (evidence_kind == "spatial_region") {
    const auto* region = layers.layer(kSpatialRegionsEntry, "id").find(*evidence_ref);
    if (region == nullptr || json_string_field(region->value, "entity_id") != row.input_ref ||
        json_string_field(region->value, "frame_id") != frame_ref) {
      reference.unresolved(
          "entity_primary_crop spatial evidence names no region of the entity on its frame");
    }
  } else if (evidence_kind == "text_region") {
    if (layers.layer(kTextRegionsEntry, "text_region_id").find(*evidence_ref) == nullptr) {
      reference.unresolved("entity_primary_crop text evidence names no text region");
    }
  }
}

void check_row_to_source(const EmbeddingRowRecord& row,
                         EmbeddingSourceLayers& layers,
                         const RowReference& reference) {
  const auto& rule = embedding_kind_rule(*row.kind);
  const auto& layer = layers.layer(rule.source_entry, rule.source_id_field);
  const auto* source = layer.find(row.input_ref);
  if (source == nullptr) {
    reference.unresolved(*row.kind == EmbeddingInputKind::text_observation
                             ? "text_observation input_ref names no text region"
                             : "input_ref names no record of its input kind's layer");
    return;
  }

  switch (*row.kind) {
    case EmbeddingInputKind::transcript_chunk:
    case EmbeddingInputKind::scene_transcript_window:
    case EmbeddingInputKind::scene_visual:
      if (!same_interval(row, source->value)) {
        reference.unresolved("row interval differs from its source record's interval");
      }
      break;
    case EmbeddingInputKind::text_observation:
      if (!same_interval(row, source->value)) {
        reference.unresolved("text_observation row interval differs from its text region");
      }
      break;
    case EmbeddingInputKind::shot_keyframe:
      check_shot_keyframe(row, source->value, layers, reference);
      break;
    case EmbeddingInputKind::entity_primary_crop:
      check_entity_crop(row, layers, reference);
      break;
    case EmbeddingInputKind::speaker_voice:
    case EmbeddingInputKind::speaker_voice_observation:
      // The voice interval is the envelope of the selected samples, checked
      // by the speaker voice evidence validation (RC2 §16.2.8).
      break;
  }

  if (!rule.owner_ref_field.empty() &&
      json_string_field(source->value, rule.owner_ref_field) != row.id) {
    reference.unresolved("source record does not reference this row through its owning field");
  }
}

void check_owner_references(const EmbeddingRecordSet& records,
                            EmbeddingSourceLayers& layers,
                            const std::set<EmbeddingCoverageCategory>& omitted,
                            EmbeddingFindingAggregator& findings) {
  std::map<std::string, const EmbeddingRowRecord*, std::less<>> row_by_id;
  for (const auto& row : records.rows) {
    row_by_id.emplace(row.id, &row);
  }

  std::map<std::string, std::size_t> claims;
  for (const auto& rule : embedding_kind_rules()) {
    if (rule.owner_ref_field.empty() || omitted.contains(embedding_coverage_category_of(rule.kind))) {
      continue;
    }
    const auto& layer = layers.layer(rule.source_entry, rule.source_id_field);
    for (const auto& record : layer.records) {
      const auto ref = json_string_field(record.value, rule.owner_ref_field);
      if (!ref.has_value()) {
        continue;
      }
      const auto path = record_report_path(rule.source_entry, record.line);
      const auto owner = json_string_field(record.value, rule.source_id_field).value_or("");
      const auto add = [&](std::string cause) {
        findings.add(kCodeEmbeddingUnresolvedReference, path, std::move(cause),
                     owner.empty() ? *ref : owner);
      };
      if (++claims[*ref] == 2) {
        add("embedding row is claimed by more than one owning reference");
      }
      const auto found = row_by_id.find(*ref);
      if (found == row_by_id.end()) {
        if (records.rows_readable) {
          add("owning reference names no embedding row");
        }
        continue;
      }
      const auto& row = *found->second;
      if (row.kind != rule.kind) {
        add("owning reference names a row of another input kind");
      } else if (row.input_ref != owner) {
        add("owning reference names a row that embeds another source");
      }
    }
  }
}

}  // namespace

void add_embedding_reference_findings(ValidationReport& report,
                                      const ValidationCodeRegistry& registry,
                                      const EmbeddingRecordSet& records,
                                      EmbeddingSourceLayers& layers,
                                      const std::set<EmbeddingCoverageCategory>& omitted) {
  EmbeddingFindingAggregator findings;
  for (const auto& row : records.rows) {
    if (!row.kind.has_value() || omitted.contains(embedding_coverage_category_of(*row.kind))) {
      continue;
    }
    check_row_to_source(row, layers, RowReference{findings, row});
  }
  check_owner_references(records, layers, omitted, findings);
  findings.flush(report, registry);
}

}  // namespace svp::validation
