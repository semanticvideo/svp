#pragma once

// A controlled stand-in for the sherpa-onnx C API: while one is alive, every
// diarization and voice extraction in the process calls it instead of a
// loaded library. Both models are pure functions of the PCM levels they are
// fed, so a test writes audio whose speakers it knows and reads back exactly
// what each extractor run was given.
//
//   - Every nonzero level is one person. A level that together() gives is two
//     people talking at once.
//   - Diarization: each stretch a person talks through is one segment, and
//     each person is one speaker, labeled in order of first appearance unless
//     `speaker_labels` says otherwise.
//   - Embedding: dimension N counts the samples person N modulo the dimension
//     talks in, so two people give orthogonal vectors.

#include "sherpa_diarization/private.hpp"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace svp::audio::test {

// The level of `first` and `second` (levels below kTalkingTogether) talking
// at once.
inline constexpr std::int16_t kTalkingTogether = 100;
[[nodiscard]] constexpr std::int16_t together(std::int16_t first, std::int16_t second) {
  return static_cast<std::int16_t>(first * kTalkingTogether + second);
}

class ControlledSherpa {
 public:
  // `embedding_dimension` is what the extractor reports. `library` is the
  // file tasks identify the loaded library by; only they need one.
  explicit ControlledSherpa(std::int32_t embedding_dimension,
                            const std::filesystem::path& library = {});
  ~ControlledSherpa();
  ControlledSherpa(const ControlledSherpa&) = delete;
  ControlledSherpa& operator=(const ControlledSherpa&) = delete;

  // The samples of every extractor run, in call order.
  std::vector<std::vector<float>> extractor_inputs;
  // False makes the extractor fail to load, or return no vector.
  bool extractor_loads = true;
  bool extractor_returns = true;
  // A level whose samples, anywhere in a run, leave that run without a vector.
  std::optional<std::int16_t> extractor_fails_on;
  // The speaker numbers diarization call `call` (from 0) gives its `speakers`
  // people, by order of first appearance: a permutation of 0 to speakers - 1,
  // as sherpa-onnx numbers the speakers of each call in no particular order.
  // Empty keeps the order of first appearance.
  std::function<std::vector<std::int32_t>(std::size_t call, std::size_t speakers)> speaker_labels;
  std::size_t diarization_calls = 0;

  [[nodiscard]] std::int32_t embedding_dimension() const noexcept { return dimension_; }

 private:
  std::int32_t dimension_;
  sherpa_diarization_internal::SherpaDiarizationApi replaced_;
  std::string replaced_library_;
};

// The process has no sherpa-onnx library while one is alive.
class NoSherpa {
 public:
  NoSherpa();
  ~NoSherpa();
  NoSherpa(const NoSherpa&) = delete;
  NoSherpa& operator=(const NoSherpa&) = delete;

 private:
  sherpa_diarization_internal::SherpaDiarizationApi replaced_;
};

}  // namespace svp::audio::test
