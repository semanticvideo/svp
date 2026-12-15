// Owned by Wave 2 area B (scenes and shot coverage).
#include "embedding_categories/scene_embedding_producer.hpp"

#include "embedding_required_sources.hpp"
#include "engine/stage_task_environment.hpp"

#include "svp/package/embedding_block_writer.hpp"
#include "svp/package/scene_embedding_provenance.hpp"
#include "svp/package/scene_embedding_references.hpp"
#include "svp/package/scene_transcript_window_policy.hpp"
#include "svp/package/transcript_chunk_records.hpp"
#include "svp/package/vision_lane_stages.hpp"
#include "svp/vision/scene_text_input.hpp"
#include "svp/vision/scene_visual_embedding.hpp"

#include <algorithm>
#include <array>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <utility>

namespace svp::builder {
namespace {

using svp::package::EmbeddingCoverageCategory;

constexpr std::array kCategories{EmbeddingCoverageCategory::scene_text,
                                 EmbeddingCoverageCategory::scene_visual};
constexpr std::array<std::string_view, 1> kOwnerEntries{svp::package::kSceneRecordsEntry};

std::vector<nlohmann::json> read_records(const std::filesystem::path& staging_dir,
                                         std::string_view relative_path) {
  std::vector<nlohmann::json> records;
  std::ifstream input(staging_dir / relative_path);
  std::string line;
  std::size_t line_number = 0;
  while (std::getline(input, line)) {
    ++line_number;
    if (line.empty()) {
      continue;
    }
    nlohmann::json record = nlohmann::json::parse(line, nullptr, false);
    if (!record.is_object()) {
      throw EmbeddingSourceRecordError(std::string(relative_path) + " line " +
                                       std::to_string(line_number) + " is not a record");
    }
    records.push_back(std::move(record));
  }
  return records;
}

// The scenes of timeline/scenes.jsonl in file order; a missing file has none.
std::vector<svp::vision::SceneVisualSource> read_scenes(const std::filesystem::path& staging_dir) {
  std::vector<svp::vision::SceneVisualSource> scenes;
  const std::vector<nlohmann::json> records =
      read_records(staging_dir, svp::package::kSceneRecordsEntry);
  for (std::size_t order = 0; order < records.size(); ++order) {
    const nlohmann::json& record = records[order];
    const std::string id = embedding_source_string_field(record, "id");
    const auto start = record.find("start_us");
    const auto end = record.find("end_us");
    if (id.empty() || start == record.end() || !start->is_number_integer() ||
        end == record.end() || !end->is_number_integer()) {
      throw EmbeddingSourceRecordError(std::string(svp::package::kSceneRecordsEntry) +
                                       " record " + std::to_string(order + 1) +
                                       " has no id or integer interval");
    }
    svp::vision::SceneVisualSource scene{.scene_id = id,
                                         .source_order = order,
                                         .start_us = start->get<std::int64_t>(),
                                         .end_us = end->get<std::int64_t>()};
    if (const auto shots = record.find("shot_ids"); shots != record.end() && shots->is_array()) {
      for (const nlohmann::json& shot : *shots) {
        if (!shot.is_string()) {
          throw EmbeddingSourceRecordError("scene " + id + " has a shot_ids entry that is not an ID");
        }
        scene.shot_ids.push_back(shot.get<std::string>());
      }
    }
    scenes.push_back(std::move(scene));
  }
  return scenes;
}

struct SceneWindows {
  std::vector<svp::package::TranscriptChunkWord> words;
  std::vector<svp::package::SceneTranscriptWindow> windows;
};

// Every scene's transcript window. A blocked transcript stages no words
// (plan_staged_transcript_chunks), so none of its windows has text. Throws
// TranscriptChunkPolicyError for a malformed word stream and
// std::runtime_error when the transcript cannot be read.
SceneWindows plan_windows(const std::filesystem::path& staging_dir,
                          const std::vector<svp::vision::SceneVisualSource>& scenes) {
  std::vector<svp::package::SceneInterval> intervals;
  intervals.reserve(scenes.size());
  for (const svp::vision::SceneVisualSource& scene : scenes) {
    intervals.push_back({.id = scene.scene_id, .start_us = scene.start_us, .end_us = scene.end_us});
  }
  SceneWindows result;
  result.words = svp::package::plan_staged_transcript_chunks(staging_dir).words;
  result.windows = svp::package::plan_scene_transcript_windows(
      svp::package::kTranscriptCompletedAsrStatus, result.words, intervals);
  return result;
}

std::vector<std::string> required_sources(EmbeddingCoverageCategory category,
                                          const std::filesystem::path& staging_dir) {
  const std::vector<svp::vision::SceneVisualSource> scenes = read_scenes(staging_dir);
  std::vector<std::string> ids;
  if (category == EmbeddingCoverageCategory::scene_visual) {
    for (const svp::vision::SceneVisualSource& scene : scenes) {
      ids.push_back(scene.scene_id);
    }
    return ids;
  }
  if (category == EmbeddingCoverageCategory::scene_text) {
    for (const svp::package::SceneTranscriptWindow& window :
         plan_windows(staging_dir, scenes).windows) {
      if (window.has_text) {
        ids.push_back(window.scene_id);
      }
    }
    return ids;
  }
  throw std::logic_error("the scene unit does not cover this embedding category");
}

svp::vision::SearchDocumentEmbeddingRequest text_request(const EmbeddingJoinInputs& inputs) {
  svp::vision::SearchDocumentEmbeddingRequest request;
  request.model_cache_root = inputs.settings.model_cache_dir;
  request.threads = inputs.context.thread_plan.text_embedding;
  if (inputs.environment != nullptr && inputs.environment->vision_dispatch != nullptr) {
    request.dispatcher = inputs.environment->vision_dispatch->text_embeddings;
  }
  return request;
}

void add_blocker(std::string& blocker, const std::string& reason) {
  if (reason.empty()) {
    return;
  }
  blocker += blocker.empty() ? reason : "; " + reason;
}

svp::vision::EmbeddingGenerationResult produce(const EmbeddingJoinInputs& inputs) {
  const std::filesystem::path& staging_dir = inputs.context.staging_dir;
  const std::vector<svp::vision::SceneVisualSource> scenes = read_scenes(staging_dir);
  svp::vision::EmbeddingGenerationResult result;

  // scene_transcript_window rows come before scene_visual rows (RC2 §16.2.3
  // order); the block writer orders rows by kind either way.
  const SceneWindows planned = plan_windows(staging_dir, scenes);
  std::vector<svp::vision::SceneTranscriptWindowInput> windows;
  for (std::size_t index = 0; index < planned.windows.size(); ++index) {
    const svp::package::SceneTranscriptWindow& window = planned.windows[index];
    if (!window.has_text) {
      continue;
    }
    windows.push_back({.scene_id = scenes[index].scene_id,
                       .source_order = scenes[index].source_order,
                       .start_us = scenes[index].start_us,
                       .end_us = scenes[index].end_us,
                       .text = svp::package::render_scene_transcript_window(planned.words, window)});
  }
  svp::vision::SceneTextEmbeddings text =
      svp::vision::embed_scene_transcript_windows(text_request(inputs), windows);
  add_blocker(result.blocker, text.blocker);
  if (text.set.has_value()) {
    result.sets.push_back(std::move(*text.set));
  }
  result.embeddings = std::move(text.embeddings);

  svp::vision::SceneVisualEmbeddings visual =
      svp::vision::embed_scene_visuals(scenes, inputs.vision_lane.embeddings);
  add_blocker(result.blocker, visual.blocker);
  for (const svp::vision::ProducedEmbeddingSet& set : inputs.vision_lane.sets) {
    const bool used = std::any_of(
        visual.embeddings.begin(), visual.embeddings.end(),
        [&set](const svp::vision::ProducedEmbedding& row) { return row.set_id == set.id; });
    if (used) {
      result.sets.push_back(set);
    }
  }
  result.embeddings.insert(result.embeddings.end(),
                           std::make_move_iterator(visual.embeddings.begin()),
                           std::make_move_iterator(visual.embeddings.end()));
  return result;
}

// A blocked transcript cannot establish that a window is empty.
bool transcript_completed(const std::filesystem::path& staging_dir) {
  std::ifstream input(staging_dir / svp::package::kTranscriptMetadataPath);
  const nlohmann::json transcript = nlohmann::json::parse(input, nullptr, false);
  return transcript.is_object() && embedding_source_string_field(transcript, "asr_status") ==
                                       svp::package::kTranscriptCompletedAsrStatus;
}

// Its inputs are the records it read and, when it aggregated any scene, the
// embedding files that hold the shot_keyframe vectors it combined. A blocked
// transcript's words are not read.
EmbeddingUnitProcessor processor(const EmbeddingJoinInputs& inputs,
                                 const svp::vision::EmbeddingGenerationResult& produced) {
  const std::filesystem::path& staging_dir = inputs.context.staging_dir;
  EmbeddingUnitProcessor record{
      .id = std::string(svp::package::kSceneEmbeddingProcessorId),
      .name = "SVP scene embedding",
      .version = "svp-scene-embedding-v1",
      .input_refs = {std::string(svp::package::kSceneRecordsEntry),
                     std::string(svp::package::kTranscriptMetadataPath)},
      .runtime = "onnxruntime",
      .execution_provider = text_request(inputs).execution_provider,
      .parameters = {{"transcript_window", "owning_word_start_in_half_open_scene_interval"},
                     {"visual_aggregation", "equal_weight_shot_keyframe_sum_l2_normalized"}}};
  if (transcript_completed(staging_dir)) {
    record.input_refs.emplace_back(svp::package::kTranscriptWordsPath);
    record.fields[std::string(svp::package::kEmptyTranscriptWindowSceneIdsField)] =
        svp::package::empty_transcript_window_scene_ids(
            plan_windows(staging_dir, read_scenes(staging_dir)).windows);
  }
  const bool aggregated = std::any_of(
      produced.embeddings.begin(), produced.embeddings.end(),
      [](const svp::vision::ProducedEmbedding& row) {
        return row.input_kind == svp::vision::kSceneVisualInputKind;
      });
  if (aggregated) {
    record.input_refs.emplace_back(svp::package::kEmbeddingIndexPath);
    record.input_refs.emplace_back(svp::package::kEmbeddingBlocksPath);
  }
  return record;
}

}  // namespace

EmbeddingCategoryProducer scene_embedding_producer() {
  return {.categories = kCategories,
          .required_sources = required_sources,
          .produce = produce,
          .apply_references = svp::package::apply_scene_embedding_references,
          .owner_entries = kOwnerEntries,
          .processor = processor};
}

}  // namespace svp::builder
