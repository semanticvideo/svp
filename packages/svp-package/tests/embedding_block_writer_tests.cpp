#include "svp/package/embedding_block_writer.hpp"
#include "svp/package/embedding_input_kind.hpp"
#include "svp/package/embedding_record_id.hpp"
#include "svp/package/embedding_vector_validity.hpp"

#include "vision_embedding_commit.hpp"

#include "svp/blocks/block_payload.hpp"
#include "svp/blocks/block_stream.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <nlohmann/json.hpp>
#include <random>
#include <set>
#include <span>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace fs = std::filesystem;
using svp::package::EmbeddingBlockWriter;
using svp::package::EmbeddingInputKind;
using svp::package::EmbeddingInterval;
using svp::package::EmbeddingRow;
using svp::package::EmbeddingSample;
using svp::package::EmbeddingSetDescriptor;
using svp::package::embedding_record_id;
using svp::package::EmbeddingVectorDefect;
using svp::package::EmbeddingWriteError;

namespace {

void require(bool condition, const std::string& message) {
  if (!condition) {
    throw std::runtime_error(message);
  }
}

class TemporaryDirectory {
 public:
  explicit TemporaryDirectory(const std::string& name)
      : path(fs::temp_directory_path() / (name + "-" + std::to_string(std::random_device{}()))) {
    fs::remove_all(path);
    fs::create_directories(path);
  }
  ~TemporaryDirectory() {
    std::error_code error;
    fs::remove_all(path, error);
  }
  fs::path path;
};

std::string read_text(const fs::path& path) {
  std::ifstream in(path, std::ios::binary);
  std::ostringstream text;
  text << in.rdbuf();
  return text.str();
}

std::vector<nlohmann::json> read_index(const fs::path& staging) {
  std::vector<nlohmann::json> rows;
  std::istringstream lines(read_text(staging / svp::package::kEmbeddingIndexPath));
  std::string line;
  while (std::getline(lines, line)) {
    rows.push_back(nlohmann::json::parse(line));
  }
  return rows;
}

std::string hex(const std::array<std::uint8_t, 32>& digest) {
  std::ostringstream text;
  for (const std::uint8_t byte : digest) {
    text << "0123456789abcdef"[byte >> 4U] << "0123456789abcdef"[byte & 0x0FU];
  }
  return text.str();
}

// A unit vector of `dimension` floats from a fixed seed.
std::vector<float> unit_vector(std::uint32_t dimension, std::uint32_t seed) {
  std::mt19937 generator(seed);
  std::uniform_real_distribution<float> component(-1.0F, 1.0F);
  std::vector<float> vector(dimension);
  double norm_squared = 0.0;
  for (float& value : vector) {
    value = component(generator);
    norm_squared += static_cast<double>(value) * value;
  }
  const auto inverse = static_cast<float>(1.0 / std::sqrt(norm_squared));
  for (float& value : vector) {
    value *= inverse;
  }
  return vector;
}

EmbeddingSetDescriptor set_of(const std::string& id, std::uint32_t dimension) {
  return {.id = id,
          .modality = id + "_modality",
          .model_id = "model_" + id,
          .model_bundle_id = "model_" + id + "@bundle",
          .model_blake3 = std::string(64, 'a'),
          .model_file_blake3 = std::string(64, 'b'),
          .preprocessing_id = "preprocess_" + id + "_v1",
          .dimension = dimension};
}

struct TestRow {
  EmbeddingRow row;
  std::vector<float> vector;
};

std::int64_t us(std::uint64_t value) { return static_cast<std::int64_t>(value); }

// Rows of five kinds over three 768-dimension sets and a 512-dimension set,
// added out of canonical kind order: interval rows (some on one instant),
// point rows, locators, and source orders whose ID byte order disagrees.
std::vector<TestRow> mixed_rows() {
  std::vector<TestRow> rows;
  std::uint32_t seed = 1;
  for (std::uint64_t order = 0; order < 4; ++order) {
    const std::string speaker = "speaker_" + std::to_string(order);
    rows.push_back({{.id = embedding_record_id(EmbeddingInputKind::speaker_voice, speaker),
                     .set_id = "voice",
                     .input_kind = EmbeddingInputKind::speaker_voice,
                     .input_ref = speaker,
                     .source_order = order,
                     .time = EmbeddingInterval{.start_us = 500000 * us(order),
                                               .end_us = 500000 * us(order) + 250000}},
                    unit_vector(512, seed++)});
  }
  for (std::uint64_t order = 0; order < 12; ++order) {
    // Odd regions sit on one instant, even regions span time.
    rows.push_back({{.id = "embed_text_obs_" + std::to_string(order),
                     .set_id = "text",
                     .input_kind = EmbeddingInputKind::text_observation,
                     .input_ref = "text_region_" + std::to_string(order),
                     .source_order = order,
                     .time = EmbeddingInterval{.start_us = 1000 * us(order),
                                               .end_us = 1000 * us(order) + 500 * us(1 - order % 2)}},
                    unit_vector(768, seed++)});
  }
  for (std::uint64_t order = 0; order < 5; ++order) {
    const std::string shot = "shot_" + std::to_string(order);
    rows.push_back({{.id = embedding_record_id(EmbeddingInputKind::shot_keyframe, shot),
                     .set_id = "vision",
                     .input_kind = EmbeddingInputKind::shot_keyframe,
                     .input_ref = shot,
                     .source_order = order,
                     .time = EmbeddingSample{.sample_time_us = 1000 * us(order),
                                             .source_frame_ref = "frame_" + std::to_string(order)}},
                    unit_vector(768, seed++)});
  }
  for (std::uint64_t order = 0; order < 2; ++order) {
    const std::string entity = "entity_" + std::to_string(order);
    rows.push_back({{.id = embedding_record_id(EmbeddingInputKind::entity_primary_crop, entity),
                     .set_id = "crop",
                     .input_kind = EmbeddingInputKind::entity_primary_crop,
                     .input_ref = entity,
                     .source_order = order,
                     .time = EmbeddingSample{.sample_time_us = 7000 * us(order),
                                             .source_frame_ref = "frame_" + std::to_string(order)},
                     .locators = {{"source_evidence_kind", "spatial_region"},
                                  {"source_evidence_ref", "region_" + std::to_string(order)},
                                  {"crop_box_px", {10, 20, 110, 220 + order}},
                                  {"sampling_policy_id", "entity_primary_crop_v1"}}},
                    unit_vector(768, seed++)});
  }
  for (std::uint64_t order = 0; order < 3; ++order) {
    const std::string chunk = "chunk_" + std::to_string(order * 224) + "_" +
                              std::to_string(order * 224 + 255);
    rows.push_back({{.id = embedding_record_id(EmbeddingInputKind::transcript_chunk, chunk),
                     .set_id = "text",
                     .input_kind = EmbeddingInputKind::transcript_chunk,
                     .input_ref = chunk,
                     .source_order = order,
                     .time = EmbeddingInterval{.start_us = 90000 * us(order),
                                               .end_us = 90000 * us(order) + 100000}},
                    unit_vector(768, seed++)});
  }
  return rows;
}

constexpr std::size_t kMixedSetCount = 4;

void write_rows(const fs::path& staging, const std::vector<TestRow>& rows) {
  EmbeddingBlockWriter writer(staging);
  // Sets are declared in an order unrelated to their rows.
  writer.declare_set(set_of("voice", 512));
  writer.declare_set(set_of("crop", 768));
  writer.declare_set(set_of("vision", 768));
  writer.declare_set(set_of("text", 768));
  for (const TestRow& row : rows) {
    writer.add(row.row, row.vector);
  }
  const svp::package::EmbeddingCommitSummary summary = writer.commit();
  require(summary.embedding_count == rows.size(), "every row is committed");
  require(summary.set_count == kMixedSetCount, "every used set is committed");
}

std::vector<std::byte> read_bytes(const fs::path& path) {
  const std::string text = read_text(path);
  return {reinterpret_cast<const std::byte*>(text.data()),
          reinterpret_cast<const std::byte*>(text.data()) + text.size()};
}

void test_round_trip_mixed_dimensions() {
  const TemporaryDirectory staging("svp-embedding-writer-round-trip");
  const std::vector<TestRow> rows = mixed_rows();
  write_rows(staging.path, rows);

  const std::vector<std::byte> stream = read_bytes(staging.path / svp::package::kEmbeddingBlocksPath);
  svp::blocks::ParseOptions options;
  options.required_block_type = svp::blocks::BlockType::embedding;
  std::size_t position = 0;
  const svp::blocks::ParseResult parsed = svp::blocks::parse_block_stream(
      stream.size(), options, [&](std::byte* output, std::size_t count, std::string& error) {
        if (position + count > stream.size()) {
          error = "short read";
          return false;
        }
        std::memcpy(output, stream.data() + position, count);
        position += count;
        return true;
      });
  require(parsed.issues.empty(), "the block stream parses without issues");
  require(parsed.blocks.size() == rows.size(), "one block per row");

  const std::vector<nlohmann::json> index = read_index(staging.path);
  require(index.size() == rows.size(), "one index row per vector");
  for (std::size_t position_in_index = 0; position_in_index < index.size(); ++position_in_index) {
    const nlohmann::json& record = index[position_in_index];
    const svp::blocks::BlockHeaderV1& header = parsed.blocks[position_in_index];
    const auto source = std::find_if(rows.begin(), rows.end(), [&](const TestRow& row) {
      return row.row.id == record.at("id").get<std::string>();
    });
    require(source != rows.end(), "every index row is a written row");
    const std::uint32_t dimension = record.at("dimension").get<std::uint32_t>();

    require(record.at("vector_index") == 0, "vector_index is the slot inside a one-vector block");
    require(record.at("block_offset").get<std::uint64_t>() == header.offset,
            "block_offset locates the row's block");
    require(record.at("payload_offset").get<std::uint64_t>() ==
                header.offset + svp::blocks::kBlockHeaderSize,
            "payload_offset follows the header");
    require(record.at("block_length").get<std::uint64_t>() ==
                svp::blocks::kBlockHeaderSize + header.compressed_size,
            "block_length covers header and payload");
    require(record.at("block_blake3") == hex(header.header_blake3),
            "block_blake3 is the header digest");
    require(record.at("payload_blake3") == hex(header.payload_blake3),
            "payload_blake3 is the payload digest");
    require(record.at("block_blake3") != record.at("payload_blake3"),
            "header and payload digests stay distinct");
    require(header.extent_0 == 1 && header.extent_1 == dimension && header.extent_2 == 1,
            "the header declares one vector of the set's dimension");
    require(record.at("dim") == dimension && dimension == source->vector.size(),
            "dim and dimension carry the set's dimension");
    require(record.at("input_ref") == source->row.input_ref, "input_ref is preserved");
    require(record.at("input_kind") ==
                svp::package::embedding_input_kind_name(source->row.input_kind),
            "input_kind is the row's kind");
    const EmbeddingSetDescriptor set = set_of(source->row.set_id, dimension);
    require(record.at("model_id") == set.model_id && record.at("model_bundle_id") == set.model_bundle_id &&
                record.at("model_blake3") == set.model_blake3 && record.at("normalization") == "l2",
            "each row carries its set's model identity and normalization");
    for (const auto& [key, value] : source->row.locators) {
      require(record.at(key) == value, "locators are written into the row");
    }

    require(svp::package::embedding_input_kind_is_point(source->row.input_kind) ==
                std::holds_alternative<EmbeddingSample>(source->row.time),
            "the fixture gives point kinds samples and interval kinds intervals");
    if (const auto* interval = std::get_if<EmbeddingInterval>(&source->row.time)) {
      require(record.at("start_us") == interval->start_us &&
                  record.at("end_us") == interval->end_us &&
                  !record.contains("sample_time_us") && !record.contains("source_frame_ref"),
              "an interval row carries its interval and no sample");
      if (interval->end_us > interval->start_us) {
        require(header.start_us == interval->start_us && header.end_us == interval->end_us,
                "an interval row's header carries the interval");
      } else {
        require(header.start_us == -1 && header.end_us == -1,
                "an interval on one instant uses the absent-time header sentinel");
      }
    } else {
      const auto& sample = std::get<EmbeddingSample>(source->row.time);
      require(record.at("sample_time_us") == sample.sample_time_us &&
                  record.at("source_frame_ref") == sample.source_frame_ref &&
                  !record.contains("start_us") && !record.contains("end_us"),
              "a point row carries its sample and no interval");
      require(header.start_us == -1 && header.end_us == -1,
              "a point row uses the absent-time header sentinel");
    }

    const std::vector<std::byte> payload = svp::blocks::decompress_block_payload(
        stream.data() + header.offset + svp::blocks::kBlockHeaderSize, header.compressed_size,
        header.uncompressed_size);
    require(payload.size() == source->vector.size() * sizeof(float) &&
                std::memcmp(payload.data(), source->vector.data(), payload.size()) == 0,
            "the decoded vector is bit-identical to the written vector");
  }

  const nlohmann::json sets =
      nlohmann::json::parse(read_text(staging.path / svp::package::kEmbeddingSetsPath)).at("sets");
  require(sets.size() == kMixedSetCount, "every used set is written");
  // Sets follow the canonical order of their first row.
  require(sets[0].at("id") == "text" && sets[1].at("id") == "vision" && sets[2].at("id") == "crop" &&
              sets[3].at("id") == "voice",
          "sets follow their first row's canonical position");
  for (const nlohmann::json& set : sets) {
    const EmbeddingSetDescriptor expected =
        set_of(set.at("id").get<std::string>(), set.at("dimension").get<std::uint32_t>());
    require(set.at("model_bundle_id") == expected.model_bundle_id &&
                set.at("model_file_blake3") == expected.model_file_blake3 &&
                set.at("preprocessing_id") == expected.preprocessing_id &&
                set.at("normalization") == "l2" && set.at("normalized") == true &&
                set.at("dtype") == "float32" && set.at("modality") == expected.modality &&
                set.at("model_blake3") == expected.model_blake3,
            "the set record carries the descriptor's identity");
  }
  require(sets[3].at("dimension") == 512 && sets[0].at("dimension") == 768,
          "each set keeps its own dimension");
  require(!fs::exists(staging.path / (std::string(svp::package::kEmbeddingBlocksPath) + ".spool")),
          "commit removes the scratch file");
  std::cout << "round trip with mixed dimensions: PASS\n";
}

void test_canonical_order_independent_of_add_order() {
  const std::vector<TestRow> rows = mixed_rows();
  const TemporaryDirectory reference("svp-embedding-writer-order-reference");
  write_rows(reference.path, rows);
  const std::string reference_blocks =
      read_text(reference.path / svp::package::kEmbeddingBlocksPath);
  const std::string reference_index = read_text(reference.path / svp::package::kEmbeddingIndexPath);
  const std::string reference_sets = read_text(reference.path / svp::package::kEmbeddingSetsPath);

  // Canonical order: kind, then source order, then ID.
  const std::vector<nlohmann::json> index = read_index(reference.path);
  for (std::size_t position = 1; position < index.size(); ++position) {
    const auto previous_kind = svp::package::parse_embedding_input_kind(
        index[position - 1].at("input_kind").get<std::string>());
    const auto kind =
        svp::package::parse_embedding_input_kind(index[position].at("input_kind").get<std::string>());
    require(previous_kind <= kind, "rows are grouped by kind in canonical kind order");
  }
  require(index.front().at("input_kind") == "transcript_chunk" &&
              index.back().at("input_kind") == "speaker_voice",
          "transcript chunks come first and voice rows last");
  std::size_t text_position = 0;
  for (const nlohmann::json& record : index) {
    if (record.at("input_kind") == "text_observation") {
      require(record.at("id") == "embed_text_obs_" + std::to_string(text_position++),
              "rows of a kind follow source order, not ID byte order");
    }
  }

  for (const std::uint32_t seed : {7U, 19U, 1234U, 98765U}) {
    std::vector<TestRow> shuffled = rows;
    std::shuffle(shuffled.begin(), shuffled.end(), std::mt19937(seed));
    const TemporaryDirectory staging("svp-embedding-writer-order");
    write_rows(staging.path, shuffled);
    require(read_text(staging.path / svp::package::kEmbeddingBlocksPath) == reference_blocks &&
                read_text(staging.path / svp::package::kEmbeddingIndexPath) == reference_index &&
                read_text(staging.path / svp::package::kEmbeddingSetsPath) == reference_sets,
            "shuffled add order writes identical files");
  }

  // Equal source orders fall back to ID byte order.
  const TemporaryDirectory tied("svp-embedding-writer-order-tie");
  {
    EmbeddingBlockWriter writer(tied.path);
    writer.declare_set(set_of("text", 768));
    writer.add({.id = "embed_text_obs_b", .set_id = "text", .input_ref = "text_region_b",
                .source_order = 3},
               unit_vector(768, 1));
    writer.add({.id = "embed_text_obs_a", .set_id = "text", .input_ref = "text_region_a",
                .source_order = 3},
               unit_vector(768, 2));
    (void)writer.commit();
  }
  const std::vector<nlohmann::json> tied_index = read_index(tied.path);
  require(tied_index[0].at("id") == "embed_text_obs_a" &&
              tied_index[1].at("id") == "embed_text_obs_b",
          "tied source orders are ordered by ID");
  std::cout << "canonical order independent of add order: PASS\n";
}

void test_vector_validity() {
  using svp::package::check_embedding_vector;
  using svp::package::embedding_unit_norm_tolerance;
  for (const std::uint32_t dimension : {1U, 512U, 768U, 8192U}) {
    const double tolerance = embedding_unit_norm_tolerance(dimension);
    const std::vector<float> unit = unit_vector(dimension, dimension);
    require(check_embedding_vector(unit, dimension).defect == EmbeddingVectorDefect::none,
            "a float32-normalized vector is accepted");
    const auto scaled = [&](double factor) {
      std::vector<float> vector = unit;
      for (float& value : vector) value = static_cast<float>(value * factor);
      return vector;
    };
    require(check_embedding_vector(scaled(1.0 + tolerance / 2), dimension).defect ==
                EmbeddingVectorDefect::none,
            "a norm inside the tolerance is accepted");
    require(check_embedding_vector(scaled(1.0 - tolerance * 2), dimension).defect ==
                EmbeddingVectorDefect::not_unit_norm,
            "a norm below the tolerance is rejected");
    require(check_embedding_vector(scaled(1.0 + tolerance * 2), dimension).defect ==
                EmbeddingVectorDefect::not_unit_norm,
            "a norm above the tolerance is rejected");
    require(check_embedding_vector(std::vector<float>(dimension, 0.0F), dimension).defect ==
                EmbeddingVectorDefect::zero_norm,
            "an all-zero vector is a zero-norm vector");
    std::vector<float> nan_vector = unit;
    nan_vector[dimension - 1] = std::numeric_limits<float>::quiet_NaN();
    require(check_embedding_vector(nan_vector, dimension).defect == EmbeddingVectorDefect::non_finite,
            "NaN is rejected");
    std::vector<float> inf_vector = unit;
    inf_vector[0] = std::numeric_limits<float>::infinity();
    require(check_embedding_vector(inf_vector, dimension).defect == EmbeddingVectorDefect::non_finite,
            "infinity is rejected");
    require(check_embedding_vector(unit, dimension + 1).defect ==
                EmbeddingVectorDefect::wrong_dimension,
            "a vector of another dimension is rejected");
  }
  require(check_embedding_vector({}, 0).defect == EmbeddingVectorDefect::wrong_dimension,
          "a zero declared dimension is rejected");

  // The bound itself, exactly: a vector with one nonzero component c has norm
  // |c| with no rounding, and 1 +- d x 2^-24 is a float32 near 1 for the
  // reference dimensions, as is the next float32 beyond it.
  require(embedding_unit_norm_tolerance(768) == 4.57763671875e-5 &&
              embedding_unit_norm_tolerance(512) == 3.0517578125e-5,
          "the tolerance is d x 2^-24");
  for (const std::uint32_t dimension : {512U, 768U}) {
    const double tolerance = embedding_unit_norm_tolerance(dimension);
    const auto single = [&](double component) {
      std::vector<float> vector(dimension, 0.0F);
      vector[dimension / 2] = static_cast<float>(component);
      require(static_cast<double>(vector[dimension / 2]) == component,
              "the component is exactly representable");
      return check_embedding_vector(vector, dimension);
    };
    const double above_one_step = std::nextafter(1.0F, 2.0F) - 1.0F;  // 2^-23
    const double below_one_step = 1.0F - std::nextafter(1.0F, 0.0F);  // 2^-24
    const auto at_upper = single(1.0 + tolerance);
    require(at_upper.defect == EmbeddingVectorDefect::none && at_upper.norm - 1.0 == tolerance,
            "a norm exactly at the upper bound is accepted");
    require(single(1.0 + tolerance + above_one_step).defect == EmbeddingVectorDefect::not_unit_norm,
            "a norm one float32 step past the upper bound is rejected");
    const auto at_lower = single(1.0 - tolerance);
    require(at_lower.defect == EmbeddingVectorDefect::none && 1.0 - at_lower.norm == tolerance,
            "a norm exactly at the lower bound is accepted");
    require(single(1.0 - tolerance - below_one_step).defect == EmbeddingVectorDefect::not_unit_norm,
            "a norm one float32 step past the lower bound is rejected");
  }
  std::cout << "vector validity: PASS\n";
}

template <typename Action>
bool rejects(Action action) {
  try {
    action();
  } catch (const EmbeddingWriteError&) {
    return true;
  }
  return false;
}

void test_writer_rejections() {
  const TemporaryDirectory staging("svp-embedding-writer-rejections");
  EmbeddingBlockWriter writer(staging.path);
  writer.declare_set(set_of("text", 768));
  writer.declare_set(set_of("text", 768));  // the same descriptor again is fine
  EmbeddingSetDescriptor changed = set_of("text", 768);
  changed.model_blake3 = std::string(64, 'c');
  require(rejects([&] { writer.declare_set(changed); }), "a conflicting set is rejected");
  EmbeddingSetDescriptor unnormalized = set_of("raw", 768);
  unnormalized.normalization = "none";
  require(rejects([&] { writer.declare_set(unnormalized); }), "a non-l2 set is rejected");
  EmbeddingSetDescriptor no_file = set_of("nofile", 768);
  no_file.model_file_blake3.clear();
  require(rejects([&] { writer.declare_set(no_file); }), "a set without its model file is rejected");
  require(rejects([&] { writer.declare_set(set_of("zero", 0)); }), "a zero dimension is rejected");

  writer.declare_set(set_of("vision", 768));
  const std::vector<float> good = unit_vector(768, 3);
  const EmbeddingRow text_row{.id = "embed_text_obs_1", .set_id = "text",
                              .input_ref = "text_region_1",
                              .time = EmbeddingInterval{.start_us = 0, .end_us = 10}};
  const EmbeddingRow shot_row{.id = "embed_keyframe_shot_1", .set_id = "vision",
                              .input_kind = EmbeddingInputKind::shot_keyframe,
                              .input_ref = "shot_1",
                              .time = EmbeddingSample{.sample_time_us = 0,
                                                      .source_frame_ref = "frame_1"}};
  writer.add(text_row, good);
  writer.add(shot_row, good);
  const auto rejects_text = [&](auto change) {
    EmbeddingRow row = text_row;
    row.id = "embed_text_obs_9";
    change(row);
    return rejects([&] { writer.add(row, good); });
  };
  const auto rejects_shot = [&](auto change) {
    EmbeddingRow row = shot_row;
    row.input_ref = "shot_9";
    row.id = "embed_keyframe_shot_9";
    change(row);
    return rejects([&] { writer.add(row, good); });
  };
  require(rejects([&] { writer.add(text_row, good); }), "a repeated ID is rejected");
  require(rejects_text([](EmbeddingRow& row) { row.set_id = "missing"; }),
          "an undeclared set is rejected");
  require(rejects_text([](EmbeddingRow& row) { row.input_ref.clear(); }),
          "an empty input_ref is rejected");
  require(rejects_text([](EmbeddingRow& row) { row.input_ref = "region_1"; }),
          "an input_ref without its kind's prefix is rejected");
  require(rejects_text([](EmbeddingRow& row) { row.input_ref = "text_region_"; }),
          "an input_ref with no suffix is rejected");
  require(rejects_text([](EmbeddingRow& row) { row.id = "text_obs_9"; }),
          "an ID without the embed_ prefix is rejected");
  require(rejects_text([](EmbeddingRow& row) { row.id = "embed_Text_9"; }),
          "an ID outside the record ID grammar is rejected");
  require(rejects_shot([](EmbeddingRow& row) { row.id = "embed_shot_9"; }),
          "an ID that breaks its kind's rule is rejected");
  require(rejects_text([](EmbeddingRow& row) {
            row.time = EmbeddingInterval{.start_us = 10, .end_us = 5};
          }),
          "an inverted interval is rejected");
  require(rejects_text([](EmbeddingRow& row) {
            row.time = EmbeddingInterval{.start_us = -1, .end_us = -1};
          }),
          "an interval kind without its interval is rejected");
  require(rejects_text([](EmbeddingRow& row) {
            row.time = EmbeddingSample{.sample_time_us = 0, .source_frame_ref = "frame_1"};
          }),
          "an interval kind with a sample is rejected");
  require(rejects_shot([](EmbeddingRow& row) {
            row.time = EmbeddingInterval{.start_us = 0, .end_us = 10};
          }),
          "a point kind with an interval is rejected");
  require(rejects_shot([](EmbeddingRow& row) {
            row.time = EmbeddingSample{.sample_time_us = -1, .source_frame_ref = "frame_1"};
          }),
          "a negative sample time is rejected");
  require(rejects_shot([](EmbeddingRow& row) {
            row.time = EmbeddingSample{.sample_time_us = 0, .source_frame_ref = "shot_1"};
          }),
          "a source_frame_ref that is not a frame ID is rejected");
  require(rejects_text([](EmbeddingRow& row) { row.locators = {{"block_offset", 0}}; }),
          "a locator may not set a writer-owned field");
  require(rejects_text([](EmbeddingRow& row) { row.locators = {{"selected_sample_count", 1}}; }),
          "a key outside the evidence locators is rejected");
  require(rejects([&] {
            EmbeddingRow row = text_row;
            row.id = "embed_text_obs_9";
            writer.add(row, unit_vector(512, 4));
          }),
          "a vector of another dimension than its set is rejected");
  require(rejects([&] {
            EmbeddingRow row = text_row;
            row.id = "embed_text_obs_9";
            writer.add(row, std::vector<float>(768, 0.0F));
          }),
          "a zero vector is rejected");
  require(writer.size() == 2, "rejected rows are not kept");
  (void)writer.commit();
  require(read_index(staging.path).size() == 2, "only the accepted rows are committed");
  require(rejects([&] { (void)writer.commit(); }), "a writer commits once");
  std::cout << "writer rejections: PASS\n";
}

void test_empty_commit_and_abandoned_writer() {
  const TemporaryDirectory staging("svp-embedding-writer-empty");
  {
    EmbeddingBlockWriter writer(staging.path);
    writer.declare_set(set_of("unused", 768));
    const auto summary = writer.commit();
    require(summary.embedding_count == 0 && summary.set_count == 0, "nothing to commit");
  }
  require(fs::file_size(staging.path / svp::package::kEmbeddingBlocksPath) == 0,
          "an empty commit writes a zero-length block stream");
  require(read_text(staging.path / svp::package::kEmbeddingIndexPath).empty(),
          "an empty commit writes an empty index");
  require(nlohmann::json::parse(read_text(staging.path / svp::package::kEmbeddingSetsPath))
              .at("sets")
              .empty(),
          "an unused set is not written");

  const TemporaryDirectory abandoned("svp-embedding-writer-abandoned");
  {
    EmbeddingBlockWriter writer(abandoned.path);
    writer.declare_set(set_of("text", 768));
    writer.add({.id = "embed_text_obs_1", .set_id = "text", .input_ref = "text_region_1"},
               unit_vector(768, 5));
  }
  require(fs::is_empty(abandoned.path / "embeddings"),
          "a writer that never commits leaves embeddings/ untouched");
  std::cout << "empty commit and abandoned writer: PASS\n";
}

// A commit that cannot put one of its files in place fails without leaving
// its temporaries or its scratch file, whichever file it was.
void test_failed_commit_leaves_no_temporaries() {
  for (const auto blocked : {svp::package::kEmbeddingBlocksPath, svp::package::kEmbeddingIndexPath,
                             svp::package::kEmbeddingSetsPath}) {
    const TemporaryDirectory staging("svp-embedding-writer-failed");
    // No file can replace a directory that holds something.
    const fs::path obstacle = staging.path / blocked;
    fs::create_directories(obstacle / "occupied");
    bool threw = false;
    {
      EmbeddingBlockWriter writer(staging.path);
      writer.declare_set(set_of("text", 768));
      writer.add({.id = "embed_text_obs_1", .set_id = "text", .input_ref = "text_region_1"},
                 unit_vector(768, 5));
      try {
        (void)writer.commit();
      } catch (const EmbeddingWriteError&) {
        threw = true;
      }
    }
    require(threw, "a commit that cannot place a file fails");
    const std::set<fs::path> published{staging.path / svp::package::kEmbeddingBlocksPath,
                                       staging.path / svp::package::kEmbeddingIndexPath,
                                       staging.path / svp::package::kEmbeddingSetsPath};
    for (const auto& entry : fs::directory_iterator(staging.path / "embeddings")) {
      require(published.contains(entry.path()),
              "a failed commit left " + entry.path().filename().string());
    }
  }
  std::cout << "failed commit leaves no temporaries: PASS\n";
}

// The vision producer's OCR and shot rows round-trip through the writer with
// their record IDs, kinds, times and the OCR text-region input_ref.
void test_vision_producer_commit() {
  const TemporaryDirectory staging("svp-embedding-writer-vision");
  svp::vision::EmbeddingGenerationResult produced;
  produced.sets.push_back({.id = "embedset_text_nomic_v15", .modality = "text",
                           .model_id = "model_text", .model_bundle_id = "model_text@b",
                           .model_blake3 = std::string(64, 'd'),
                           .model_file_blake3 = std::string(64, 'e'),
                           .source_slug = "nomic-ai/nomic-embed-text-v1.5", .dimension = 768});
  produced.sets.push_back({.id = "embedset_vision_nomic_v15", .modality = "vision",
                           .model_id = "model_vision", .model_bundle_id = "model_vision@b",
                           .model_blake3 = std::string(64, 'f'),
                           .model_file_blake3 = std::string(64, '0'),
                           .preprocessing_id = "nomic_vision_v1_5_frame_stretch_v1",
                           .source_slug = "nomic-ai/nomic-embed-vision-v1.5", .dimension = 768});
  produced.embeddings.push_back({.source_id = "shot_000001",
                                 .set_id = "embedset_vision_nomic_v15",
                                 .input_kind = "shot_keyframe", .input_ref = "shot_000001",
                                 .source_order = 0, .sample_time_us = 40000,
                                 .source_frame_ref = "frame_000002",
                                 .vector = unit_vector(768, 8)});
  produced.embeddings.push_back({.source_id = "text_obs_000001",
                                 .set_id = "embedset_text_nomic_v15",
                                 .input_kind = "text_observation",
                                 .input_ref = "text_region_000001", .source_order = 0,
                                 .start_us = 40000, .end_us = 120000,
                                 .vector = unit_vector(768, 9)});
  (void)svp::package::detail::commit_produced_embeddings(staging.path, produced);
  const std::vector<nlohmann::json> index = read_index(staging.path);
  require(index.size() == 2, "both vision rows are committed");
  require(index[0].at("id") == "embed_text_obs_000001" &&
              index[0].at("input_kind") == "text_observation" &&
              index[0].at("input_ref") == "text_region_000001" &&
              index[0].at("embedding_set_id") == "embedset_text_nomic_v15" &&
              index[0].at("start_us") == 40000 && index[0].at("end_us") == 120000,
          "the OCR row keeps its ID, kind, region interval and text-region input_ref, first");
  require(index[1].at("id") == "embed_keyframe_shot_000001" &&
              index[1].at("input_kind") == "shot_keyframe" && index[1].at("input_ref") == "shot_000001" &&
              index[1].at("sample_time_us") == 40000 && index[1].at("source_frame_ref") == "frame_000002",
          "the shot row keeps its ID, kind, keyframe sample and shot input_ref");
  const nlohmann::json sets =
      nlohmann::json::parse(read_text(staging.path / svp::package::kEmbeddingSetsPath)).at("sets");
  require(sets.size() == 2 && sets[0].at("source_slug") == "nomic-ai/nomic-embed-text-v1.5" &&
              !sets[0].contains("preprocessing_id") &&
              sets[1].at("preprocessing_id") == "nomic_vision_v1_5_frame_stretch_v1",
          "set fields are kept and an absent transform is not invented");

  svp::vision::EmbeddingGenerationResult unknown = produced;
  unknown.embeddings[0].input_kind = "relationship_text_projection";
  const TemporaryDirectory rejected("svp-embedding-writer-vision-unknown");
  require(rejects([&] {
            (void)svp::package::detail::commit_produced_embeddings(rejected.path, unknown);
          }),
          "an unknown input kind is rejected");
  svp::vision::EmbeddingGenerationResult unsampled = produced;
  unsampled.embeddings[0].source_frame_ref.clear();
  const TemporaryDirectory rejected_sample("svp-embedding-writer-vision-unsampled");
  require(rejects([&] {
            (void)svp::package::detail::commit_produced_embeddings(rejected_sample.path, unsampled);
          }),
          "a shot row without its keyframe sample is rejected");
  svp::vision::EmbeddingGenerationResult unprefixed = produced;
  unprefixed.embeddings[0].source_id = "keyframe_000001";
  const TemporaryDirectory rejected_id("svp-embedding-writer-vision-unprefixed");
  require(rejects([&] {
            (void)svp::package::detail::commit_produced_embeddings(rejected_id.path, unprefixed);
          }),
          "a shot source ID without the shot_ prefix is rejected");
  std::cout << "vision producer commit: PASS\n";
}

// The per-kind record ID rules, against the reference IDs of RC2 §16.2.2.
void test_record_id_rules() {
  const auto id = [](EmbeddingInputKind kind, std::string_view source) {
    return embedding_record_id(kind, source);
  };
  require(id(EmbeddingInputKind::transcript_chunk, "chunk_000001_000256") ==
              "embed_chunk_000001_000256" &&
              id(EmbeddingInputKind::text_observation, "text_obs_000007") == "embed_text_obs_000007" &&
              id(EmbeddingInputKind::shot_keyframe, "shot_000301") == "embed_keyframe_shot_000301" &&
              id(EmbeddingInputKind::scene_transcript_window, "scene_000044") ==
                  "embed_scene_text_000044" &&
              id(EmbeddingInputKind::scene_visual, "scene_000044") == "embed_scene_vis_000044" &&
              id(EmbeddingInputKind::entity_primary_crop, "entity_000084") == "embed_entity_000084" &&
              id(EmbeddingInputKind::speaker_voice, "speaker_0001") == "embed_voice_speaker_0001" &&
              id(EmbeddingInputKind::speaker_voice_observation, "voiceobs_w000003_0002") ==
                  "embed_voice_voiceobs_w000003_0002",
          "every kind follows its record ID rule");
  const auto throws = [&](EmbeddingInputKind kind, std::string_view source) {
    try {
      (void)id(kind, source);
    } catch (const std::invalid_argument&) {
      return true;
    }
    return false;
  };
  require(throws(EmbeddingInputKind::scene_visual, "scene_") &&
              throws(EmbeddingInputKind::entity_primary_crop, "track_000084") &&
              throws(EmbeddingInputKind::speaker_voice, "voiceobs_w000003_0002") &&
              throws(EmbeddingInputKind::text_observation, ""),
          "a source ID without its kind's prefix and suffix is rejected");
  require(svp::package::embedding_input_kind_is_point(EmbeddingInputKind::shot_keyframe) &&
              svp::package::embedding_input_kind_is_point(EmbeddingInputKind::entity_primary_crop) &&
              !svp::package::embedding_input_kind_is_point(EmbeddingInputKind::text_observation) &&
              !svp::package::embedding_input_kind_is_point(EmbeddingInputKind::speaker_voice),
          "only keyframes and entity crops are point kinds");
  std::cout << "record ID rules: PASS\n";
}

}  // namespace

int main() {
  try {
    test_record_id_rules();
    test_vector_validity();
    test_round_trip_mixed_dimensions();
    test_canonical_order_independent_of_add_order();
    test_writer_rejections();
    test_empty_commit_and_abandoned_writer();
    test_failed_commit_leaves_no_temporaries();
    test_vision_producer_commit();
  } catch (const std::exception& error) {
    std::cerr << "FAIL: " << error.what() << "\n";
    return 1;
  }
  return 0;
}
