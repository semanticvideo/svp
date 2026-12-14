#pragma once

#include "engine/audio_work_dispatch.hpp"
#include "svp/audio/audio_dispatch_error.hpp"
#include "svp/audio/tasks/asr_chunk_batch.hpp"
#include "svp/audio/tasks/diarize_window.hpp"
#include "svp/exec/source_fingerprint.hpp"
#include "svp/vision/dispatched_work.hpp"
#include "svp/vision/tasks/depth_frame_batch_spec.hpp"
#include "svp/vision/tasks/embed_keyframe_batch_spec.hpp"
#include "svp/vision/tasks/embed_text_batch_spec.hpp"
#include "svp/vision/tasks/ffmpeg_build_identity.hpp"
#include "svp/vision/tasks/ocr_crop_batch_spec.hpp"

namespace vision = svp::vision;
namespace vision_tasks = svp::vision::tasks;
namespace audio = svp::audio;
namespace audio_tasks = svp::audio::tasks;

class CapturedDispatch {
public:
  CapturedDispatch(const json &groups, const fs::path &ffmpeg)
      : ffmpeg_(ffmpeg) {
    for (const auto &entries : groups) {
      auto &graph =
          groups_[entries.at(0).at("spec").at("task_type").get<std::string>()]
              .emplace_back();
      for (const auto &row : entries) {
        graph.push_back({task_spec_from_json(row.at("spec")),
                         task_result_from_json(row.at("result")), row});
      }
      std::sort(
          graph.begin(), graph.end(), [](const Row &left, const Row &right) {
            return left.capture.at("ordinals") < right.capture.at("ordinals");
          });
    }
  }

  void verify_consumed() const {
    for (const auto &[type, graphs] : groups_) {
      if (!next_.contains(type) || next_.at(type) != graphs.size())
        throw std::runtime_error("unconsumed captured dispatch: " + type);
    }
  }

  svp::package::VisionWorkDispatch vision_dispatch() {
    svp::package::VisionWorkDispatch dispatch;
    dispatch.depth_frames = [this](const auto &frames, const auto &model,
                                   const auto &) {
      std::vector<vision_tasks::DepthFrameItem> items;
      for (std::size_t i = 0; i < frames.size(); ++i)
        items.push_back(vision_tasks::depth_frame_item(frames[i], i));
      return vision_batches(
          "depth.frame_batch", items.size(), "frames",
          [&](const Row &row, auto batch) {
            const auto &s = row.spec;
            vision_tasks::DepthFrameBatchTaskInputs inputs{
                s.build_session_id,      s.depends_on,
                s.inputs.at("source"),   s.model_refs.at(0),
                model_parameters(model), ffmpeg_identity(),
                policy(s, batch),
            };
            return vision_tasks::make_depth_frame_batch_task_spec(inputs, items,
                                                                  batch);
          },
          vision_tasks::read_depth_frame_batch_output);
    };
    dispatch.text_embeddings = [this](const auto &items, const auto &model,
                                      auto dimension, const auto &) {
      return vision_batches(
          "embed.text_batch", items.size(), "items",
          [&](const Row &row, auto batch) {
            const auto &s = row.spec;
            vision_tasks::EmbedTextBatchTaskInputs inputs{
                s.build_session_id,      s.depends_on, s.model_refs.at(0),
                model_parameters(model), dimension,    policy(s, batch),
            };
            return vision_tasks::make_embed_text_batch_task_spec(inputs, items,
                                                                 batch);
          },
          vision_tasks::read_embed_text_batch_output);
    };
    dispatch.keyframe_embeddings = [this](const auto &items, const auto &model,
                                          auto dimension, const auto &) {
      return vision_batches(
          "embed.keyframe_batch", items.size(), "keyframes",
          [&](const Row &row, auto batch) {
            const auto &s = row.spec;
            vision_tasks::EmbedKeyframeBatchTaskInputs inputs{
                s.build_session_id,      s.depends_on,
                s.inputs.at("source"),   s.model_refs.at(0),
                model_parameters(model), dimension,
                ffmpeg_identity(),       policy(s, batch),
            };
            return vision_tasks::make_embed_keyframe_batch_task_spec(
                inputs, items, batch);
          },
          vision_tasks::read_embed_keyframe_batch_output);
    };
    dispatch.evidence_crops = [this](const auto &items, const auto &options,
                                     const auto &) {
      return vision_batches(
          "ocr.crop_batch", items.size(), "jobs",
          [&](const Row &row, auto batch) {
            const auto &s = row.spec;
            vision_tasks::OcrCropBatchTaskInputs inputs{
                s.build_session_id, s.depends_on, s.inputs.at("source"),
                s.model_refs,       options,      ffmpeg_identity(),
                policy(s, batch),
            };
            return vision_tasks::make_ocr_crop_batch_task_spec(inputs, items,
                                                               batch);
          },
          vision_tasks::read_ocr_crop_batch_output);
    };
    return dispatch;
  }

  svp::builder::engine::AudioWorkDispatch audio_dispatch() {
    svp::builder::engine::AudioWorkDispatch dispatch;
    dispatch.asr_chunks = [this](const auto &works, const auto &)
        -> std::optional<
            std::vector<std::vector<std::optional<audio::AsrChunkOutcome>>>> {
      const auto *graph = take("asr.chunk_batch");
      if (!graph)
        return std::nullopt;
      try {
        std::vector<std::vector<std::optional<audio::AsrChunkOutcome>>> results(
            works.size());
        for (const auto &row : *graph) {
          const auto &s = row.spec;
          const auto &index = row.capture.at("ordinals");
          auto work_index = index.at(0).get<std::size_t>();
          const auto &work = works.at(work_index);
          auto &items = results.at(work_index);
          vision_tasks::ItemBatch batch{index.at(1),
                                        s.parameters.at("chunks").size()};
          if (items.size() != batch.first)
            throw std::runtime_error("noncontiguous ASR chunks");
          audio_tasks::AsrChunkBatchTaskInputs inputs{
              s.build_session_id, work_index, audio_ref(work.input_wav, s),
              s.model_refs,       work,       policy(s, batch),
          };
          auto candidate =
              audio_tasks::make_asr_chunk_batch_task_spec(inputs, batch);
          match(candidate, s);
          auto part = audio_tasks::read_asr_chunk_batch_output(
              candidate, row.result.outputs,
              recorded_payloads(row.capture, row.result));
          std::move(part.begin(), part.end(), std::back_inserter(items));
        }
        for (std::size_t i = 0; i < works.size(); ++i)
          if (results[i].size() != works[i].chunks.size())
            throw std::runtime_error("incomplete ASR work");
        return results;
      } catch (const std::exception &e) {
        throw audio::AudioDispatchError(e.what());
      }
    };
    dispatch.diarization_windows = [this](const auto &works, const auto &)
        -> std::optional<std::vector<
            std::vector<std::optional<audio::DiarizationWindowMap>>>> {
      const auto *graph = take("diarize.window");
      if (!graph)
        return std::nullopt;
      try {
        std::vector<std::vector<std::optional<audio::DiarizationWindowMap>>>
            results(works.size());
        const auto identity = audio_tasks::loaded_sherpa_library_identity();
        if (!identity)
          throw std::runtime_error("missing sherpa runtime");
        for (const auto &row : *graph) {
          const auto &s = row.spec;
          const auto &index = row.capture.at("ordinals");
          auto work_index = index.at(0).get<std::size_t>();
          auto window = index.at(1).get<std::size_t>();
          const auto &work = works.at(work_index);
          auto &items = results.at(work_index);
          if (items.size() != window)
            throw std::runtime_error("noncontiguous diarization windows");
          audio_tasks::DiarizeWindowTaskInputs inputs{
              s.build_session_id, work_index, audio_ref(work.wav_path, s),
              s.model_refs.at(0), work,       *identity,
          };
          auto candidate =
              audio_tasks::make_diarize_window_task_spec(inputs, window);
          match(candidate, s);
          items.push_back(audio_tasks::read_diarize_window_output(
              candidate, row.result.outputs,
              recorded_payloads(row.capture, row.result)));
        }
        for (std::size_t i = 0; i < works.size(); ++i)
          if (results[i].size() != works[i].window_count)
            throw std::runtime_error("incomplete diarization work");
        return results;
      } catch (const std::exception &e) {
        throw audio::AudioDispatchError(e.what());
      }
    };
    return dispatch;
  }

private:
  struct Row {
    TaskSpec spec;
    TaskResult result;
    json capture;
  };
  using Graph = std::vector<Row>;
  std::map<std::string, std::vector<Graph>> groups_;
  std::map<std::string, std::size_t> next_;
  fs::path ffmpeg_;
  std::map<fs::path, ArtifactRef> checked_audio_;

  const Graph *take(const std::string &type) {
    const auto found = groups_.find(type);
    if (found == groups_.end())
      return nullptr;
    auto &cursor = next_[type];
    return cursor == found->second.size() ? nullptr
                                          : &found->second.at(cursor++);
  }

  std::string ffmpeg_identity() const {
    const auto id = vision_tasks::cached_ffmpeg_build_identity(ffmpeg_);
    if (!id)
      throw std::runtime_error("missing captured ffmpeg identity");
    return *id;
  }

  static auto model_parameters(const vision::DispatchedModel &model)
      -> vision_tasks::OnnxModelParameters {
    return {model.model_id, model.execution_provider, model.threads};
  }

  static auto policy(const TaskSpec &spec, vision_tasks::ItemBatch batch)
      -> vision_tasks::ItemBatchPolicy {
    // Partition is already fixed by the capture. The estimate only
    // fills ResourceEstimate and is excluded from the input comparison.
    return {.estimated_seconds_per_item =
                static_cast<double>(spec.resources.est_seconds) / batch.count};
  }

  ArtifactRef audio_ref(const fs::path &path, const TaskSpec &spec) {
    const auto &ref = spec.inputs.at("audio");
    if (const auto cached = checked_audio_.find(path);
        cached != checked_audio_.end()) {
      if (cached->second != ref)
        throw std::runtime_error("inconsistent audio input reference: " +
                                 spec.task_id);
    } else {
      check(path, ref);
      checked_audio_.emplace(path, ref);
    }
    return ref;
  }

  static void match(const TaskSpec &candidate, const TaskSpec &spec) {
    if (candidate.task_id != spec.task_id ||
        candidate.task_type != spec.task_type ||
        candidate.task_type_version != spec.task_type_version ||
        candidate.inputs != spec.inputs ||
        candidate.parameters != spec.parameters ||
        candidate.model_refs != spec.model_refs ||
        candidate.cache_key != spec.cache_key)
      throw std::runtime_error("nested planner input differs: " + spec.task_id);
  }

  template <class Plan, class Outcome>
  auto vision_batches(const std::string &type, std::size_t count,
                      const char *items, Plan plan,
                      std::vector<Outcome> (*read)(
                          const TaskSpec &, const std::vector<ArtifactRef> &,
                          const std::vector<FramePayload> &))
      -> std::optional<std::vector<Outcome>> {
    const auto *graph = take(type);
    if (!graph)
      return std::nullopt;
    try {
      std::vector<Outcome> results;
      for (const auto &row : *graph) {
        const auto &spec = row.spec;
        const auto first =
            row.capture.at("ordinals").at(0).get<std::uint64_t>();
        if (first != results.size())
          throw std::runtime_error("noncontiguous nested work");
        auto candidate = plan(
            row,
            vision_tasks::ItemBatch{first, spec.parameters.at(items).size()});
        match(candidate, spec);
        auto out = read(candidate, row.result.outputs,
                        recorded_payloads(row.capture, row.result));
        std::move(out.begin(), out.end(), std::back_inserter(results));
      }
      if (results.size() != count)
        throw std::runtime_error("incomplete nested work");
      return results;
    } catch (const std::exception &e) {
      throw vision::DispatchedWorkError(e.what());
    }
  }
};
