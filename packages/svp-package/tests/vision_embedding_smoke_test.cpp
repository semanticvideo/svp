// The vision embedding producer and the package's embedding block writer end
// to end over staged OCR records.
//
// Default: embeds real text observations with the nomic text model (needs
// SVP_MODEL_CACHE_ROOT) and commits them through the writer.
// --missing-region: an observation whose text region has no interval is
// reported as an error naming it, without any model.

#include "svp/package/embedding_block_writer.hpp"
#include "svp/package/embedding_vector_validity.hpp"
#include "svp/vision/embedding_generation.hpp"

#include "vision_embedding_commit.hpp"

#include "svp/blocks/block_payload.hpp"

#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <nlohmann/json.hpp>
#include <random>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace fs = std::filesystem;

namespace {

constexpr std::uint32_t kTextEmbeddingDimension = 768;

void require(bool condition, const std::string& message) {
  if (!condition) {
    throw std::runtime_error(message);
  }
}

class TemporaryStaging {
 public:
  explicit TemporaryStaging(const std::string& name)
      : path(fs::temp_directory_path() / (name + "-" + std::to_string(std::random_device{}()))) {
    fs::remove_all(path);
    fs::create_directories(path / "text");
  }
  ~TemporaryStaging() {
    std::error_code error;
    fs::remove_all(path, error);
  }
  fs::path path;
};

struct StagedObservation {
  std::string observation_id;
  std::string region_id;
  std::string text;
};

void write_observations(const fs::path& staging, const std::vector<StagedObservation>& observations) {
  std::ofstream out(staging / "text" / "text_observations.jsonl");
  for (const StagedObservation& observation : observations) {
    out << nlohmann::json{{"text_observation_id", observation.observation_id},
                          {"text_region_id", observation.region_id},
                          {"observation_type", "text_recognition"},
                          {"raw_text", observation.text},
                          {"normalized_text", observation.text}}
               .dump()
        << '\n';
  }
}

void write_regions(const fs::path& staging, const std::vector<nlohmann::json>& regions) {
  std::ofstream out(staging / "text" / "text_regions.jsonl");
  for (const nlohmann::json& region : regions) {
    out << region.dump() << '\n';
  }
}

nlohmann::json region(const std::string& id, std::int64_t start_us, std::int64_t end_us) {
  return {{"text_region_id", id}, {"start_us", start_us}, {"end_us", end_us}};
}

std::string read_text(const fs::path& path) {
  std::ifstream in(path, std::ios::binary);
  std::ostringstream text;
  text << in.rdbuf();
  return text.str();
}

int run_with_model() {
  const char* cache_env = std::getenv("SVP_MODEL_CACHE_ROOT");
  if (cache_env == nullptr || cache_env[0] == '\0') {
    std::cout << "Skipping: SVP_MODEL_CACHE_ROOT env var not set\n";
    return 0;
  }
  const fs::path model_cache(cache_env);
  if (!fs::exists(model_cache / "model_nomic_embed_text_v1_5")) {
    std::cout << "Skipping: model cache not found at " << model_cache << "\n";
    return 0;
  }

  const TemporaryStaging staging("svp-vision-embedding-smoke");
  const std::vector<StagedObservation> observations{
      {"text_obs_000001", "text_region_000001", "sale 9.99"},
      {"text_obs_000002", "text_region_000002", "welcome to our store"},
  };
  write_observations(staging.path, observations);
  // The second region was seen on one frame, so its interval is one instant.
  const std::vector<nlohmann::json> regions{region("text_region_000001", 40000, 120000),
                                            region("text_region_000002", 200000, 200000)};
  write_regions(staging.path, regions);

  svp::vision::EmbeddingGenerationOptions options;
  options.model_cache_root = model_cache;
  options.text_model_id = "model_nomic_embed_text_v1_5";
  options.execution_provider = "cpu";
  options.embedding_dim = kTextEmbeddingDimension;
  const svp::vision::EmbeddingGenerationResult produced =
      svp::vision::generate_embeddings(options, staging.path);
  require(produced.onnx_runtime_available && produced.embedding_model_available,
          "the runtime and the text model are available");
  require(produced.embedding_generation_run && produced.blocker.empty() &&
              !produced.missing_text_region.has_value(),
          "text embeddings are produced (" + produced.blocker + ")");
  require(!fs::exists(staging.path / "embeddings"), "the producer writes nothing");

  const svp::package::EmbeddingCommitSummary summary =
      svp::package::detail::commit_produced_embeddings(staging.path, produced);
  require(summary.embedding_count == observations.size() && summary.set_count == 1,
          "every observation is committed in one text set");

  const std::string blocks = read_text(staging.path / svp::package::kEmbeddingBlocksPath);
  std::istringstream index_lines(read_text(staging.path / svp::package::kEmbeddingIndexPath));
  std::string line;
  std::size_t position = 0;
  std::uint64_t expected_offset = 0;
  while (std::getline(index_lines, line)) {
    const nlohmann::json row = nlohmann::json::parse(line);
    const StagedObservation& observation = observations.at(position);
    const nlohmann::json& staged_region = regions.at(position);
    ++position;
    require(row.at("id") == "embed_" + observation.observation_id &&
                row.at("input_kind") == "text_observation" &&
                row.at("input_ref") == observation.region_id,
            "the row names its observation's region");
    require(row.at("start_us") == staged_region.at("start_us") &&
                row.at("end_us") == staged_region.at("end_us"),
            "the row carries its region's interval");
    require(row.at("block_offset") == expected_offset, "rows follow their blocks in order");
    expected_offset += row.at("block_length").get<std::uint64_t>();

    const std::uint64_t payload_offset = row.at("payload_offset").get<std::uint64_t>();
    const std::vector<std::byte> payload = svp::blocks::decompress_block_payload(
        reinterpret_cast<const std::byte*>(blocks.data()) + payload_offset,
        row.at("compressed_size").get<std::uint64_t>(),
        row.at("uncompressed_size").get<std::uint64_t>());
    std::vector<float> vector(payload.size() / sizeof(float));
    std::memcpy(vector.data(), payload.data(), payload.size());
    require(svp::package::check_embedding_vector(vector, kTextEmbeddingDimension).defect ==
                svp::package::EmbeddingVectorDefect::none,
            "the stored vector is a valid unit vector of the set's dimension");
  }
  require(position == observations.size(), "one row per observation");
  require(expected_offset == blocks.size(), "the block stream holds exactly the rows' blocks");

  const nlohmann::json sets =
      nlohmann::json::parse(read_text(staging.path / svp::package::kEmbeddingSetsPath)).at("sets");
  require(sets.size() == 1 && sets[0].at("modality") == "text" &&
              sets[0].at("dimension") == kTextEmbeddingDimension &&
              !sets[0].at("model_file_blake3").get<std::string>().empty(),
          "the text set records its model and dimension");
  std::cout << "text observations through the writer: PASS\n";
  return 0;
}

int run_missing_region() {
  const TemporaryStaging staging("svp-vision-embedding-missing-region");
  write_observations(staging.path, {{"text_obs_000001", "text_region_000001", "open"},
                                    {"text_obs_000002", "text_region_000002", "closed"},
                                    {"text_obs_000003", "text_region_000003", "exit"}});
  // Region 2 is absent and region 3 has no integer start.
  write_regions(staging.path, {region("text_region_000001", 0, 40000),
                               {{"text_region_id", "text_region_000003"},
                                {"start_us", "0"},
                                {"end_us", 40000}}});

  svp::vision::EmbeddingGenerationOptions options;
  // No model is needed: the records are checked before any model is loaded.
  options.model_cache_root = staging.path / "no-model-cache";
  options.text_model_id = "model_nomic_embed_text_v1_5";
  options.execution_provider = "cpu";
  options.embedding_dim = kTextEmbeddingDimension;
  const svp::vision::EmbeddingGenerationResult produced =
      svp::vision::generate_embeddings(options, staging.path);
  require(produced.onnx_runtime_available, "the runtime is available");
  require(produced.missing_text_region ==
              svp::vision::MissingTextRegion{.observation_id = "text_obs_000002",
                                             .region_id = "text_region_000002",
                                             .other_observation_count = 1},
          "the result names the first observation without a region interval, its region, and "
          "counts the other");
  require(!produced.blocker.empty(), "the stage reports a blocker");
  require(!produced.embedding_generation_run && produced.embeddings.empty() &&
              produced.sets.empty(),
          "no vectors are produced");
  require(produced.processor_provenance.at("status") == "error",
          "the processor records the error");
  std::cout << "missing text region: PASS\n";
  return 0;
}

}  // namespace

int main(int argc, char** argv) {
  try {
    if (argc > 1 && std::string_view(argv[1]) == "--missing-region") {
      return run_missing_region();
    }
    return run_with_model();
  } catch (const std::exception& error) {
    std::cerr << "FAIL: " << error.what() << "\n";
    return 1;
  }
}
