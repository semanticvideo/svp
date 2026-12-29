#pragma once

#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace svp::builder {

enum class ProgressStageId {
  media_probe,
  // --max-resolution: writing the resized media the build describes.
  resize,
  media_binding,
  audio_extract,
  asr,
  diarization,
  vision_plan,
  color,
  // The dense scan of every frame: picture health spans (RC2 §10.8) and shot
  // boundaries (RC2 §5.4).
  frame_scan,
  ocr,
  ocr_evidence_crops,
  depth,
  embeddings,
  text_embeddings,
  visual_tracking,
  visual_embeddings,
  timeline,
  entities,
  relationships,
  index,
  package_write,
  svpi_write,
  transport_embed,
  embedded_validate,
  validate,
  validation_report,
  repackage,
  extract,
  recombine,
  batch_scan,
  batch_item,
  identity,
  // A distributed build sending its paired workers the source
  // (workers/supply_progress.hpp).
  worker_supply,
  // A distributed build waiting for its supplied workers to be ready: a
  // worker's restart on a runtime it was sent, and the capacity calibration
  // of a worker this coordinator has no measurement for at that runtime
  // (workers/calibration_progress.hpp).
  worker_calibration,
  // The stages below were added after worker_calibration and stay last, in
  // this order, so no other stage's value moves.
  // Hashing the whole source for the recovery journal, in "bytes"
  // (source_fingerprint_progress.hpp).
  source_fingerprint,
  // A distributed build getting ready to use workers, before worker_supply:
  // this Mac's runtime, pairing the fleet's joinable workers, and the model
  // bundles the workers are sent (workers/distributed_fleet.cpp).
  worker_preparation,
  // A distributed build measuring this Mac's own capacity for one task type
  // (named in the message); opened only while it measures, never when a
  // stored measurement still holds (workers/distributed_fleet.cpp).
  coordinator_calibration,
  model_cache_preflight,
};

std::string_view progress_stage_id(ProgressStageId stage);
std::string_view progress_stage_label(ProgressStageId stage);

std::vector<ProgressStageId> all_progress_stages();

enum class ProgressEventKind {
  stage_started,
  stage_completed,
  stage_failed,
  stage_progress,
  warning,
  artifact_written,
};

std::string_view progress_event_kind_name(ProgressEventKind kind);

struct ProgressEvent {
  ProgressEventKind kind;
  ProgressStageId stage_id;
  std::string message;
  std::filesystem::path artifact_path;
  std::optional<std::uint64_t> current;
  std::optional<std::uint64_t> total;
  std::optional<double> fraction;
  std::string unit;
  std::string scope_id;
  std::string scope_label;
  // Stamped by TimestampedProgressSink (progress_timeline.hpp); empty on
  // events that have not passed through a timeline.
  std::optional<std::int64_t> t_ms;
  std::optional<std::uint64_t> seq;
};

class BuildProgressSink {
 public:
  virtual ~BuildProgressSink() = default;
  virtual void emit(const ProgressEvent& event) = 0;
};

class NullBuildProgressSink : public BuildProgressSink {
 public:
  void emit(const ProgressEvent& event) override;
};

std::shared_ptr<BuildProgressSink> default_progress_sink();
std::shared_ptr<BuildProgressSink> make_scoped_progress_sink(
    std::shared_ptr<BuildProgressSink> sink,
    std::string scope_id,
    std::string scope_label);

ProgressEvent with_progress_scope(ProgressEvent event,
                                  std::string scope_id,
                                  std::string scope_label);

ProgressEvent make_stage_started(ProgressStageId stage,
                                 std::string message = "");
ProgressEvent make_stage_completed(ProgressStageId stage,
                                   std::string message = "");
ProgressEvent make_stage_failed(ProgressStageId stage,
                                std::string message = "");
ProgressEvent make_warning(ProgressStageId stage, std::string message);
ProgressEvent make_artifact_written(ProgressStageId stage,
                                    std::filesystem::path artifact_path,
                                    std::string message = "");

ProgressEvent make_stage_progress(ProgressStageId stage,
                                  std::uint64_t current,
                                  std::uint64_t total,
                                  std::string unit,
                                  std::string message = "");

}  // namespace svp::builder
