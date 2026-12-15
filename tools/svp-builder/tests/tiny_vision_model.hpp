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

#include "svp/vision/embedding_generation.hpp"

#include <cstdint>
#include <initializer_list>
#include <string>
#include <string_view>

namespace svp::builder::test {

namespace onnx_wire {

// Protocol Buffers wire format: just what the model below uses.
inline std::string varint(std::uint64_t value) {
  std::string bytes;
  while (value >= 0x80) {
    bytes.push_back(static_cast<char>((value & 0x7F) | 0x80));
    value >>= 7;
  }
  bytes.push_back(static_cast<char>(value));
  return bytes;
}

inline std::string number(int field, std::uint64_t value) {
  constexpr int kVarintWireType = 0;
  return varint(static_cast<std::uint64_t>(field) << 3 | kVarintWireType) + varint(value);
}

inline std::string message(int field, std::string_view bytes) {
  constexpr int kLengthDelimitedWireType = 2;
  return varint(static_cast<std::uint64_t>(field) << 3 | kLengthDelimitedWireType) +
         varint(bytes.size()) + std::string(bytes);
}

// ValueInfoProto of a float tensor.
inline std::string float_tensor(std::string_view name, std::initializer_list<std::int64_t> shape) {
  constexpr int kFloat = 1;  // TensorProto.DataType.FLOAT
  std::string dimensions;
  for (const std::int64_t size : shape) {
    dimensions += message(1, number(1, static_cast<std::uint64_t>(size)));
  }
  const std::string tensor = number(1, kFloat) + message(2, dimensions);
  return message(1, name) + message(2, message(1, tensor));
}

}  // namespace onnx_wire

inline std::string tiny_vision_model_bytes() {
  using namespace onnx_wire;
  constexpr int kIrVersion = 8;
  constexpr int kOpsetVersion = 13;
  constexpr int kInt64 = 7;  // TensorProto.DataType.INT64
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
      message(11, float_tensor("pixel_values", {1, kChannels, kSide, kSide})) +
      message(12, float_tensor("last_hidden_state", {1, patches, dimension}));
  return number(1, kIrVersion) + message(7, graph) +
         message(8, message(1, "") + number(2, kOpsetVersion));
}

}  // namespace svp::builder::test
