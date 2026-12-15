#pragma once

// A controlled stand-in for the sherpa-onnx C API: while one is alive, every
// diarization and voice extraction in the process calls it instead of a
// loaded library. Both models are pure functions of the PCM levels they are
// fed, so a test writes audio whose speakers it knows and reads back exactly
// what each extractor run was given.
//
//   - Diarization: each run of equal nonzero levels is one segment, and each
//     distinct level is one speaker, labeled in order of first appearance.
//   - Embedding: dimension N counts the samples at level N modulo the
//     dimension, so two levels give orthogonal vectors.

#include "sherpa_diarization/private.hpp"

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace svp::audio::test {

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
