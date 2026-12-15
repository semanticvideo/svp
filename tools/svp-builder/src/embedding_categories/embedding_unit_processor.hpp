#pragma once

// The processor record a producer unit of the package embedding join writes
// to provenance/processors.jsonl (RC2 §18.1). A unit describes only what it
// knows (EmbeddingUnitProcessor); the join adds what it knows: the models of
// the sets the unit's vectors are in, the files the unit's output is written
// to, and the join task.

#include "svp/vision/embedding_generation.hpp"

#include <nlohmann/json.hpp>

#include <set>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace svp::builder {

struct EmbeddingUnitProcessor {
  std::string id;
  std::string name;
  std::string version;
  // The package entries that hold exactly what the unit read (RC2 §18.1). A
  // vector it took from another unit in memory is named by the embedding
  // files the join commits it to.
  std::vector<std::string> input_refs;
  std::string runtime;
  std::string execution_provider;
  // The parameter set that fixes the unit's output.
  nlohmann::json parameters = nlohmann::json::object();
  // Fields of the unit's own the format requires it to record, added at the
  // top level of the record, such as the scene unit's empty windows.
  nlohmann::json fields = nlohmann::json::object();
};

// `sets` are the unit's produced sets and `output_refs` the entries its
// output is written to. A model used by several sets is named once, in set
// order.
[[nodiscard]] inline nlohmann::json embedding_unit_processor_record(
    const EmbeddingUnitProcessor& processor,
    std::span<const svp::vision::ProducedEmbeddingSet> sets,
    std::span<const std::string_view> output_refs, std::string_view task_id) {
  nlohmann::json record = processor.fields;
  std::set<std::string> bundles;
  nlohmann::json model_refs = nlohmann::json::array();
  nlohmann::json model_bundle_ids = nlohmann::json::array();
  for (const svp::vision::ProducedEmbeddingSet& set : sets) {
    if (bundles.insert(set.model_bundle_id).second) {
      model_refs.push_back(set.model_id);
      model_bundle_ids.push_back(set.model_bundle_id);
    }
  }
  record["id"] = processor.id;
  record["name"] = processor.name;
  record["version"] = processor.version;
  record["input_refs"] = processor.input_refs;
  record["output_refs"] = output_refs;
  record["model_refs"] = std::move(model_refs);
  record["model_bundle_ids"] = std::move(model_bundle_ids);
  record["parameters"] = processor.parameters;
  record["runtime"] = processor.runtime;
  record["execution_provider"] = processor.execution_provider;
  record["task_ids"] = nlohmann::json::array({task_id});
  record["cache_keys"] = nlohmann::json::array();
  return record;
}

}  // namespace svp::builder
