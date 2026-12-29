#pragma once

// Plans a build as whole-stage tasks (RC2 §5.16, §20.1-§20.2): one task per
// stage of today's pipeline, with dependencies that reproduce today's stage
// order and lane concurrency exactly.
//
// Package build, lanes overlapping (the default):
//
//   inventory ─ color ─┬─ audio.extract ─ transcript ───────────────┬─ entities
//                      ├─ frames ─┬─ depth ──────────┬─ tracking ───┤
//                      │          └─ ocr ─ embedding.text ┘         │
//                      └─ frame_scan ─ timeline ────────────────────┘
//      (timeline also comes before embedding.text and tracking)
//      ─ embeddings ─ relationships ─ index ─ validation ─ package.write
//      [─ binding ─ svpi.write]                         (interlace create)
//
// embedding.text only infers vectors: it writes no staging files and hands
// them on as a task state. The package embedding join (`embeddings`), after
// both lanes have joined, creates the transcript chunk, scene and entity
// crop vectors from the finished records (a --distributed build shares that
// work with its workers), checks every vector against the
// required sources, commits embeddings/ and writes transcript/chunks.jsonl
// and provenance/embedding_coverage.json. It feeds nothing back into either
// lane. Relationships then read the committed embeddings and number their
// embedding_source_is support edges after every base relationship.
//
// frame_scan decodes every frame once, small, and runs beside both lanes: it
// writes the picture health spans (RC2 §10.8) and finds the shot boundaries
// (RC2 §5.4). It follows color so that a video nothing can decode fails at
// color, as before, whichever task the scheduler starts first. timeline then
// decodes the first and last frame of every shot and writes the frames, shots,
// scenes and color observations. embedding.text embeds every shot's keyframe
// and tracking reads the shots, so both follow timeline. frame_scan and
// timeline are tasks on the coordinator whatever the build's workers, so
// their output does not depend on how many machines run the build.
//
// The audio and vision lanes overlap only when the concurrency policy allows
// two heavy lanes; otherwise the vision lane waits for the audio lane, as
// before, and frame_scan and timeline run before the audio lane. `--serial`
// turns the whole build into one chain in today's serial order (vision lane,
// then audio lane). Within the vision lane depth runs beside OCR unless the build is
// serial, as before.
//
// Staging scopes (staging_scope.hpp) of tasks that may run at the same time
// never overlap; plan_stage_tasks checks this for every pair. No lane task
// writes provenance/processors.jsonl: each writes its processor records to
// its own fragment or task state, and entities, which follows every lane,
// composes the file (processor_provenance.hpp). So the lanes need no
// ordering between them for provenance.

#include "engine/staging_scope.hpp"

#include "svp/builder/build_pipeline.hpp"
#include "svp/exec/task_graph.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace svp::builder::engine {

enum class StageTaskKind {
  inventory,
  color,
  frame_scan,
  timeline,
  vision_plan,
  foundation_ocr,
  audio_extract,
  audio_transcribe,
  canonical_frames,
  depth,
  ocr,
  text_embeddings,
  tracking,
  entities,
  // The package embedding join (package_embedding_stage.hpp).
  embeddings,
  relationships,
  index,
  validation,
  package_write,
  media_binding,
  svpi_write,
};

// Task type version of a whole-stage task. The build inputs digest covers the
// builder version; this changes when a stage yields other output within one
// builder version, so a resumed build does not reuse the old one
// (audio_transcribe 2: word-timing change, asr.chunk_batch version 2;
// 3: no diarization without a working voice extractor, where it used to give
// one speaker, and another speaker note; 4: the language, speakers and speech
// regions of a transcript without words; the stages that decode frames and the
// one that writes the frame records 2: frames carry their source frames;
// audio_extract 2: a single stream's analysis audio keeps its start offset;
// color 3: it hands its frames to timeline instead of writing the timeline;
// tracking and entities 3: shots come from shot detection, and the frame
// records include every shot's first and last frame).
[[nodiscard]] constexpr std::uint64_t stage_task_type_version(StageTaskKind kind) {
  switch (kind) {
    case StageTaskKind::audio_transcribe:
      return 4;
    case StageTaskKind::color:
    case StageTaskKind::tracking:
    case StageTaskKind::entities:
      return 3;
    case StageTaskKind::vision_plan:
    case StageTaskKind::foundation_ocr:
    case StageTaskKind::canonical_frames:
    case StageTaskKind::ocr:
    case StageTaskKind::audio_extract:
      return 2;
    default:
      return 1;
  }
}

// RC2 §20.2-style task ID ("task.depth.vstream_000.canonical") and lowercase
// task type ("depth.canonical_frames").
[[nodiscard]] std::string_view stage_task_id(StageTaskKind kind) noexcept;
[[nodiscard]] std::string_view stage_task_type(StageTaskKind kind) noexcept;

struct PlannedStageTask {
  StageTaskKind kind = StageTaskKind::inventory;
  std::vector<StageTaskKind> depends_on;
  StagingScope scope;
};

struct StageTaskPlanInputs {
  BuildStageExecutionPlan stage_plan;
  bool serial_pipeline = false;
  // From the builder concurrency policy: more than one lets the audio and
  // vision lanes overlap.
  std::size_t single_video_heavy_lanes = 1;
  // The audio plan has more than one microphone analysis stream.
  bool microphone_stream_mode = false;
  // interlace create: media binding and SVPI write follow the package.
  bool svpi_publication = false;
};

// Tasks in a topological order that is also today's serial stage order.
// Throws std::logic_error when two tasks that may run concurrently have
// overlapping staging scopes.
[[nodiscard]] std::vector<PlannedStageTask> plan_stage_tasks(
    const StageTaskPlanInputs& inputs);

// The TaskGraph for `tasks`. Every task's parameters hold
// `build_inputs_blake3` (build_inputs_digest.hpp) and its staging scope, so
// its cache key changes whenever the build's inputs or options do and a
// journal from different inputs is never resumed.
[[nodiscard]] svp::exec::TaskGraph make_stage_task_graph(
    const std::vector<PlannedStageTask>& tasks, const std::string& build_session_id,
    const std::string& build_inputs_blake3);

// Largest set of tasks no dependency path orders (the graph's width): the
// most tasks that can ever run at once. The in-process executor gets this
// many slots, so the graph's edges, which encode the concurrency policy, are
// the only limit on concurrency.
[[nodiscard]] std::size_t stage_task_graph_width(
    const std::vector<PlannedStageTask>& tasks);

}  // namespace svp::builder::engine
