#include "controlled_sherpa.hpp"

#include <algorithm>
#include <cmath>
#include <map>
#include <memory>
#include <stdexcept>
#include <utility>

namespace svp::audio::test {
namespace {

using namespace sherpa_diarization_internal;

// Full scale of 16-bit PCM, as the WAV reader normalizes it.
constexpr float kPcmFullScale = 32768.0f;

ControlledSherpa* active = nullptr;
// The address of any object serves as a handle the callers only pass back.
int handle = 0;

struct Stream {
  std::vector<float> samples;
};

long level_of(float sample) { return std::lround(sample * kPcmFullScale); }

using Segments = std::vector<SherpaOnnxOfflineSpeakerDiarizationSegment>;

const void* create_diarization(const SherpaOnnxOfflineSpeakerDiarizationConfig*) { return &handle; }
void destroy_handle(const void*) {}

// Who talks at `level`.
std::vector<long> people_at(long level) {
  if (level == 0) return {};
  if (std::abs(level) < kTalkingTogether) return {level};
  return {level / kTalkingTogether, level % kTalkingTogether};
}

const void* diarize(const void*, const float* samples, std::int32_t count) {
  auto segments = std::make_unique<Segments>();
  // Each person's speaker number and, while they talk, their segment.
  std::map<long, std::int32_t> speakers;
  std::map<long, std::size_t> talking;
  for (std::int32_t start = 0; start < count;) {
    const long level = level_of(samples[start]);
    std::int32_t end = start + 1;
    while (end < count && level_of(samples[end]) == level) ++end;
    std::map<long, std::size_t> still_talking;
    for (const long person : people_at(level)) {
      const auto speaker =
          speakers.emplace(person, static_cast<std::int32_t>(speakers.size())).first->second;
      const auto segment = talking.find(person);
      if (segment == talking.end()) {
        still_talking[person] = segments->size();
        segments->push_back({.start = static_cast<float>(start) / kDiarizationSampleRate,
                             .end = 0.0f,
                             .speaker = speaker});
      } else {
        still_talking[person] = segment->second;
      }
      (*segments)[still_talking[person]].end =
          static_cast<float>(end) / kDiarizationSampleRate;
    }
    talking = std::move(still_talking);
    start = end;
  }
  if (active->speaker_labels) {
    const std::vector<std::int32_t> labels =
        active->speaker_labels(active->diarization_calls, speakers.size());
    for (auto& segment : *segments) {
      segment.speaker = labels.at(static_cast<std::size_t>(segment.speaker));
    }
  }
  ++active->diarization_calls;
  return segments.release();
}

void destroy_result(const void* result) { delete static_cast<const Segments*>(result); }
std::int32_t speaker_count(const void* result) {
  std::int32_t count = 0;
  for (const auto& segment : *static_cast<const Segments*>(result)) {
    count = std::max(count, segment.speaker + 1);
  }
  return count;
}
std::int32_t segment_count(const void* result) {
  return static_cast<std::int32_t>(static_cast<const Segments*>(result)->size());
}
const SherpaOnnxOfflineSpeakerDiarizationSegment* sorted_segments(const void* result) {
  return static_cast<const Segments*>(result)->data();
}
void destroy_segments(const SherpaOnnxOfflineSpeakerDiarizationSegment*) {}

const void* create_extractor(const SherpaOnnxSpeakerEmbeddingExtractorConfig*) {
  return active->extractor_loads ? &handle : nullptr;
}
std::int32_t extractor_dimension(const void*) { return active->embedding_dimension(); }
const SherpaOnnxOnlineStream* create_stream(const void*) {
  return reinterpret_cast<const SherpaOnnxOnlineStream*>(new Stream);
}
const Stream* stream_of(const SherpaOnnxOnlineStream* stream) {
  return reinterpret_cast<const Stream*>(stream);
}
void accept_waveform(const SherpaOnnxOnlineStream* stream, std::int32_t, const float* samples,
                     std::int32_t count) {
  const_cast<Stream*>(stream_of(stream))->samples.assign(samples, samples + count);
}
void input_finished(const SherpaOnnxOnlineStream*) {}
std::int32_t is_ready(const void*, const SherpaOnnxOnlineStream*) { return 1; }

const float* compute_embedding(const void*, const SherpaOnnxOnlineStream* stream) {
  const std::vector<float>& samples = stream_of(stream)->samples;
  active->extractor_inputs.push_back(samples);
  if (!active->extractor_returns) return nullptr;
  if (active->extractor_fails_on &&
      std::any_of(samples.begin(), samples.end(), [](float sample) {
        return level_of(sample) == *active->extractor_fails_on;
      })) {
    return nullptr;
  }
  auto* vector = new float[static_cast<std::size_t>(active->embedding_dimension())]();
  for (const float sample : samples) {
    for (const long person : people_at(level_of(sample))) {
      vector[std::abs(person) % active->embedding_dimension()] += 1.0f;
    }
  }
  return vector;
}
void destroy_embedding(const float* vector) { delete[] vector; }
void destroy_stream(const SherpaOnnxOnlineStream* stream) { delete stream_of(stream); }

}  // namespace

ControlledSherpa::ControlledSherpa(std::int32_t embedding_dimension,
                                   const std::filesystem::path& library)
    : dimension_(embedding_dimension),
      replaced_(get_api()),
      replaced_library_(lib_state().loaded_path) {
  if (active != nullptr) throw std::logic_error("one controlled sherpa at a time");
  active = this;
  lib_state().loaded_path = library.string();
  get_api() = {.lib_handle = &handle,
               .create = create_diarization,
               .destroy = destroy_handle,
               .process = diarize,
               .destroy_result = destroy_result,
               .get_num_speakers = speaker_count,
               .get_num_segments = segment_count,
               .sort_by_start_time = sorted_segments,
               .destroy_segment = destroy_segments,
               .emb_create = create_extractor,
               .emb_destroy = destroy_handle,
               .emb_dim = extractor_dimension,
               .emb_create_stream = create_stream,
               .stream_accept = accept_waveform,
               .stream_input_finished = input_finished,
               .emb_is_ready = is_ready,
               .emb_compute = compute_embedding,
               .emb_destroy_vec = destroy_embedding,
               .stream_destroy = destroy_stream,
               .loaded = true};
}

ControlledSherpa::~ControlledSherpa() {
  get_api() = replaced_;
  lib_state().loaded_path = replaced_library_;
  active = nullptr;
}

NoSherpa::NoSherpa() : replaced_(get_api()) {
  // Marked loaded in one step: get_api() searches for a library otherwise.
  get_api() = {.loaded = true};
}

NoSherpa::~NoSherpa() { get_api() = replaced_; }

}  // namespace svp::audio::test
