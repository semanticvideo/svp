// Tests of the reference model set parser's embedding contracts (SVP RC2
// Section 5.10). Each rejection case starts from the checked-in registry and
// changes one property, so the cases follow the shipped contracts.

#include "svp/models/error.hpp"
#include "svp/models/reference_model_set.hpp"

#include <cstdint>
#include <cstdlib>
#include <exception>
#include <fstream>
#include <functional>
#include <iostream>
#include <nlohmann/json.hpp>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>

namespace {

using Mutation = std::function<void(nlohmann::json&)>;

void expect(bool condition, std::string_view message) {
  if (!condition) {
    throw std::runtime_error(std::string(message));
  }
}

nlohmann::json load_registry(const char* path) {
  std::ifstream input(path);
  expect(static_cast<bool>(input), "reference model set is readable");
  nlohmann::json value;
  input >> value;
  return value;
}

nlohmann::json& model_entry(nlohmann::json& registry, std::string_view model_id) {
  for (auto& model : registry.at("models")) {
    if (model.at("model_id") == model_id) return model;
  }
  throw std::runtime_error("registry has no model " + std::string(model_id));
}

nlohmann::json& contract_entry(nlohmann::json& registry,
                               std::string_view preprocessing_id) {
  for (auto& model : registry.at("models")) {
    if (!model.contains("embedding_contracts")) continue;
    for (auto& contract : model.at("embedding_contracts")) {
      if (contract.at("preprocessing_id") == preprocessing_id) return contract;
    }
  }
  throw std::runtime_error("registry has no contract " +
                           std::string(preprocessing_id));
}

const svp::models::EmbeddingContract* find_contract(
    const svp::models::ReferenceModelSet& model_set,
    std::string_view preprocessing_id,
    const svp::models::ReferenceModel** owner) {
  for (const auto& model : model_set.models) {
    for (const auto& contract : model.embedding_contracts) {
      if (contract.preprocessing_id == preprocessing_id) {
        *owner = &model;
        return &contract;
      }
    }
  }
  return nullptr;
}

std::string role_digest(const svp::models::ReferenceModel& model,
                        const std::string& role) {
  for (const auto& file : model.required_files) {
    if (file.role == role) return file.blake3;
  }
  return {};
}

void expect_rejected(const nlohmann::json& base,
                     const Mutation& mutate,
                     std::string_view message) {
  nlohmann::json registry = base;
  mutate(registry);
  bool rejected = false;
  try {
    (void)svp::models::parse_reference_model_set(registry, "reference-model-set.json");
  } catch (const svp::models::ModelError& error) {
    rejected = error.code() == svp::models::ModelErrorCode::schema_error;
  }
  expect(rejected, message);
}

void test_checked_in_contracts_parse(const nlohmann::json& registry) {
  const auto model_set =
      svp::models::parse_reference_model_set(registry, "reference-model-set.json");

  // The set field names every contract the embedding categories use.
  const std::set<std::string> expected = {
      "nomic_text_v1_5_search_v1", "nomic_vision_v1_5_frame_stretch_v1",
      "nomic_vision_v1_5_crop_fit_v1", "sherpa_eres2net_pcm16k_v1"};
  std::set<std::string> found;
  for (const auto& model : model_set.models) {
    for (const auto& contract : model.embedding_contracts) {
      found.insert(contract.preprocessing_id);
      expect(!role_digest(model, contract.model_file_role).empty(),
             "every contract runs a file the model pins");
      expect(contract.output.dimension > 0, "every contract declares its dimension");
      expect(contract.postprocessing.at("steps").back() == "l2_normalize",
             "every contract ends with the L2 normalization it declares");
      expect(!contract.basis.empty(), "every contract records its basis");
    }
  }
  expect(found == expected, "the registry declares exactly the reference contracts");

  const svp::models::ReferenceModel* owner = nullptr;
  const auto* voice = find_contract(model_set, "sherpa_eres2net_pcm16k_v1", &owner);
  expect(voice != nullptr && owner->model_id == "model_sherpa_onnx_diarization",
         "the voice contract belongs to the diarization bundle");
  expect(voice->model_file_role == "embedding",
         "the voice contract runs the bundle's embedding file, not segmentation");
  expect(voice->input.at("minimum_content_samples").get<std::int64_t>() >
             voice->input.at("readiness_floor_samples").get<std::int64_t>(),
         "the content floor is above the extractor's readiness floor");

  const auto* text = find_contract(model_set, "nomic_text_v1_5_search_v1", &owner);
  expect(text != nullptr && text->modality == "text", "the text contract parses");
  const auto reserved = text->input.at("prefix_token_count").get<std::int64_t>() +
                        text->input.at("special_token_count").get<std::int64_t>();
  expect(reserved < text->input.at("max_sequence_tokens").get<std::int64_t>(),
         "overflow segments keep room for content tokens");

  const auto* crop = find_contract(model_set, "nomic_vision_v1_5_crop_fit_v1", &owner);
  const auto* frame =
      find_contract(model_set, "nomic_vision_v1_5_frame_stretch_v1", &owner);
  expect(crop != nullptr && frame != nullptr, "both vision contracts parse");
  expect(crop->input.contains("fill_rgb") && !frame->input.contains("fill_rgb"),
         "only the aspect-preserving crop contract declares a fill color");
  expect(crop->output.dimension == frame->output.dimension,
         "both vision contracts produce the same vector space size");
}

void test_models_without_contracts_still_parse(const nlohmann::json& registry) {
  const auto model_set =
      svp::models::parse_reference_model_set(registry, "reference-model-set.json");
  bool found_model_without_contracts = false;
  for (const auto& model : model_set.models) {
    if (model.model_id == "model_depth_anything_v2_small") {
      found_model_without_contracts = model.embedding_contracts.empty();
    }
  }
  expect(found_model_without_contracts,
         "a model without embedding_contracts parses with none");
}

void test_contract_rejections(const nlohmann::json& registry) {
  expect_rejected(registry, [](nlohmann::json& value) {
    contract_entry(value, "nomic_text_v1_5_search_v1")["pooling"] = "cls";
  }, "an unknown contract property is rejected");

  expect_rejected(registry, [](nlohmann::json& value) {
    contract_entry(value, "nomic_text_v1_5_search_v1")["input"]["max_tokens"] = 512;
  }, "an unknown text input property is rejected");

  expect_rejected(registry, [](nlohmann::json& value) {
    contract_entry(value, "sherpa_eres2net_pcm16k_v1")["input"].erase(
        "minimum_content_samples");
  }, "a missing voice input property is rejected");

  expect_rejected(registry, [](nlohmann::json& value) {
    contract_entry(value, "sherpa_eres2net_pcm16k_v1")["input"]
                  ["minimum_content_samples"] = 0;
  }, "a non-positive voice content floor is rejected");

  expect_rejected(registry, [](nlohmann::json& value) {
    contract_entry(value, "sherpa_eres2net_pcm16k_v1")["model_file_role"] =
        "speaker_model";
  }, "a contract file role that the model does not pin is rejected");

  expect_rejected(registry, [](nlohmann::json& value) {
    contract_entry(value, "nomic_text_v1_5_search_v1")["input"]
                  ["vocabulary_file_role"] = "vocab";
  }, "a text vocabulary role that the model does not pin is rejected");

  expect_rejected(registry, [](nlohmann::json& value) {
    contract_entry(value, "nomic_text_v1_5_search_v1")["input"]
                  ["max_sequence_tokens"] = 6;
  }, "a text contract with no content token room is rejected");

  expect_rejected(registry, [](nlohmann::json& value) {
    contract_entry(value, "nomic_text_v1_5_search_v1")["preprocessing_id"] =
        "nomic_text_search";
  }, "an unversioned preprocessing_id is rejected");

  expect_rejected(registry, [](nlohmann::json& value) {
    auto duplicate = contract_entry(value, "nomic_text_v1_5_search_v1");
    model_entry(value, "model_nomic_embed_vision_v1_5")["embedding_contracts"]
        .push_back(duplicate);
  }, "a preprocessing_id declared twice in the set is rejected");

  expect_rejected(registry, [](nlohmann::json& value) {
    contract_entry(value, "nomic_vision_v1_5_frame_stretch_v1")["modality"] = "audio";
  }, "an unknown modality is rejected");

  expect_rejected(registry, [](nlohmann::json& value) {
    contract_entry(value, "nomic_vision_v1_5_frame_stretch_v1")["output"]
                  ["normalization"] = "none";
  }, "a contract output without L2 normalization is rejected");

  expect_rejected(registry, [](nlohmann::json& value) {
    contract_entry(value, "nomic_vision_v1_5_frame_stretch_v1")["output"]["dtype"] =
        "float16";
  }, "a contract output other than float32 is rejected");

  expect_rejected(registry, [](nlohmann::json& value) {
    contract_entry(value, "nomic_vision_v1_5_frame_stretch_v1")["output"]
                  ["dimension"] = 0;
  }, "a zero output dimension is rejected");

  expect_rejected(registry, [](nlohmann::json& value) {
    contract_entry(value, "sherpa_eres2net_pcm16k_v1")["postprocessing"]["steps"] =
        nlohmann::json::array({"l2_normalize", "mean_center"});
  }, "postprocessing that does not end with l2_normalize is rejected");

  expect_rejected(registry, [](nlohmann::json& value) {
    contract_entry(value, "nomic_vision_v1_5_crop_fit_v1")["input"].erase("fill_rgb");
  }, "an aspect-preserving vision contract without a fill color is rejected");

  expect_rejected(registry, [](nlohmann::json& value) {
    contract_entry(value, "nomic_vision_v1_5_frame_stretch_v1")["input"]["fill_rgb"] =
        nlohmann::json::array({0, 0, 0});
  }, "a fill color on a stretch contract is rejected");

  expect_rejected(registry, [](nlohmann::json& value) {
    contract_entry(value, "nomic_vision_v1_5_crop_fit_v1")["input"]["fill_rgb"] =
        nlohmann::json::array({123, 117, 256});
  }, "a fill color outside 8-bit range is rejected");

  expect_rejected(registry, [](nlohmann::json& value) {
    contract_entry(value, "nomic_vision_v1_5_crop_fit_v1").erase("basis");
  }, "a contract without its recorded basis is rejected");

  expect_rejected(registry, [](nlohmann::json& value) {
    contract_entry(value, "nomic_vision_v1_5_frame_stretch_v1")["input"]
                  ["channel_mean"] = nlohmann::json::array({0.48, 0.45});
  }, "a channel mean without three values is rejected");

  expect_rejected(registry, [](nlohmann::json& value) {
    contract_entry(value, "nomic_vision_v1_5_crop_fit_v1")["input"]["channel_mean"] =
        nlohmann::json::array({0.48, "0.45", 0.40});
  }, "a non-numeric channel mean is rejected");

  expect_rejected(registry, [](nlohmann::json& value) {
    contract_entry(value, "nomic_vision_v1_5_frame_stretch_v1")["input"]
                  ["channel_std"] = nlohmann::json::array({0.26, 0.0, 0.27});
  }, "a zero channel standard deviation is rejected");

  expect_rejected(registry, [](nlohmann::json& value) {
    contract_entry(value, "nomic_vision_v1_5_crop_fit_v1")["input"]["channel_std"] =
        nlohmann::json::array({0.26, 0.26, -0.27});
  }, "a negative channel standard deviation is rejected");

  expect_rejected(registry, [](nlohmann::json& value) {
    contract_entry(value, "nomic_text_v1_5_search_v1")["input"]["lowercase"] = "true";
  }, "a text normalizer switch that is not a boolean is rejected");

  expect_rejected(registry, [](nlohmann::json& value) {
    contract_entry(value, "nomic_text_v1_5_search_v1")["input"]["document_prefix"] = "";
  }, "an empty document prefix is rejected");

  expect_rejected(registry, [](nlohmann::json& value) {
    auto& input = contract_entry(value, "nomic_text_v1_5_search_v1")["input"];
    input["query_prefix"] = input["document_prefix"];
  }, "identical document and query prefixes are rejected");

  expect_rejected(registry, [](nlohmann::json& value) {
    contract_entry(value, "nomic_text_v1_5_search_v1")["input"]["word_length_unit"] =
        "utf8_byte";
  }, "a word length unit other than Unicode characters is rejected");

  expect_rejected(registry, [](nlohmann::json& value) {
    contract_entry(value, "nomic_text_v1_5_search_v1")["input"]["overflow"] =
        "truncate";
  }, "an overflow rule the text embedder does not implement is rejected");

  expect_rejected(registry, [](nlohmann::json& value) {
    contract_entry(value, "nomic_text_v1_5_search_v1")["postprocessing"]["mean_pool_mask_floor"] = 0;
  }, "a zero pooling mask floor is rejected");

  expect_rejected(registry, [](nlohmann::json& value) {
    contract_entry(value, "nomic_text_v1_5_search_v1")["postprocessing"]["layer_norm_eps"] = -1e-05;
  }, "a negative layer normalization epsilon is rejected");

  expect_rejected(registry, [](nlohmann::json& value) {
    contract_entry(value, "nomic_text_v1_5_search_v1")["postprocessing"]["l2_eps"] = "1e-12";
  }, "a non-numeric L2 epsilon is rejected");

  expect_rejected(registry, [](nlohmann::json& value) {
    contract_entry(value, "nomic_text_v1_5_search_v1")["input"]["tokenizer"] = "sentencepiece";
  }, "an unknown tokenizer is rejected");

  expect_rejected(registry, [](nlohmann::json& value) {
    contract_entry(value, "nomic_text_v1_5_search_v1")["input"]["token_type_ids"] = "alternating";
  }, "an unknown token type ID rule is rejected");

  expect_rejected(registry, [](nlohmann::json& value) {
    contract_entry(value, "nomic_vision_v1_5_frame_stretch_v1")["input"]["interpolation"] = "bicubic";
  }, "an unknown interpolation is rejected");

  expect_rejected(registry, [](nlohmann::json& value) {
    contract_entry(value, "nomic_vision_v1_5_frame_stretch_v1")["input"]["layout"] = "nhwc";
  }, "an unknown tensor layout is rejected");

  expect_rejected(registry, [](nlohmann::json& value) {
    contract_entry(value, "nomic_vision_v1_5_crop_fit_v1")["input"]["color_space"] = "display_p3";
  }, "an unknown color space is rejected");

  expect_rejected(registry, [](nlohmann::json& value) {
    contract_entry(value, "nomic_vision_v1_5_frame_stretch_v1")["input"]["resize"] = "center_crop";
  }, "an unknown resize is rejected");

  expect_rejected(registry, [](nlohmann::json& value) {
    contract_entry(value, "sherpa_eres2net_pcm16k_v1")["input"]["sample_format"] = "int16";
  }, "an unknown voice sample format is rejected");

  expect_rejected(registry, [](nlohmann::json& value) {
    contract_entry(value, "sherpa_eres2net_pcm16k_v1")["input"]["feature_front_end"] = "kaldi_fbank";
  }, "an unknown voice feature front end is rejected");

  expect_rejected(registry, [](nlohmann::json& value) {
    auto& input = contract_entry(value, "sherpa_eres2net_pcm16k_v1")["input"];
    input["readiness_floor_samples"] =
        input["minimum_content_samples"].get<std::int64_t>() + 1;
  }, "a voice readiness floor above the content minimum is rejected");

  expect_rejected(registry, [](nlohmann::json& value) {
    model_entry(value, "model_nomic_embed_text_v1_5")["embedding_contracts"] =
        nlohmann::json::array();
  }, "an empty embedding_contracts array is rejected");
}

}  // namespace

int main(int argc, char** argv) {
  if (argc != 2) {
    std::cerr << "usage: svp-models-reference-model-set-tests "
                 "<reference-model-set.json>\n";
    return EXIT_FAILURE;
  }
  try {
    const auto registry = load_registry(argv[1]);
    test_checked_in_contracts_parse(registry);
    test_models_without_contracts_still_parse(registry);
    test_contract_rejections(registry);
  } catch (const std::exception& error) {
    std::cerr << "FAILED: " << error.what() << '\n';
    return EXIT_FAILURE;
  }
  std::cout << "svp-models-reference-model-set-tests passed\n";
  return EXIT_SUCCESS;
}
