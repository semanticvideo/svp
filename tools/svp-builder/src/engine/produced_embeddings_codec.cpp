#include "engine/produced_embeddings_codec.hpp"

#include <bit>
#include <cstdint>
#include <cstring>
#include <stdexcept>
#include <string>

namespace svp::builder::engine {
namespace {

// The vector bytes are the host's float32 bytes; the format is little-endian.
static_assert(std::endian::native == std::endian::little,
              "produced embedding vectors are encoded as little-endian float32");
static_assert(sizeof(float) == 4, "produced embedding vectors are float32");

nlohmann::json set_to_json(const svp::vision::ProducedEmbeddingSet& set) {
  return {{"id", set.id},
          {"modality", set.modality},
          {"model_id", set.model_id},
          {"model_bundle_id", set.model_bundle_id},
          {"model_blake3", set.model_blake3},
          {"model_file_blake3", set.model_file_blake3},
          {"preprocessing_id", set.preprocessing_id},
          {"source_slug", set.source_slug},
          {"dimension", set.dimension}};
}

svp::vision::ProducedEmbeddingSet set_from_json(const nlohmann::json& value) {
  return {.id = value.at("id").get<std::string>(),
          .modality = value.at("modality").get<std::string>(),
          .model_id = value.at("model_id").get<std::string>(),
          .model_bundle_id = value.at("model_bundle_id").get<std::string>(),
          .model_blake3 = value.at("model_blake3").get<std::string>(),
          .model_file_blake3 = value.at("model_file_blake3").get<std::string>(),
          .preprocessing_id = value.at("preprocessing_id").get<std::string>(),
          .source_slug = value.at("source_slug").get<std::string>(),
          .dimension = value.at("dimension").get<std::uint32_t>()};
}

nlohmann::json row_to_json(const svp::vision::ProducedEmbedding& row) {
  return {{"source_id", row.source_id},
          {"set_id", row.set_id},
          {"input_kind", row.input_kind},
          {"input_ref", row.input_ref},
          {"source_order", row.source_order},
          {"start_us", row.start_us},
          {"end_us", row.end_us},
          {"sample_time_us", row.sample_time_us},
          {"source_frame_ref", row.source_frame_ref},
          {"dimension", row.vector.size()}};
}

}  // namespace

ProducedEmbeddingStates encode_produced_embeddings(
    const svp::vision::EmbeddingGenerationResult& produced) {
  ProducedEmbeddingStates states;
  nlohmann::json sets = nlohmann::json::array();
  for (const svp::vision::ProducedEmbeddingSet& set : produced.sets) {
    sets.push_back(set_to_json(set));
  }
  nlohmann::json rows = nlohmann::json::array();
  std::size_t floats = 0;
  for (const svp::vision::ProducedEmbedding& row : produced.embeddings) {
    rows.push_back(row_to_json(row));
    floats += row.vector.size();
  }
  states.metadata = {{"blocker", produced.blocker}, {"sets", sets}, {"rows", rows}};
  states.vectors.resize(floats * sizeof(float));
  std::size_t offset = 0;
  for (const svp::vision::ProducedEmbedding& row : produced.embeddings) {
    const std::size_t bytes = row.vector.size() * sizeof(float);
    if (bytes > 0) {
      std::memcpy(states.vectors.data() + offset, row.vector.data(), bytes);
    }
    offset += bytes;
  }
  return states;
}

svp::vision::EmbeddingGenerationResult decode_produced_embeddings(
    const nlohmann::json& metadata, std::span<const std::byte> vectors) {
  svp::vision::EmbeddingGenerationResult produced;
  std::size_t offset = 0;
  try {
    produced.blocker = metadata.at("blocker").get<std::string>();
    for (const nlohmann::json& set : metadata.at("sets")) {
      produced.sets.push_back(set_from_json(set));
    }
    for (const nlohmann::json& value : metadata.at("rows")) {
      svp::vision::ProducedEmbedding row{
          .source_id = value.at("source_id").get<std::string>(),
          .set_id = value.at("set_id").get<std::string>(),
          .input_kind = value.at("input_kind").get<std::string>(),
          .input_ref = value.at("input_ref").get<std::string>(),
          .source_order = value.at("source_order").get<std::uint64_t>(),
          .start_us = value.at("start_us").get<std::int64_t>(),
          .end_us = value.at("end_us").get<std::int64_t>(),
          .sample_time_us = value.at("sample_time_us").get<std::int64_t>(),
          .source_frame_ref = value.at("source_frame_ref").get<std::string>()};
      const std::size_t dimension = value.at("dimension").get<std::size_t>();
      const std::size_t bytes = dimension * sizeof(float);
      if (bytes / sizeof(float) != dimension || bytes > vectors.size() - offset) {
        throw std::runtime_error("produced embedding vectors are shorter than their rows");
      }
      row.vector.resize(dimension);
      if (bytes > 0) {
        std::memcpy(row.vector.data(), vectors.data() + offset, bytes);
      }
      offset += bytes;
      produced.embeddings.push_back(std::move(row));
    }
  } catch (const nlohmann::json::exception& error) {
    throw std::runtime_error(std::string("malformed produced embedding metadata: ") +
                             error.what());
  }
  if (offset != vectors.size()) {
    throw std::runtime_error("produced embedding vectors are longer than their rows");
  }
  return produced;
}

}  // namespace svp::builder::engine
