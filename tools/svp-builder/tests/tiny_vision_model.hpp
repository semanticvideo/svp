#pragma once

// A real ONNX model, small enough to write here, with the input and output of
// the Nomic vision model: [1, 3, side, side] pixels in, [1, patches,
// embedding_dim] features out, whose first patch is the embedding. It only
// reshapes its input, so a vector is the crop's own leading pixel values.
//
// The fake embedding generator replaces the vision lane's inference alone.
// The embedding join's units that embed from the source themselves (entity
// primary crops) load the cached vision bundle, so a build over real video
// needs one that runs.

#include "onnx_wire.hpp"

#include "svp/vision/embedding_generation.hpp"

#include <cstdint>
#include <string>

namespace svp::builder::test {

inline std::string tiny_vision_model_bytes() {
  using namespace onnx_wire;
  constexpr std::int64_t kChannels = 3;
  // svp::vision::kVisionEmbeddingInputSide, whose header needs OpenCV; a model
  // of any other size refuses the builder's input.
  constexpr std::int64_t kSide = 224;
  const std::int64_t dimension = svp::vision::EmbeddingGenerationOptions{}.embedding_dim;
  const std::int64_t patches = kChannels * kSide * kSide / dimension;

  std::string shape_values;
  for (const std::int64_t size : {std::int64_t{1}, patches, dimension}) {
    shape_values += varint(static_cast<std::uint64_t>(size));
  }
  // NodeProto, TensorProto, GraphProto and ModelProto fields by number.
  const std::string reshape = message(1, "pixel_values") + message(1, "features_shape") +
                              message(2, "last_hidden_state") + message(4, "Reshape");
  const std::string shape = number(1, 3) + number(2, kInt64) + message(7, shape_values) +
                            message(8, "features_shape");
  const std::string graph =
      message(1, reshape) + message(2, "tiny_vision_model") + message(5, shape) +
      message(11, tensor_value("pixel_values", kFloat, {1, kChannels, kSide, kSide})) +
      message(12, tensor_value("last_hidden_state", kFloat, {1, patches, dimension}));
  return model(graph);
}

}  // namespace svp::builder::test
