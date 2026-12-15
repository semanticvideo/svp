#pragma once

// The Protocol Buffers wire format of an ONNX model, as far as the tiny test
// models need it (tiny_vision_model.hpp, tiny_text_model.hpp): fields are
// written by their number in onnx.proto.

#include <cstdint>
#include <initializer_list>
#include <string>
#include <string_view>

namespace svp::builder::test {

namespace onnx_wire {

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

// TensorProto.DataType.
inline constexpr int kFloat = 1;
inline constexpr int kInt64 = 7;

// One dimension of a tensor's shape: a size, or a name for one that varies.
struct Dimension {
  Dimension(std::int64_t size) : field(number(1, static_cast<std::uint64_t>(size))) {}
  Dimension(std::string_view name) : field(message(2, name)) {}
  std::string field;
};

// ValueInfoProto of a tensor.
inline std::string tensor_value(std::string_view name, int data_type,
                                std::initializer_list<Dimension> shape) {
  std::string dimensions;
  for (const Dimension& dimension : shape) dimensions += message(1, dimension.field);
  const std::string tensor = number(1, static_cast<std::uint64_t>(data_type)) +
                             message(2, dimensions);
  return message(1, name) + message(2, message(1, tensor));
}

// ModelProto of one GraphProto, for the operator set the test models use.
inline std::string model(std::string_view graph) {
  constexpr int kIrVersion = 8;
  constexpr int kOpsetVersion = 13;
  return number(1, kIrVersion) + message(7, graph) +
         message(8, message(1, "") + number(2, kOpsetVersion));
}

}  // namespace onnx_wire

}  // namespace svp::builder::test
