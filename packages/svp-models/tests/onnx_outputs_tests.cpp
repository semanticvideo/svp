// OnnxSession::run_all_outputs on a two-output model written by this test:
// "same" repeats the input and "total" is its sum over the last axis.

#include "svp/models/error.hpp"
#include "svp/models/manifest.hpp"
#include "svp/models/runtime.hpp"

#include <cstdint>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unistd.h>
#include <vector>

namespace {

namespace fs = std::filesystem;

void require(bool condition, std::string_view what) {
  if (!condition) throw std::runtime_error(std::string(what));
}

// Protocol buffer fields of an ONNX ModelProto (onnx.proto3).
std::string varint(std::uint64_t value) {
  std::string bytes;
  for (; value >= 0x80; value >>= 7) bytes.push_back(static_cast<char>(value | 0x80));
  bytes.push_back(static_cast<char>(value));
  return bytes;
}
std::string number(int field, std::uint64_t value) {
  return varint(static_cast<std::uint64_t>(field) << 3) + varint(value);
}
std::string bytes(int field, const std::string& value) {
  return varint((static_cast<std::uint64_t>(field) << 3) | 2) + varint(value.size()) + value;
}

// A tensor of `element_type` with one free row count and `columns` columns.
std::string value_info(const std::string& name, int element_type, std::uint64_t columns) {
  const std::string shape = bytes(1, bytes(2, "rows")) + bytes(1, number(1, columns));
  return bytes(1, name) + bytes(2, bytes(1, number(1, element_type) + bytes(2, shape)));
}

std::string node(const std::string& operation, const std::string& output,
                 const std::string& attribute = {}) {
  return bytes(1, "x") + bytes(2, output) + bytes(4, operation) + attribute;
}

constexpr int kFloat = 1;
constexpr int kInt64 = 7;

std::string model(const std::string& graph) {
  constexpr std::uint64_t kIrVersion = 8;
  constexpr std::uint64_t kOpset = 11;
  return number(1, kIrVersion) + bytes(7, graph) + bytes(8, bytes(1, "") + number(2, kOpset));
}

std::string two_output_model() {
  // axes = [1], type INTS.
  const std::string axes = bytes(5, bytes(1, "axes") + number(8, 1) + number(20, 7));
  return model(bytes(1, node("Identity", "same")) + bytes(1, node("ReduceSum", "total", axes)) +
               bytes(2, "g") + bytes(11, value_info("x", kFloat, 3)) +
               bytes(12, value_info("same", kFloat, 3)) +
               bytes(12, value_info("total", kFloat, 1)));
}

std::string integer_output_model() {
  return model(bytes(1, node("Shape", "size")) + bytes(2, "g") +
               bytes(11, value_info("x", kFloat, 3)) +
               bytes(12, bytes(1, "size") +
                             bytes(2, bytes(1, number(1, kInt64) +
                                                   bytes(2, bytes(1, number(1, 2)))))));
}

svp::models::OnnxSession load(const fs::path& folder, const std::string& content) {
  std::ofstream(folder / "model.onnx", std::ios::binary) << content;
  const svp::core::HashString unused(svp::core::HashAlgorithm::blake3, std::string(64, '0'));
  svp::models::ModelBundleManifest manifest{.model_id = "model_test_outputs",
                                            .bundle_blake3 = unused};
  manifest.files.push_back({.path = "model.onnx", .role = "model", .blake3 = unused});
  return svp::models::OnnxSession::load(manifest, folder, {});
}

void every_output_is_returned(const fs::path& folder) {
  const auto session = load(folder, two_output_model());
  const std::vector<float> input = {1, 2, 3, 10, 20, 30};
  const auto outputs = session.run_all_outputs("x", input.data(), input.size(), {2, 3});
  require(outputs.size() == 2, "both outputs");
  require(outputs[0].name == "same" && outputs[0].shape == std::vector<std::int64_t>{2, 3} &&
              outputs[0].data == input,
          "the first output keeps its name, shape and values");
  require(outputs[1].name == "total" && outputs[1].shape == std::vector<std::int64_t>{2, 1} &&
              outputs[1].data == std::vector<float>{6, 60},
          "the second output keeps its name, shape and values");
}

void an_integer_output_is_refused(const fs::path& folder) {
  const auto session = load(folder, integer_output_model());
  const std::vector<float> input = {1, 2, 3};
  bool refused = false;
  try {
    (void)session.run_all_outputs("x", input.data(), input.size(), {1, 3});
  } catch (const svp::models::ModelError&) {
    refused = true;
  }
  require(refused, "integers are not read as floats");
}

}  // namespace

int main() {
  if (!svp::models::OnnxSession::is_available()) {
    std::cout << "Skipping: this build has no ONNX Runtime\n";
    return 0;
  }
  const fs::path folder =
      fs::temp_directory_path() / ("svp-onnx-outputs-" + std::to_string(::getpid()));
  fs::create_directories(folder);
  int result = 0;
  try {
    every_output_is_returned(folder);
    an_integer_output_is_refused(folder);
  } catch (const std::exception& error) {
    std::cerr << "FAILED: " << error.what() << '\n';
    result = 1;
  }
  fs::remove_all(folder);
  return result;
}
