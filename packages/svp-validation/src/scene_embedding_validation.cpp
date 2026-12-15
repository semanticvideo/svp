// Owned by Wave 2 area B (scenes and shot coverage).
#include "scene_embedding_validation.hpp"

#include "embedding_coverage_activation.hpp"
#include "embedding_vector_reader.hpp"
#include "svp/package/embedding_vector_validity.hpp"
#include "svp/package/scene_transcript_window_policy.hpp"
#include "svp/vision/scene_visual_embedding.hpp"

#include <cmath>
#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace svp::validation {
namespace {

using svp::package::EmbeddingCoverageCategory;
using svp::package::EmbeddingInputKind;

constexpr std::string_view kScenesEntry = "timeline/scenes.jsonl";
constexpr std::string_view kShotsEntry = "timeline/shots.jsonl";
constexpr std::uint64_t kFloat32Bytes = 4;

ExpectedEmbeddingSources scene_visual_sources(EmbeddingCoverageContext& context) {
  return every_source_record(context, kScenesEntry, EmbeddingInputKind::scene_visual);
}

// One text embedding per scene whose transcript window has observed text
// (RC2 §16.2.6 item 1), by the builder's window policy.
ExpectedEmbeddingSources scene_text_sources(EmbeddingCoverageContext& context) {
  std::optional<std::string> cause;
  const auto words = completed_transcript_words(context, cause);
  if (!words.has_value()) {
    return unestablished_embedding_sources(*cause);
  }
  const auto* scenes = required_source_layer(context, kScenesEntry, "id", cause);
  if (scenes == nullptr) {
    return unestablished_embedding_sources(*cause);
  }
  std::vector<svp::package::SceneInterval> intervals;
  for (const auto& record : scenes->records) {
    const auto id = json_string_field(record.value, "id");
    const auto start = json_integer_field(record.value, "start_us");
    const auto end = json_integer_field(record.value, "end_us");
    if (id.has_value() && start.has_value() && end.has_value()) {
      intervals.push_back({.id = *id, .start_us = *start, .end_us = *end});
    }
  }
  std::vector<svp::package::SceneTranscriptWindow> windows;
  try {
    windows = svp::package::plan_scene_transcript_windows(
        svp::package::kTranscriptCompletedAsrStatus, *words, intervals);
  } catch (const svp::package::TranscriptChunkPolicyError& error) {
    return unestablished_embedding_sources(std::string{"the word stream is malformed: "} +
                                           error.what());
  }
  ExpectedEmbeddingSources expected;
  for (const auto& window : windows) {
    if (window.has_text) {
      expected.sources.push_back({EmbeddingInputKind::scene_transcript_window, window.scene_id});
    }
  }
  return expected;
}

void check_row(const EmbeddingRowCheck& check) {
  if (!same_embedding_interval(check.row, check.source)) {
    check.reference.unresolved("row interval differs from its scene's interval");
  }
}

bool enforced(const EmbeddingCategoryCheck& check, EmbeddingCoverageCategory category) {
  return check.state != EmbeddingCategoryState::omitted_by_request &&
         built_embedding_coverage_activation().active(category);
}

// The first row of `kind` per input_ref.
std::map<std::string, const EmbeddingRowRecord*> rows_by_ref(const EmbeddingRecordSet& records,
                                                             EmbeddingInputKind kind) {
  std::map<std::string, const EmbeddingRowRecord*> rows;
  for (const auto& row : records.rows) {
    if (row.kind == kind) {
      rows.emplace(row.input_ref, &row);
    }
  }
  return rows;
}

// The decoded vectors of `rows` whose vector passed record validation, by
// row. Rows whose block cannot be read again are left out.
std::map<const EmbeddingRowRecord*, std::vector<float>> decode_vectors(
    const std::filesystem::path& package_path, const std::set<const EmbeddingRowRecord*>& rows) {
  EmbeddingBlockEvidence evidence{.traversed = true};
  std::map<std::uint64_t, std::vector<const EmbeddingRowRecord*>> rows_by_offset;
  std::set<std::uint64_t> offsets;
  for (const auto* row : rows) {
    if (!row->block.has_value() || !row->vector_digest.has_value()) {
      continue;
    }
    evidence.blocks[row->block->offset] = {.header = *row->block, .valid = true};
    rows_by_offset[row->block->offset].push_back(row);
    offsets.insert(row->block->offset);
  }
  std::map<const EmbeddingRowRecord*, std::vector<float>> vectors;
  read_embedding_block_payloads(
      package_path, evidence, offsets,
      [&](std::uint64_t offset, std::span<const std::byte> payload) {
        for (const auto* row : rows_by_offset[offset]) {
          const std::uint64_t width = row->block->extent_1 * kFloat32Bytes;
          const auto slot = json_integer_field(row->value, "vector_index").value_or(0);
          const auto first = static_cast<std::uint64_t>(slot) * width;
          if (slot < 0 || first + width > payload.size()) {
            continue;
          }
          vectors[row] = decode_little_endian_float32(payload.subspan(first, width));
        }
      },
      [](std::uint64_t, const std::string&) {});
  return vectors;
}

double distance(std::span<const float> left, std::span<const float> right) {
  double squared = 0.0;
  for (std::size_t index = 0; index < left.size(); ++index) {
    const double difference = static_cast<double>(left[index]) - right[index];
    squared += difference * difference;
  }
  return std::sqrt(squared);
}

// A scene whose visual row is checked against its members' keyframe rows.
struct SceneAggregate {
  const EmbeddingRowRecord* scene_row = nullptr;
  std::vector<std::pair<std::string, const EmbeddingRowRecord*>> members;
};

void check_scene_visual(const EmbeddingCategoryCheck& check) {
  if (!enforced(check, EmbeddingCoverageCategory::scene_visual) || !check.records.rows_readable) {
    return;
  }
  const auto& scenes = check.layers.layer(kScenesEntry, "id");
  if (!scenes.readable()) {
    return;  // Coverage reports the unreadable scene layer.
  }
  const auto& shots = check.layers.layer(kShotsEntry, "id");
  const auto keyframes = rows_by_ref(check.records, EmbeddingInputKind::shot_keyframe);
  const auto visuals = rows_by_ref(check.records, EmbeddingInputKind::scene_visual);

  EmbeddingFindingAggregator findings;
  std::vector<SceneAggregate> aggregates;
  for (const auto& record : scenes.records) {
    const auto id = json_string_field(record.value, "id");
    if (!id.has_value()) {
      continue;
    }
    const auto path = record_report_path(kScenesEntry, record.line);
    const auto shot_ids = record.value.find("shot_ids");
    if (shot_ids == record.value.end() || !shot_ids->is_array() || shot_ids->empty()) {
      findings.add(kCodeEmbeddingRequiredCoverageMissing, path,
                   "scene_visual coverage is missing: the scene has no shot membership", *id);
      continue;
    }
    SceneAggregate aggregate;
    bool complete = true;
    for (const auto& shot : *shot_ids) {
      if (!shot.is_string() || shots.find(shot.get<std::string>()) == nullptr) {
        findings.add(kCodeEmbeddingRequiredCoverageMissing, path,
                     "scene_visual coverage is missing: a member of shot_ids names no shot", *id);
        complete = false;
        break;
      }
      const auto keyframe = keyframes.find(shot.get<std::string>());
      if (keyframe == keyframes.end()) {
        findings.add(kCodeEmbeddingRequiredCoverageMissing, path,
                     "scene_visual coverage is missing: a member shot has no shot_keyframe "
                     "embedding",
                     *id + " (" + shot.get<std::string>() + ")");
        complete = false;
        break;
      }
      aggregate.members.emplace_back(shot.get<std::string>(), keyframe->second);
    }
    const auto visual = visuals.find(*id);
    if (complete && visual != visuals.end()) {
      aggregate.scene_row = visual->second;
      aggregates.push_back(std::move(aggregate));
    }
  }

  std::set<const EmbeddingRowRecord*> needed;
  for (const auto& aggregate : aggregates) {
    needed.insert(aggregate.scene_row);
    for (const auto& member : aggregate.members) {
      needed.insert(member.second);
    }
  }
  const auto vectors = decode_vectors(check.layers.package_path(), needed);
  for (const auto& aggregate : aggregates) {
    const auto stored = vectors.find(aggregate.scene_row);
    if (stored == vectors.end()) {
      continue;  // Record validation reports the unreadable or invalid vector.
    }
    std::vector<svp::vision::SceneMemberKeyframe> members;
    bool decoded = true;
    for (const auto& [shot_id, row] : aggregate.members) {
      const auto vector = vectors.find(row);
      if (vector == vectors.end() || !row->sample_time_us.has_value()) {
        decoded = false;
        break;
      }
      members.push_back(
          {.shot_id = shot_id, .sample_time_us = *row->sample_time_us, .vector = vector->second});
    }
    if (!decoded) {
      continue;  // The member keyframe row has its own finding.
    }
    const auto expected = svp::vision::aggregate_scene_visual(std::move(members));
    const auto dimension = static_cast<std::uint32_t>(stored->second.size());
    if (!expected.has_value() || expected->size() != stored->second.size() ||
        distance(*expected, stored->second) > scene_visual_aggregate_tolerance(dimension)) {
      findings.add(kCodeEmbeddingRecordInvalid,
                   record_report_path(kEmbeddingIndexEntry, aggregate.scene_row->line),
                   "scene_visual vector is not the aggregate of its member shot keyframe vectors",
                   aggregate.scene_row->id);
    }
  }
  findings.flush(check.report, check.registry);
}

}  // namespace

double scene_visual_aggregate_tolerance(std::uint32_t dimension) noexcept {
  return svp::package::embedding_unit_norm_tolerance(dimension);
}

EmbeddingCategoryValidation scene_text_embedding_validation() {
  return {.category = EmbeddingCoverageCategory::scene_text,
          .enumerator = scene_text_sources,
          .check_row = check_row,
          .check_category = nullptr,
          .own_records_entry = {}};
}

EmbeddingCategoryValidation scene_visual_embedding_validation() {
  return {.category = EmbeddingCoverageCategory::scene_visual,
          .enumerator = scene_visual_sources,
          .check_row = check_row,
          .check_category = check_scene_visual,
          .own_records_entry = {}};
}

}  // namespace svp::validation
