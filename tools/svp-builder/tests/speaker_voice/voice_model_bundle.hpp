#pragma once

// A diarization bundle whose voice file has the embedding role, as the voice
// contract of the reference model set names it. Its files are not models.

#include "model_cache_test_fixture.hpp"

#include "svp/audio/speaker_voice_embedding.hpp"
#include "svp/models/hash.hpp"
#include "svp/models/reference_processor_model_ids.hpp"

#include <nlohmann/json.hpp>

#include <array>
#include <filesystem>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>

namespace svp::builder::test {

inline constexpr std::string_view kBlake3Prefix = "blake3:";
// Where diarization looks for its two models in the bundle, as the reference
// model set names them.
inline constexpr std::string_view kSegmentationModelFile =
    "sherpa-onnx-pyannote-segmentation-3-0/model.onnx";
inline constexpr std::string_view kVoiceModelFile =
    "3dspeaker_speech_eres2net_base_sv_zh-cn_3dspeaker_16k.onnx";

// Writes the bundle to `root` and returns its manifest. `voice_bytes` is the
// voice file's content, so bundles can differ in it.
inline nlohmann::json write_voice_bundle(const std::filesystem::path& root,
                                         const std::string& voice_bytes = "synthetic voice\n") {
  std::filesystem::create_directories((root / kSegmentationModelFile).parent_path());
  nlohmann::json files = nlohmann::json::array();
  for (const auto& [path, role] : std::array<std::pair<std::string, std::string>, 4>{
           {{std::string(kSegmentationModelFile), "segmentation"},
            {std::string(kVoiceModelFile), std::string(svp::audio::kVoiceEmbeddingModelFileRole)},
            {"LICENSE", "license"},
            {"NOTICE", "notice"}}}) {
    write_text(root / path, role == svp::audio::kVoiceEmbeddingModelFileRole
                                ? voice_bytes
                                : "synthetic " + role + "\n");
    files.push_back({{"path", path}, {"role", role}, {"blake3", file_digest(root / path)}});
  }
  const std::string model_id = svp::models::kSherpaOnnxDiarizationModelId;
  nlohmann::json manifest = {{"schema_version", "svp-model-bundle-1"},
                             {"model_bundle_id", model_id + "@1.0+blake3_000000000000"},
                             {"model_id", model_id},
                             {"model_version", "1.0"},
                             {"bundle_blake3", std::string(kBlake3Prefix) + std::string(64, '0')},
                             {"runtime", "onnxruntime"},
                             {"format", "onnx"},
                             {"license", "Apache-2.0"},
                             {"supported_execution_providers", {"cpu"}},
                             {"files", files},
                             {"input_contract", nlohmann::json::object()},
                             {"output_contract", nlohmann::json::object()},
                             {"preprocessor_contract", nlohmann::json::object()},
                             {"postprocessor_contract", nlohmann::json::object()}};
  write_text(root / "model.svpmodel.json", manifest.dump(2) + "\n");
  const std::string digest = svp::models::blake3_hex_for_model_bundle(root);
  manifest["bundle_blake3"] = std::string(kBlake3Prefix) + digest;
  manifest["model_bundle_id"] = model_id + "@1.0+blake3_" + digest.substr(0, 12);
  write_text(root / "model.svpmodel.json", manifest.dump(2) + "\n");
  return manifest;
}

// The unprefixed digest of the manifest's file with `role`.
inline std::string locked_digest(const nlohmann::json& manifest, std::string_view role) {
  for (const auto& file : manifest["files"]) {
    if (file["role"] == role) return file["blake3"].get<std::string>().substr(kBlake3Prefix.size());
  }
  throw std::runtime_error("no file with role " + std::string(role));
}

}  // namespace svp::builder::test
