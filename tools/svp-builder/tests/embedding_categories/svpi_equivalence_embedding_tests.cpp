// Wave 2 area D: the shared embedding checks of SVPI sidecars and the
// Section 5.16.2 pairing of embedding blocks across packages. Every package
// is generated here from the shared embedding writer and index writer
// (embedding_test_package.hpp); nothing is checked in.

#include "embedding_test_package.hpp"
#include "equivalence/derived_digest_registry.hpp"
#include "equivalence/equivalence_profile.hpp"
#include "interlace/interlace_batch_internal.hpp"
#include "interlace/svpi_draft_publication.hpp"
#include "interlace/svpi_publication.hpp"
#include "speaker_voice/voice_package_checks.hpp"
#include "svpi_embedding_validation.hpp"
#include "transport/embed_step_journal.hpp"

#include "svp/blocks/block_stream.hpp"
#include "svp/builder/build_progress.hpp"
#include "svp/builder/embedded_svpi_transport.hpp"
#include "svp/builder/interlace.hpp"
#include "svp/builder/interlace_batch.hpp"
#include "svp/package/embedded_svpi.hpp"
#include "svp/package/embedding_block_writer.hpp"
#include "svp/package/embedding_coverage_category.hpp"
#include "svp/package/embedding_input_kind.hpp"
#include "svp/package/embedding_record_id.hpp"
#include "svp/package/entity_primary_crop_policy.hpp"
#include "svp/package/media_binding_factory.hpp"
#include "svp/package/package_layout.hpp"
#include "svp/package/scene_embedding_references.hpp"
#include "svp/package/transcript_chunk_policy.hpp"
#include "svp/package/transcript_chunk_records.hpp"
#include "svp/package/vector_index_table.hpp"
#include "svp/validation/code_registry.hpp"
#include "svp/validation/embedded_svpi_transport_validator.hpp"
#include "svp/validation/package_equivalence.hpp"
#include "svp/validation/svpi_validator.hpp"

#include <nlohmann/json.hpp>
#include <sqlite3.h>
#include <zip.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <iterator>
#include <limits>
#include <map>
#include <memory>
#include <random>
#include <set>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

namespace {

namespace fs = std::filesystem;
namespace test = svp::validation::test;
using svp::validation::EquivalenceClass;
using svp::validation::EquivalenceOutcome;
using svp::validation::EquivalenceReport;
using svp::validation::ValidationReport;
using Profile = svp::validation::equivalence::DefaultEquivalenceProfileV1;
using test::require;

const fs::path kSourceRoot{SVP_SOURCE_DIR};
// RC2 §14.5: an SVPB block stream entry is stored, not deflated.
constexpr bool kStoredEntry = true;

// A scratch folder removed with its contents.
class ScratchDirectory {
 public:
  explicit ScratchDirectory(const std::string& name)
      : path_(fs::temp_directory_path() /
              ("svp-area-d-" + name + "-" + std::to_string(std::random_device{}()))) {
    fs::remove_all(path_);
    fs::create_directories(path_);
  }
  ~ScratchDirectory() {
    std::error_code ignored;
    fs::remove_all(path_, ignored);
  }
  ScratchDirectory(const ScratchDirectory&) = delete;
  ScratchDirectory& operator=(const ScratchDirectory&) = delete;

  [[nodiscard]] const fs::path& path() const noexcept { return path_; }

 private:
  fs::path path_;
};

std::string read_file(const fs::path& path) {
  std::ifstream input(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
}

void write_file(const fs::path& path, const std::string& bytes) {
  std::ofstream output(path, std::ios::binary | std::ios::trunc);
  output << bytes;
  require(static_cast<bool>(output), "write " + path.string());
}

std::string read_entry(const fs::path& package, const std::string& entry) {
  const auto bytes = svp::package::read_package_entry(package, entry);
  require(bytes.has_value(), "read " + entry + " from " + package.string());
  return bytes.value();
}

// Adds or replaces one ZIP entry.
void put_entry(const fs::path& package, const std::string& entry, const std::string& bytes,
               bool stored = false) {
  int error = 0;
  zip_t* archive = zip_open(package.string().c_str(), 0, &error);
  require(archive != nullptr, "open " + package.string());
  // libzip reads the buffer at close, so it must outlive zip_close.
  const auto buffer = std::make_unique<std::string>(bytes);
  zip_source_t* source = zip_source_buffer(archive, buffer->data(), buffer->size(), 0);
  require(source != nullptr, "source for " + entry);
  const auto index = zip_file_add(archive, entry.c_str(), source, ZIP_FL_OVERWRITE | ZIP_FL_ENC_UTF_8);
  require(index >= 0, "add " + entry);
  zip_set_file_compression(archive, static_cast<zip_uint64_t>(index),
                           stored ? ZIP_CM_STORE : ZIP_CM_DEFLATE, 0);
  require(zip_close(archive) == 0, "close " + package.string());
}

svp::validation::SvpiValidatorOptions svpi_validator_options() {
  svp::validation::SvpiValidatorOptions options;
  options.validation_codes_path = kSourceRoot / "spec" / "registries" / "validation-codes.json";
  options.registry_root_path = kSourceRoot / "spec" / "registries";
  options.schema_root_path = kSourceRoot / "spec" / "schemas";
  return options;
}

ValidationReport validate_svpi(const fs::path& svpi) {
  return svp::validation::validate_svpi_package(svpi, svpi_validator_options());
}

std::string report_text(const ValidationReport& report) {
  std::string text;
  for (const auto* bucket : {&report.errors, &report.warnings, &report.infos}) {
    for (const auto& finding : *bucket) {
      text += "  " + finding.code + " " + finding.path + ": " + finding.message + "\n";
    }
  }
  return text;
}

void require_no_embedding_findings(const ValidationReport& report, const std::string& what) {
  const auto findings = test::embedding_findings(report);
  if (!findings.empty()) {
    std::cerr << report_text(report);
  }
  require(findings.empty(), what + ": no embedding findings");
}

const std::string kExtractedMediaName = "source_000.mp4";
const std::string kExtractedMediaBytes = "media bytes";

// A full package built by the shared writers, with source media added so
// the builder's extraction route can turn it into a sidecar.
fs::path package_with_media(const fs::path& directory, const std::string& name,
                            const test::PackageSpec& spec) {
  const test::BuiltPackage package(name, spec);
  const fs::path svp = directory / "source.svp";
  fs::copy_file(package.package(), svp);
  put_entry(svp, "media/original/" + kExtractedMediaName, kExtractedMediaBytes, kStoredEntry);
  return svp;
}

svp::builder::InterlaceExtractResult extract_svpi(const fs::path& svp, const fs::path& out_dir) {
  svp::builder::InterlaceExtractOptions options;
  options.svp_path = svp.string();
  options.out_dir = out_dir.string();
  options.ffprobe_path = "/usr/bin/true";
  options.progress_sink = std::make_shared<svp::builder::NullBuildProgressSink>();
  return svp::builder::interlace_extract(options);
}

struct ExtractedSvpi {
  ScratchDirectory scratch;
  fs::path svpi;

  ExtractedSvpi(const std::string& name, const test::PackageSpec& spec) : scratch(name) {
    const auto extracted =
        extract_svpi(package_with_media(scratch.path(), name, spec), scratch.path() / "extracted");
    require(extracted.success, "extract " + name + ": " + extracted.error_message);
    svpi = extracted.extracted_svpi_path;
  }
};

// RC2 §14.5 depth and mask block streams. A full package always carries
// them, and the index manifest's block manifest digest derives from them.
constexpr std::string_view kDepthBlocksEntry = "spatial/depth.blocks.svpdz";
constexpr std::string_view kMaskBlocksEntry = "spatial/masks.blocks.svpmz";

void write_empty_spatial_streams(const fs::path& staging) {
  for (const auto entry : {kDepthBlocksEntry, kMaskBlocksEntry}) {
    write_file(staging / entry, "");
  }
}

test::PackageSpec complete_spec() {
  test::PackageSpec spec;
  spec.rows = test::complete_rows();
  spec.coverage = test::coverage_record();
  spec.edit_staging = write_empty_spatial_streams;
  return spec;
}

// An entity primary crop row (RC2 §16.2.7) of the entity's evidence on the
// fixture frame, as the crop producer writes it.
test::FixtureRow crop_row(const std::string& entity, svp::package::EntityCropEvidenceKind kind,
                          const std::string& evidence_ref, const nlohmann::json& box,
                          std::uint32_t seed) {
  using svp::package::EmbeddingInputKind;
  using svp::package::EntityCropEvidenceKind;
  test::FixtureRow fixture;
  fixture.row.id =
      svp::package::embedding_record_id(EmbeddingInputKind::entity_primary_crop, entity);
  fixture.row.set_id = test::crop_set().id;
  fixture.row.input_kind = EmbeddingInputKind::entity_primary_crop;
  fixture.row.input_ref = entity;
  fixture.row.time = svp::package::EmbeddingSample{
      .sample_time_us = test::kFramePtsUs, .source_frame_ref = std::string{test::kFrameId}};
  fixture.row.locators = {
      {"source_evidence_kind",
       kind == EntityCropEvidenceKind::spatial_region ? "spatial_region" : "text_region"},
      {"source_evidence_ref", evidence_ref},
      {"crop_box_px", box},
      {"sampling_policy_id", std::string{svp::package::entity_crop_sampling_policy_id(kind)}}};
  fixture.vector = test::unit_vector(test::crop_set().dimension, seed);
  return fixture;
}

const std::string kTrackedEntity = "entity_000001";
const std::string kTextEntity = "entity_000002";
const std::string kTextEntityRegion = "text_region_000002";
const nlohmann::json kTrackedBox = {10, 10, 40, 30};
const nlohmann::json kTextBox = {5, 5, 25, 15};

// The evidence of a tracked and an OCR-derived entity, each with its crop
// referenced, on a 100x50 analysis raster.
void write_entity_layers(const fs::path& staging) {
  using svp::package::EmbeddingInputKind;
  const auto crop_ref = [](const std::string& entity) {
    return svp::package::embedding_record_id(EmbeddingInputKind::entity_primary_crop, entity);
  };
  test::write_jsonl(staging / "timeline" / "frames.jsonl",
                    {{{"id", test::kFrameId},
                      {"pts_us", test::kFramePtsUs},
                      {"analysis_width", 100},
                      {"analysis_height", 50}}});
  test::write_jsonl(
      staging / "entities" / "entities.jsonl",
      {{{"id", kTrackedEntity}, {"primary_embedding_ref", crop_ref(kTrackedEntity)}},
       {{"id", kTextEntity},
        {"primary_embedding_ref", crop_ref(kTextEntity)},
        {"evidence",
         {{"evidence_type", std::string{svp::package::kOcrTextRegionEvidenceType}},
          {"region_ids", nlohmann::json::array({kTextEntityRegion})}}}}});
  test::write_jsonl(staging / "spatial" / "regions.jsonl",
                    {{{"id", "region_000001"},
                      {"entity_id", kTrackedEntity},
                      {"frame_id", test::kFrameId},
                      {"box_px", kTrackedBox}}});
  auto text_regions = test::read_jsonl(staging / "text" / "text_regions.jsonl");
  text_regions.push_back({{"text_region_id", kTextEntityRegion},
                          {"start_us", test::kFramePtsUs},
                          {"end_us", test::kFramePtsUs},
                          {"bbox_px", kTextBox}});
  test::write_jsonl(staging / "text" / "text_regions.jsonl", text_regions);
  auto observations = test::read_jsonl(staging / "text" / "text_observations.jsonl");
  observations.push_back({{"text_observation_id", "text_obs_000002"},
                          {"text_region_id", kTextEntityRegion},
                          {"raw_text", ""},
                          {"normalized_text", ""},
                          {"source_frame_ids", nlohmann::json::array({test::kFrameId})}});
  test::write_jsonl(staging / "text" / "text_observations.jsonl", observations);
}

// complete_spec plus the two entities and their crops, the tracked one last.
test::PackageSpec spec_with_crops() {
  using svp::package::EntityCropEvidenceKind;
  test::PackageSpec spec = complete_spec();
  spec.sets.push_back(test::crop_set());
  spec.rows.push_back(crop_row(kTextEntity, EntityCropEvidenceKind::text_region,
                               kTextEntityRegion, kTextBox, 12));
  spec.rows.push_back(crop_row(kTrackedEntity, EntityCropEvidenceKind::spatial_region,
                               "region_000001", kTrackedBox, 11));
  spec.edit_staging = [](const fs::path& staging) {
    write_empty_spatial_streams(staging);
    write_entity_layers(staging);
  };
  return spec;
}

// One word more than a chunk holds, so the policy plans two overlapping
// chunks.
constexpr std::size_t kChunkedWords = svp::package::kTranscriptChunkTargetWords + 1;

std::vector<nlohmann::json> chunked_words() {
  constexpr std::int64_t kWordUs = 1'000;
  std::vector<nlohmann::json> words;
  for (std::size_t index = 0; index < kChunkedWords; ++index) {
    const std::string number = std::to_string(index + 1);
    words.push_back({{"id", "word_" + std::string(6 - number.size(), '0') + number},
                     {"text", "spoken" + number},
                     {"start_us", static_cast<std::int64_t>(index) * kWordUs},
                     {"end_us", static_cast<std::int64_t>(index + 1) * kWordUs}});
  }
  return words;
}

// complete_spec plus a transcript of two chunks and their vectors, the later
// chunk's last.
test::PackageSpec spec_with_chunks() {
  using svp::package::EmbeddingInputKind;
  constexpr std::uint32_t kFirstChunkSeed = 21;
  const auto words = chunked_words();
  const auto chunks = svp::package::plan_transcript_chunks(
      svp::package::kTranscriptCompletedAsrStatus,
      svp::package::transcript_chunk_words_from_records(words));
  require(chunks.size() == 2, "precondition: the words make two chunks");

  test::PackageSpec spec = complete_spec();
  for (std::size_t index = 0; index < chunks.size(); ++index) {
    test::FixtureRow fixture;
    fixture.row.id = svp::package::transcript_chunk_embedding_id(chunks[index]);
    fixture.row.set_id = test::text_set().id;
    fixture.row.input_kind = EmbeddingInputKind::transcript_chunk;
    fixture.row.input_ref = chunks[index].id;
    fixture.row.source_order = index;
    fixture.row.time = svp::package::EmbeddingInterval{.start_us = chunks[index].start_us,
                                                       .end_us = chunks[index].end_us};
    fixture.vector = test::unit_vector(test::text_set().dimension,
                                       kFirstChunkSeed + static_cast<std::uint32_t>(index));
    spec.rows.push_back(fixture);
  }
  spec.edit_staging = [words, chunks](const fs::path& staging) {
    write_empty_spatial_streams(staging);
    const fs::path metadata = staging / svp::package::kTranscriptMetadataPath;
    auto transcript = nlohmann::json::parse(read_file(metadata));
    transcript["word_count"] = words.size();
    write_file(metadata, transcript.dump());
    test::write_jsonl(staging / svp::package::kTranscriptWordsPath, words);
    svp::package::write_transcript_chunk_records(staging, chunks);
  };
  return spec;
}

constexpr std::string_view kSpokenScene = "scene_000001";

// The kinds whose rows spec_with_scene can put last.
constexpr std::array kSceneAndShotKinds{
    svp::package::EmbeddingInputKind::scene_transcript_window,
    svp::package::EmbeddingInputKind::scene_visual,
    svp::package::EmbeddingInputKind::shot_keyframe,
};

// A row of `kind` that covers the spoken scene, which spans the fixture shot.
test::FixtureRow scene_row(svp::package::EmbeddingInputKind kind, const std::string& set_id,
                           std::vector<float> vector) {
  test::FixtureRow fixture;
  fixture.row.id = svp::package::embedding_record_id(kind, kSpokenScene);
  fixture.row.set_id = set_id;
  fixture.row.input_kind = kind;
  fixture.row.input_ref = std::string{kSpokenScene};
  fixture.row.time =
      svp::package::EmbeddingInterval{.start_us = 0, .end_us = test::kTextRegionEndUs};
  fixture.vector = std::move(vector);
  return fixture;
}

// spec_with_chunks plus a scene that holds every word and the fixture shot,
// with its text and visual vectors. The row of `last` comes last.
test::PackageSpec spec_with_scene(svp::package::EmbeddingInputKind last) {
  using svp::package::EmbeddingInputKind;
  constexpr std::uint32_t kSceneTextSeed = 31;
  test::PackageSpec spec = spec_with_chunks();
  spec.rows.push_back(
      scene_row(EmbeddingInputKind::scene_transcript_window, test::text_set().id,
                test::unit_vector(test::text_set().dimension, kSceneTextSeed)));
  // The visual vector of a scene with one shot is that shot's keyframe vector.
  spec.rows.push_back(scene_row(EmbeddingInputKind::scene_visual, test::vision_set().id,
                                test::shot_keyframe_row().vector));
  const auto last_row =
      std::find_if(spec.rows.begin(), spec.rows.end(), [last](const test::FixtureRow& fixture) {
        return fixture.row.input_kind == last;
      });
  require(last_row != spec.rows.end(), "precondition: the scene package has the last row's kind");
  std::rotate(last_row, last_row + 1, spec.rows.end());

  spec.edit_staging = [edit = spec.edit_staging](const fs::path& staging) {
    edit(staging);
    test::write_jsonl(
        staging / svp::package::kSceneRecordsEntry,
        {{{"id", kSpokenScene},
          {"start_us", 0},
          {"end_us", test::kTextRegionEndUs},
          {"shot_ids", {test::kShotId}},
          {"text_embedding_ref",
           svp::package::embedding_record_id(EmbeddingInputKind::scene_transcript_window,
                                             kSpokenScene)},
          {"visual_embedding_ref",
           svp::package::embedding_record_id(EmbeddingInputKind::scene_visual, kSpokenScene)}}});
  };
  return spec;
}

// The voice producer's own output in a complete package, by the input kind of
// its last vector. Each has at least two voice vectors.
std::map<std::string, test::PackageSpec> voice_specs() {
  namespace voice = svp::builder::test;
  using svp::package::EmbeddingInputKind;
  std::map<std::string, test::PackageSpec> specs;
  for (const auto& [name, contents, kind] :
       {std::tuple{"speaker-voice", &voice::microphone_package(),
                   EmbeddingInputKind::speaker_voice},
        std::tuple{"voice-observation", &voice::diarized_package(),
                   EmbeddingInputKind::speaker_voice_observation}}) {
    test::PackageSpec spec = voice::voice_package_spec(*contents);
    spec.edit_staging = [edit = spec.edit_staging](const fs::path& staging) {
      write_empty_spatial_streams(staging);
      edit(staging);
    };
    require(contents->voice_rows.size() >= 2 && spec.rows.back().row.input_kind == kind,
            std::string{"precondition: the last vector is a "} + name);
    specs.emplace(name, std::move(spec));
  }
  return specs;
}

// Adds a shot no embedding row covers, so the sidecar misses required shot
// keyframe coverage.
void add_shot_without_vector(const fs::path& svpi) {
  const std::string entry = "timeline/shots.jsonl";
  const std::string shots = read_entry(svpi, entry);
  auto added = nlohmann::json::parse(shots.substr(0, shots.find('\n')));
  added["id"] = "shot_000002";
  put_entry(svpi, entry, shots + added.dump() + "\n");
}

void edit_svpi_index(const ExtractedSvpi& extracted, const fs::path& svpi,
                     const std::string& statement) {
  const std::string entry = "index/index.sqlite";
  const fs::path sqlite = extracted.scratch.path() / "index.sqlite";
  write_file(sqlite, read_entry(svpi, entry));
  sqlite3* database = nullptr;
  require(sqlite3_open_v2(sqlite.string().c_str(), &database, SQLITE_OPEN_READWRITE, nullptr) ==
              SQLITE_OK,
          "open the SVPI index");
  svp::package::register_vector_index_module(*database);
  require(sqlite3_exec(database, statement.c_str(), nullptr, nullptr, nullptr) == SQLITE_OK,
          statement);
  sqlite3_close(database);
  put_entry(svpi, entry, read_file(sqlite), kStoredEntry);
}

// --- SVPI ------------------------------------------------------------------

void test_core_only_svpi_runs_no_embedding_checks() {
  const ScratchDirectory scratch("core-only");
  const fs::path media = scratch.path() / "clip.mp4";
  write_file(media, "media bytes");
  svp::builder::InterlaceCreateOptions create;
  create.source_path = media.string();
  create.output_path = (scratch.path() / "core-only.svpi").string();
  create.ffprobe_path = "/usr/bin/true";
  create.core_only_diagnostic = true;
  create.progress_sink = std::make_shared<svp::builder::NullBuildProgressSink>();
  const auto created = svp::builder::interlace_create(create);
  require(created.success, "the core-only SVPI is written: " + created.error_message);

  const fs::path svpi{create.output_path};
  const auto layout = svp::package::read_package_layout(svpi);
  require(layout.has_value(), "core-only layout");
  require(!svp::validation::is_semantic_svpi(layout.value()),
          "a core-only sidecar is not semantic");
  require_no_embedding_findings(validate_svpi(svpi), "core-only SVPI");
}

void test_extracted_svpi_passes_embedding_checks() {
  const ExtractedSvpi extracted("extracted-valid", complete_spec());
  const auto layout = svp::package::read_package_layout(extracted.svpi);
  require(layout.has_value(), "extracted layout");
  require(svp::validation::is_semantic_svpi(layout.value()),
          "an extracted sidecar is semantic");
  require_no_embedding_findings(validate_svpi(extracted.svpi), "extracted SVPI");
}

void test_svpi_reports_missing_coverage() {
  const ExtractedSvpi extracted("extracted-missing-shot", complete_spec());
  add_shot_without_vector(extracted.svpi);
  const auto findings = test::embedding_findings(validate_svpi(extracted.svpi));
  require(test::has_code(findings, svp::validation::kCodeEmbeddingRequiredCoverageMissing),
          "an SVPI without its shot keyframe vector reports missing coverage");
}

// The manifest describes the sidecar; it cannot turn the checks of the
// sections it holds off.
void test_manifest_sections_do_not_decide_the_embedding_checks() {
  const ExtractedSvpi extracted("svpi-manifest-sections", complete_spec());
  add_shot_without_vector(extracted.svpi);
  const auto manifest = nlohmann::json::parse(read_entry(extracted.svpi, "manifest.json"));
  auto without_sections = manifest;
  without_sections.erase("sections");
  auto not_an_object = manifest;
  not_an_object["sections"] = nlohmann::json::array();
  auto unlisted_sections = manifest;
  unlisted_sections["sections"] = nlohmann::json::object();
  for (const auto& [what, edited] : {std::pair{"missing sections", &without_sections},
                                     std::pair{"sections that are not an object", &not_an_object},
                                     std::pair{"unlisted sections", &unlisted_sections}}) {
    put_entry(extracted.svpi, "manifest.json", edited->dump(2));
    require(test::has_code(test::embedding_findings(validate_svpi(extracted.svpi)),
                           svp::validation::kCodeEmbeddingRequiredCoverageMissing),
            std::string{"missing coverage is reported with "} + what);
  }
}

void test_svpi_reports_a_missing_index_table() {
  const ExtractedSvpi extracted("svpi-index-tables", complete_spec());
  for (const std::string table : {"vector_index", "binary_blocks", "objects", "temporal_spans"}) {
    const fs::path svpi = extracted.scratch.path() / (table + ".svpi");
    fs::copy_file(extracted.svpi, svpi);
    edit_svpi_index(extracted, svpi, "DROP TABLE " + table);
    const auto report = validate_svpi(svpi);
    require(test::has_code(report.errors, svp::validation::kCodeIndexSchemaInvalid),
            "an SVPI index without " + table + " reports the missing table");
    require(svp::validation::exit_code(report) != 0, "an SVPI without " + table + " is not valid");
  }
}

void test_svpi_reports_a_mutated_index_row() {
  const ExtractedSvpi extracted("svpi-index-mutation", complete_spec());
  edit_svpi_index(extracted, extracted.svpi,
                  "DELETE FROM " + std::string{svp::package::kVectorIndexTableName} +
                      " WHERE rowid = 1");

  const auto findings = test::embedding_findings(validate_svpi(extracted.svpi));
  require(test::has_code(findings, svp::validation::kCodeEmbeddingIndexMismatch),
          "an SVPI missing a vector row reports the index mismatch");
}

void test_svpi_reports_a_mutated_record() {
  const ExtractedSvpi extracted("svpi-record-mutation", complete_spec());
  const std::string entry{svp::package::kEmbeddingIndexPath};
  const fs::path index = extracted.scratch.path() / "embeddings.index.jsonl";
  write_file(index, read_entry(extracted.svpi, entry));
  auto records = test::read_jsonl(index);
  const auto text = std::find_if(records.begin(), records.end(), [](const nlohmann::json& record) {
    return record.at("input_ref") == test::kTextRegionId;
  });
  require(text != records.end(), "the SVPI has the visible-text record");
  (*text)["input_ref"] = std::string{test::kTextRegionId} + "_absent";
  test::write_jsonl(index, records);
  put_entry(extracted.svpi, entry, read_file(index));

  const auto findings = test::embedding_findings(validate_svpi(extracted.svpi));
  require(test::has_code(findings, svp::validation::kCodeEmbeddingUnresolvedReference),
          "an SVPI record whose input is gone reports an unresolved reference");
}

void test_svpi_traverses_the_embedding_block_stream() {
  const ExtractedSvpi extracted("svpi-block-mutation", complete_spec());
  const std::string entry{svp::package::kEmbeddingBlocksPath};
  std::string stream = read_entry(extracted.svpi, entry);
  require(stream.size() > svp::blocks::kBlockHeaderSize, "the stream has a payload");
  stream.back() = static_cast<char>(stream.back() ^ 0x5A);
  put_entry(extracted.svpi, entry, stream, kStoredEntry);

  const auto report = validate_svpi(extracted.svpi);
  const std::string prefix = "/" + entry;
  require(std::any_of(report.errors.begin(), report.errors.end(),
                      [&](const auto& finding) {
                        return finding.code == svp::validation::kCodeInvalidBlockHash &&
                               finding.path.starts_with(prefix);
                      }),
          "a corrupted embedding block payload fails its block hash in the SVPI");
  require(svp::validation::exit_code(report) != 0, "the SVPI is not valid");
}

void write_test_container(const fs::path& path) {
  const auto u32 = [](std::ostream& output, std::uint32_t value) {
    const char bytes[] = {static_cast<char>(value >> 24U), static_cast<char>(value >> 16U),
                          static_cast<char>(value >> 8U), static_cast<char>(value)};
    output.write(bytes, sizeof(bytes));
  };
  std::ofstream output(path, std::ios::binary);
  constexpr std::uint32_t kFtypSize = 20;
  constexpr std::uint32_t kEmptyBoxSize = 8;
  u32(output, kFtypSize);
  output.write("ftypisom", 8);
  u32(output, 0);
  output.write("isom", 4);
  for (const char* type : {"moov", "mdat"}) {
    u32(output, kEmptyBoxSize);
    output.write(type, 4);
  }
}

std::vector<svp::validation::ValidationFinding> embedded_embedding_findings(
    const ExtractedSvpi& extracted, const std::string& name) {
  const fs::path container = extracted.scratch.path() / (name + ".mp4");
  const fs::path embedded = extracted.scratch.path() / (name + "-embedded.mp4");
  write_test_container(container);
  require(svp::package::embed_svpi_in_iso_bmff(container, extracted.svpi, embedded).success,
          "embed " + name);
  svp::validation::EmbeddedSvpiTransportValidatorOptions options;
  options.validation_codes_path = svpi_validator_options().validation_codes_path;
  options.registry_root_path = svpi_validator_options().registry_root_path;
  options.schema_root_path = svpi_validator_options().schema_root_path;
  const auto report = svp::validation::validate_embedded_svpi_transport(embedded, options);
  require(report.embedding_transport.status == "valid", "the transport envelope is valid");
  return test::embedding_findings(report);
}

void test_embedded_svpi_gets_the_embedding_checks() {
  const ExtractedSvpi valid("embedded-valid", complete_spec());
  const auto valid_findings = embedded_embedding_findings(valid, "valid");
  require(valid_findings.empty(), "an embedded semantic SVPI passes the embedding checks");

  const ExtractedSvpi missing("embedded-missing-shot", complete_spec());
  add_shot_without_vector(missing.svpi);
  require(test::has_code(embedded_embedding_findings(missing, "missing"),
                         svp::validation::kCodeEmbeddingRequiredCoverageMissing),
          "an embedded SVPI without its shot keyframe vector reports missing coverage");
}

void append_record(const fs::path& svpi, const std::string& entry, const nlohmann::json& record) {
  put_entry(svpi, entry, read_entry(svpi, entry) + record.dump() + "\n");
}

void test_svpi_checks_entity_crop_rows() {
  const ExtractedSvpi valid("svpi-crops", spec_with_crops());
  require_no_embedding_findings(validate_svpi(valid.svpi), "extracted SVPI with entity crops");
  require(embedded_embedding_findings(valid, "crops").empty(),
          "an embedded SVPI with entity crops passes the embedding checks");

  const ExtractedSvpi uncovered("svpi-crop-missing", spec_with_crops());
  append_record(uncovered.svpi, "entities/entities.jsonl", {{"id", "entity_000003"}});
  require(test::has_code(test::embedding_findings(validate_svpi(uncovered.svpi)),
                         svp::validation::kCodeEmbeddingRequiredCoverageMissing),
          "an SVPI entity without its crop vector reports missing coverage");

  const ExtractedSvpi replaced("svpi-crop-winner", spec_with_crops());
  append_record(replaced.svpi, "spatial/regions.jsonl",
                {{"id", "region_000002"},
                 {"entity_id", kTrackedEntity},
                 {"frame_id", test::kFrameId},
                 {"box_px", {0, 0, 100, 50}}});
  require(test::has_code(test::embedding_findings(validate_svpi(replaced.svpi)),
                         svp::validation::kCodeEmbeddingUnresolvedReference),
          "an SVPI crop that is not its entity's largest evidence is refused");

  const ExtractedSvpi unindexed("svpi-crop-index", spec_with_crops());
  edit_svpi_index(unindexed, unindexed.svpi,
                  "DELETE FROM " + std::string{svp::package::kVectorIndexTableName} +
                      " WHERE rowid = (SELECT MAX(rowid) FROM " +
                      std::string{svp::package::kVectorIndexTableName} + ")");
  require(test::has_code(test::embedding_findings(validate_svpi(unindexed.svpi)),
                         svp::validation::kCodeEmbeddingIndexMismatch),
          "an SVPI whose index lost a vector row of its crops is refused");
}

// The sidecar reports `code` both on its own and embedded in a media file.
void require_code_in_both_transports(const ExtractedSvpi& sidecar, std::string_view code,
                                     const std::string& name) {
  require(test::has_code(test::embedding_findings(validate_svpi(sidecar.svpi)), code),
          name + ": the extracted SVPI reports " + std::string{code});
  require(test::has_code(embedded_embedding_findings(sidecar, name), code),
          name + ": the embedded SVPI reports " + std::string{code});
}

// Edits the sidecar's embedding index records.
void edit_embedding_records(const ExtractedSvpi& sidecar,
                            const std::function<void(std::vector<nlohmann::json>&)>& edit) {
  const std::string entry{svp::package::kEmbeddingIndexPath};
  const fs::path index = sidecar.scratch.path() / "embeddings.index.jsonl";
  write_file(index, read_entry(sidecar.svpi, entry));
  auto records = test::read_jsonl(index);
  edit(records);
  test::write_jsonl(index, records);
  put_entry(sidecar.svpi, entry, read_file(index));
}

void remove_vector_record(const ExtractedSvpi& sidecar, const std::string& id) {
  edit_embedding_records(sidecar, [&](std::vector<nlohmann::json>& records) {
    require(std::erase_if(records, [&](const auto& record) { return record.at("id") == id; }) == 1,
            "the sidecar had the vector record " + id);
  });
}

// Gives the spec's last row the first row's vector in the index, leaving its
// block as it was. A scene's text and visual rows share their object_id, so
// the type tells them apart.
void replace_last_indexed_vector(const ExtractedSvpi& sidecar, const test::PackageSpec& spec) {
  const svp::package::EmbeddingRow& last = spec.rows.back().row;
  const std::string table{svp::package::kVectorIndexTableName};
  edit_svpi_index(sidecar, sidecar.svpi,
                  "UPDATE " + table + " SET embedding = (SELECT embedding FROM " + table +
                      " WHERE object_id = '" + spec.rows.front().row.input_ref +
                      "') WHERE object_id = '" + last.input_ref + "' AND object_type = '" +
                      std::string{svp::package::embedding_input_kind_name(last.input_kind)} + "'");
}

// Exchanges the vectors of two records: each keeps its source and takes the
// other's block.
void exchange_vectors(const ExtractedSvpi& sidecar, const std::string& left,
                      const std::string& right) {
  edit_embedding_records(sidecar, [&](std::vector<nlohmann::json>& records) {
    const auto record = [&](const std::string& id) -> nlohmann::json& {
      const auto found = std::find_if(records.begin(), records.end(),
                                      [&](const auto& value) { return value.at("id") == id; });
      require(found != records.end(), "the sidecar has the vector record " + id);
      return *found;
    };
    for (const char* field : {"block_offset", "block_length", "payload_offset", "compressed_size",
                              "payload_blake3", "block_blake3"}) {
      std::swap(record(left).at(field), record(right).at(field));
    }
  });
}

// Voice vectors have no vector_index row (RC2 §17.2), so a changed one is
// told by the block its record and its binary_blocks row name.
void exchange_last_two_vectors(const ExtractedSvpi& sidecar, const test::PackageSpec& spec) {
  exchange_vectors(sidecar, spec.rows.back().row.id, spec.rows[spec.rows.size() - 2].row.id);
}

// A sidecar of `spec` passes the embedding checks, extracted and embedded. It
// is refused once the record of the spec's last row, the only one of its kind
// that covers its source, is gone, and once `change` gives that row another
// vector. `name` labels the sidecars.
void require_svpi_checks_last_row(
    const std::string& name, const test::PackageSpec& spec,
    const std::function<void(const ExtractedSvpi&, const test::PackageSpec&)>& change) {
  const svp::package::EmbeddingRow& last = spec.rows.back().row;
  const auto& category = svp::package::embedding_coverage_category_info(
      svp::package::embedding_coverage_category_of(last.input_kind));

  const ExtractedSvpi valid("svpi-" + name, spec);
  const ValidationReport valid_report = validate_svpi(valid.svpi);
  require_no_embedding_findings(valid_report, "extracted SVPI: " + name);
  require(svp::validation::exit_code(valid_report) == 0,
          name + ": the extracted SVPI is valid: " + report_text(valid_report));
  require(embedded_embedding_findings(valid, name).empty(),
          name + ": the embedded SVPI passes the embedding checks");

  const ExtractedSvpi missing("svpi-" + name + "-missing", spec);
  remove_vector_record(missing, last.id);
  require_code_in_both_transports(
      missing, svp::validation::kCodeEmbeddingRequiredCoverageMissing, name + "-missing");
  require(test::has_finding(test::embedding_findings(validate_svpi(missing.svpi)),
                            svp::validation::kCodeEmbeddingRequiredCoverageMissing,
                            "/" + std::string{svp::package::kEmbeddingIndexPath} + "#" +
                                std::string{category.key}),
          name + ": the missing coverage names the row's category");

  const ExtractedSvpi changed("svpi-" + name + "-changed", spec);
  change(changed, spec);
  require_code_in_both_transports(changed, svp::validation::kCodeEmbeddingIndexMismatch,
                                  name + "-changed");
}

void test_svpi_checks_transcript_chunk_rows() {
  const test::PackageSpec spec = spec_with_chunks();
  require_svpi_checks_last_row("chunk", spec, replace_last_indexed_vector);

  const ExtractedSvpi unlisted("svpi-chunk-layer", spec);
  put_entry(unlisted.svpi, std::string{svp::package::kTranscriptChunksPath}, "");
  require_code_in_both_transports(unlisted, svp::validation::kCodeEmbeddingRecordInvalid,
                                  "chunk-layer");
}

void test_svpi_checks_scene_and_shot_rows() {
  for (const auto kind : kSceneAndShotKinds) {
    require_svpi_checks_last_row(std::string{svp::package::embedding_input_kind_name(kind)},
                                 spec_with_scene(kind), replace_last_indexed_vector);
  }
}

void test_svpi_checks_voice_rows() {
  for (const auto& [name, spec] : voice_specs()) {
    require_svpi_checks_last_row(name, spec, exchange_last_two_vectors);
  }
}

// --- Equivalence -----------------------------------------------------------

std::vector<std::string> json_strings(const nlohmann::json& array) {
  std::vector<std::string> values;
  for (const auto& value : array) {
    values.push_back(value.get<std::string>());
  }
  return values;
}

template <typename Range>
std::vector<std::string> names_of(const Range& range) {
  return {range.begin(), range.end()};
}

// The profile mirrors equivalence-profile.json: pairing keys, derived
// fields, and each entry's derived JSON fields.
void test_profile_mirrors_the_registry() {
  std::ifstream input(kSourceRoot / "spec" / "registries" / "equivalence-profile.json");
  require(static_cast<bool>(input), "open equivalence-profile.json");
  const auto rules = nlohmann::json::parse(input).at("rules");
  const auto& embeddings = rules.at("embeddings");
  require(json_strings(embeddings.at("pairing_key")) == names_of(Profile::kEmbeddingPairingKey),
          "embedding pairing key");
  require(json_strings(embeddings.at("vector_index_pairing_key")) ==
              names_of(Profile::kVectorIndexPairingKey),
          "vector_index pairing key");
  std::vector<std::string> derived;
  std::vector<std::string> index_record_pointers;
  for (const auto& field : Profile::kEmbeddingDerivedFields) {
    derived.emplace_back(field.name);
    if (field.in_index_record) {
      index_record_pointers.push_back("/" + std::string{field.name});
    }
  }
  require(json_strings(embeddings.at("derived_fields")) == derived, "embedding derived fields");

  const std::string embedding_index{svp::package::kEmbeddingIndexPath};
  for (const auto& item : rules.at("canonical_json_jsonl_exceptions").items()) {
    const std::string& entry = item.key();
    const auto& exception = item.value();
    std::set<std::string> expected;
    for (const auto& field : svp::validation::equivalence::json_derived_digest_fields()) {
      if (field.entry == entry) {
        expected.emplace(field.pointer);
      }
    }
    if (entry == embedding_index) {
      expected.insert(index_record_pointers.begin(), index_record_pointers.end());
    }
    const auto listed = json_strings(exception.at("derived_fields"));
    require(std::set<std::string>(listed.begin(), listed.end()) == expected,
            "derived JSON fields of " + entry);
  }
}

bool has_outcome(const EquivalenceReport& report, EquivalenceOutcome outcome,
                 const std::string& rule_prefix) {
  return std::any_of(report.findings.begin(), report.findings.end(), [&](const auto& finding) {
    return finding.outcome == outcome && finding.rule.starts_with(rule_prefix);
  });
}

void expect_class(const EquivalenceReport& report, EquivalenceClass expected,
                  const std::string& what) {
  if (report.classification != expected) {
    std::cerr << nlohmann::json(report).dump(2) << "\n";
  }
  require(report.classification == expected,
          what + ": expected " + std::string{svp::validation::to_string(expected)} + ", got " +
              std::string{svp::validation::to_string(report.classification)});
}

EquivalenceReport compare(const test::BuiltPackage& left, const test::BuiltPackage& right) {
  return svp::validation::compare_packages(left.package(), right.package(), {});
}

// Moves every embedding block to the reverse of its record order and updates
// the records' locators: the vectors and their compressed bytes are
// unchanged, only where they sit differs.
void reverse_block_order(const fs::path& staging) {
  const fs::path index_path = staging / svp::package::kEmbeddingIndexPath;
  const fs::path blocks_path = staging / svp::package::kEmbeddingBlocksPath;
  auto records = test::read_jsonl(index_path);
  const std::string stream = read_file(blocks_path);
  std::string relocated;
  for (auto record = records.rbegin(); record != records.rend(); ++record) {
    const auto offset = (*record)["block_offset"].get<std::uint64_t>();
    const auto length = (*record)["block_length"].get<std::uint64_t>();
    const auto payload_shift = (*record)["payload_offset"].get<std::uint64_t>() - offset;
    (*record)["block_offset"] = relocated.size();
    (*record)["payload_offset"] = relocated.size() + payload_shift;
    relocated += stream.substr(offset, length);
  }
  require(relocated.size() == stream.size(), "every block was moved");
  require(relocated != stream, "the blocks sit elsewhere");
  write_file(blocks_path, relocated);
  test::write_jsonl(index_path, records);
}

// A unit vector within the cosine tolerance of `vector`, with other bits.
std::vector<float> nudged(const std::vector<float>& vector) {
  constexpr double kNudge = 0.01;
  constexpr std::uint32_t kNudgeSeed = 99;
  const auto direction = test::unit_vector(static_cast<std::uint32_t>(vector.size()), kNudgeSeed);
  std::vector<double> sum(vector.size());
  double norm_squared = 0.0;
  for (std::size_t index = 0; index < vector.size(); ++index) {
    sum[index] = vector[index] + kNudge * direction[index];
    norm_squared += sum[index] * sum[index];
  }
  const double inverse = 1.0 / std::sqrt(norm_squared);
  std::vector<float> result(vector.size());
  for (std::size_t index = 0; index < vector.size(); ++index) {
    result[index] = static_cast<float>(sum[index] * inverse);
  }
  return result;
}

double cosine(const std::vector<float>& left, const std::vector<float>& right) {
  double dot = 0.0;
  double left_norm = 0.0;
  double right_norm = 0.0;
  for (std::size_t index = 0; index < left.size(); ++index) {
    dot += static_cast<double>(left[index]) * right[index];
    left_norm += static_cast<double>(left[index]) * left[index];
    right_norm += static_cast<double>(right[index]) * right[index];
  }
  return dot / std::sqrt(left_norm * right_norm);
}

void test_relocated_identical_vectors_are_structurally_equivalent() {
  const test::BuiltPackage left("eq-left", complete_spec());
  const test::BuiltPackage rebuilt("eq-rebuilt", complete_spec());
  require(compare(left, rebuilt).classification != EquivalenceClass::not_equivalent,
          "two builds of one spec are equivalent");

  test::PackageSpec spec = complete_spec();
  spec.edit_staging = [](const fs::path& staging) {
    write_empty_spatial_streams(staging);
    reverse_block_order(staging);
  };
  const test::BuiltPackage relocated("eq-relocated", spec);
  const auto report = compare(left, relocated);
  expect_class(report, EquivalenceClass::structurally_equivalent,
               "bit-identical vectors at other offsets");
  require(has_outcome(report,
                      EquivalenceOutcome::hash_mismatch_allowed_by_source_layer_equivalence,
                      "derived_locator:/block_offset"),
          "the index records' block offsets are derived");
  require(has_outcome(report,
                      EquivalenceOutcome::hash_mismatch_allowed_by_source_layer_equivalence,
                      "derived_locator:binary_blocks.block_offset"),
          "the binary_blocks offsets are derived");
}

void test_vectors_within_tolerance_are_numerically_equivalent() {
  const test::BuiltPackage left("eq-base", complete_spec());
  test::PackageSpec spec = complete_spec();
  const auto original = spec.rows.front().vector;
  spec.rows.front().vector = nudged(original);
  require(cosine(original, spec.rows.front().vector) >= Profile::kEmbeddingCosineMin,
          "precondition: the nudged vector is within the tolerance");
  require(spec.rows.front().vector != original, "precondition: the bits differ");
  const test::BuiltPackage right("eq-nudged", spec);
  const auto report = compare(left, right);
  expect_class(report, EquivalenceClass::numerically_equivalent, "vectors within cosine 0.999");
  require(has_outcome(report, EquivalenceOutcome::within_tolerance,
                      "embeddings.cosine_similarity"),
          "the paired blocks are within the cosine tolerance");
}

void test_vectors_beyond_tolerance_are_not_equivalent() {
  constexpr std::uint32_t kOtherSeed = 77;
  const test::BuiltPackage left("eq-near", complete_spec());
  test::PackageSpec spec = complete_spec();
  const auto original = spec.rows.front().vector;
  spec.rows.front().vector =
      test::unit_vector(static_cast<std::uint32_t>(original.size()), kOtherSeed);
  require(cosine(original, spec.rows.front().vector) < Profile::kEmbeddingCosineMin,
          "precondition: the replacement is outside the tolerance");
  const test::BuiltPackage right("eq-far", spec);
  const auto report = compare(left, right);
  expect_class(report, EquivalenceClass::not_equivalent, "vectors outside cosine 0.999");
  require(has_outcome(report, EquivalenceOutcome::not_equivalent, "embeddings.cosine_similarity"),
          "the paired blocks fail the cosine rule");
}

// A speaker voice vector of the RC2 §5.10 voice contract. Its dimension is
// not the vector_index table's, so only its block holds it.
constexpr std::uint32_t kVoiceDimension = 512;

test::PackageSpec spec_with_voice_vector(const std::vector<float>& voice) {
  using svp::package::EmbeddingInputKind;
  svp::package::EmbeddingSetDescriptor set = test::text_set();
  set.id = "embedset_voice";
  set.modality = "voice";
  set.dimension = kVoiceDimension;

  test::FixtureRow row;
  row.row.input_kind = EmbeddingInputKind::speaker_voice;
  row.row.input_ref = "speaker_000001";
  row.row.id = svp::package::embedding_record_id(row.row.input_kind, row.row.input_ref);
  row.row.set_id = set.id;
  row.row.time = svp::package::EmbeddingInterval{.start_us = 0,
                                                 .end_us = test::kTextRegionEndUs};
  row.vector = test::unit_vector(kVoiceDimension, 3);

  test::PackageSpec spec = complete_spec();
  spec.sets.push_back(set);
  spec.rows.push_back(row);
  // The shared writer refuses a vector that is not finite, so the block is
  // replaced after it.
  spec.vector_overrides[row.row.id] = {voice, kVoiceDimension};
  return spec;
}

void test_non_finite_vectors_are_not_equivalent() {
  const std::vector<float> valid = test::unit_vector(kVoiceDimension, 3);
  auto with_nan = valid;
  with_nan[0] = std::numeric_limits<float>::quiet_NaN();
  auto with_infinity = valid;
  with_infinity[0] = std::numeric_limits<float>::infinity();
  struct Case {
    std::string name;
    const std::vector<float>& left;
    const std::vector<float>& right;
  };
  for (const Case& pair : {Case{"nan-right", valid, with_nan}, Case{"nan-left", with_nan, valid},
                           Case{"infinity-right", valid, with_infinity},
                           Case{"nan-both", with_nan, with_nan}}) {
    const test::BuiltPackage left("eq-" + pair.name + "-l", spec_with_voice_vector(pair.left));
    // The text vector differs within the tolerance, so packages with the same
    // voice vector are still compared rather than byte-identical.
    auto right_spec = spec_with_voice_vector(pair.right);
    auto& text_row = right_spec.rows.front();
    right_spec.vector_overrides[text_row.row.id] = {
        nudged(text_row.vector), static_cast<std::uint32_t>(text_row.vector.size())};
    const test::BuiltPackage right("eq-" + pair.name + "-r", right_spec);
    const auto report = compare(left, right);
    expect_class(report, EquivalenceClass::not_equivalent, pair.name);
    require(has_outcome(report, EquivalenceOutcome::not_equivalent, "embeddings.finite_vectors"),
            pair.name + ": the vector pair has no cosine similarity");
  }

  // The same packages with finite voice vectors are equivalent.
  const test::BuiltPackage left("eq-finite-l", spec_with_voice_vector(valid));
  const test::BuiltPackage right("eq-finite-r", spec_with_voice_vector(nudged(valid)));
  expect_class(compare(left, right), EquivalenceClass::numerically_equivalent,
               "finite voice vectors within the tolerance");
}

// Writes one NaN vector over the last vector_index row, leaving its block
// finite.
void put_nan_in_last_index_row(sqlite3& database) {
  auto with_nan = test::unit_vector(svp::package::kVectorIndexDimension, 5);
  with_nan[0] = std::numeric_limits<float>::quiet_NaN();
  const std::string table{svp::package::kVectorIndexTableName};
  const std::string statement = "UPDATE " + table +
                                " SET embedding = ? WHERE rowid = (SELECT MAX(rowid) FROM " +
                                table + ")";
  sqlite3_stmt* raw = nullptr;
  require(sqlite3_prepare_v2(&database, statement.c_str(), -1, &raw, nullptr) == SQLITE_OK,
          "prepare the NaN vector row");
  sqlite3_bind_blob(raw, 1, with_nan.data(), static_cast<int>(with_nan.size() * sizeof(float)),
                    SQLITE_TRANSIENT);
  const int status = sqlite3_step(raw);
  sqlite3_finalize(raw);
  require(status == SQLITE_DONE && sqlite3_changes(&database) == 1, "write the NaN vector row");
}

// Both packages index the same NaN vector. Their text vectors differ within
// the tolerance, in the index as well as the block or in the block alone, so
// the index files are compared once as differing and once as identical.
void test_matching_non_finite_index_vectors_are_not_equivalent() {
  const std::string index_entry = "index/index.sqlite";
  for (const bool index_differs : {true, false}) {
    for (const bool with_nan : {true, false}) {
      const std::string what = std::string{index_differs ? "differing" : "identical"} +
                               " index files, " + (with_nan ? "NaN" : "finite") + " vectors";
      test::PackageSpec left_spec = complete_spec();
      if (with_nan) left_spec.edit_index = put_nan_in_last_index_row;
      test::PackageSpec right_spec = left_spec;
      auto& text_row = right_spec.rows.front();
      if (index_differs) {
        text_row.vector = nudged(text_row.vector);
      } else {
        right_spec.vector_overrides[text_row.row.id] = {
            nudged(text_row.vector), static_cast<std::uint32_t>(text_row.vector.size())};
      }
      const test::BuiltPackage left("eq-index-nan-l", left_spec);
      const test::BuiltPackage right("eq-index-nan-r", right_spec);
      require((read_entry(left.package(), index_entry) !=
               read_entry(right.package(), index_entry)) == index_differs,
              "precondition: " + what);
      const auto report = compare(left, right);
      expect_class(report,
                   with_nan ? EquivalenceClass::not_equivalent
                            : EquivalenceClass::numerically_equivalent,
                   what);
      const bool reported_in_index =
          std::any_of(report.findings.begin(), report.findings.end(), [&](const auto& finding) {
            return finding.entry == index_entry && finding.rule == "embeddings.finite_vectors";
          });
      require(reported_in_index == with_nan, what + ": the index reports only a NaN vector");
    }
  }
}

void test_missing_mapping_is_not_equivalent() {
  const test::BuiltPackage left("eq-complete", complete_spec());
  test::PackageSpec spec = complete_spec();
  spec.rows = {test::shot_keyframe_row()};
  const test::BuiltPackage right("eq-missing", spec);
  const auto report = compare(left, right);
  expect_class(report, EquivalenceClass::not_equivalent, "a pairing key in one package only");
  require(has_outcome(report, EquivalenceOutcome::not_equivalent, "embeddings.missing_mapping"),
          "the key without a counterpart is a missing mapping");
}

// The pairing decides rows of `complete`'s last input kind as it decides
// every other kind. `name` labels the packages.
void require_last_vector_is_paired(const std::string& name, const test::PackageSpec& complete) {
  const auto dimension = static_cast<std::uint32_t>(complete.rows.back().vector.size());
  const test::BuiltPackage left("eq-" + name, complete);

  test::PackageSpec relocated_spec = complete;
  relocated_spec.edit_staging = [edit = relocated_spec.edit_staging](const fs::path& staging) {
    edit(staging);
    reverse_block_order(staging);
  };
  const test::BuiltPackage relocated("eq-" + name + "-relocated", relocated_spec);
  expect_class(compare(left, relocated), EquivalenceClass::structurally_equivalent,
               name + ": bit-identical vectors at other offsets");

  test::PackageSpec nudged_spec = complete;
  nudged_spec.rows.back().vector = nudged(nudged_spec.rows.back().vector);
  const test::BuiltPackage within("eq-" + name + "-nudged", nudged_spec);
  expect_class(compare(left, within), EquivalenceClass::numerically_equivalent,
               name + ": a vector within cosine 0.999");

  constexpr std::uint32_t kOtherSeed = 78;
  test::PackageSpec far_spec = complete;
  far_spec.rows.back().vector = test::unit_vector(dimension, kOtherSeed);
  const test::BuiltPackage beyond("eq-" + name + "-far", far_spec);
  const auto far_report = compare(left, beyond);
  expect_class(far_report, EquivalenceClass::not_equivalent,
               name + ": a vector outside cosine 0.999");
  require(has_outcome(far_report, EquivalenceOutcome::not_equivalent,
                      "embeddings.cosine_similarity"),
          name + ": the paired blocks fail the cosine rule");

  test::PackageSpec missing_spec = complete;
  missing_spec.rows.pop_back();
  const test::BuiltPackage missing("eq-" + name + "-missing", missing_spec);
  require(has_outcome(compare(left, missing), EquivalenceOutcome::not_equivalent,
                      "embeddings.missing_mapping"),
          name + ": a vector in one package only is a missing mapping");

  test::PackageSpec nan_spec = complete;
  auto with_nan = nan_spec.rows.back().vector;
  with_nan[0] = std::numeric_limits<float>::quiet_NaN();
  nan_spec.vector_overrides[nan_spec.rows.back().row.id] = {with_nan, dimension};
  const test::BuiltPackage not_finite("eq-" + name + "-nan", nan_spec);
  require(has_outcome(compare(left, not_finite), EquivalenceOutcome::not_equivalent,
                      "embeddings.finite_vectors"),
          name + ": a vector that is not finite has no cosine similarity");
}

void test_entity_crop_vectors_are_paired() {
  require_last_vector_is_paired("crops", spec_with_crops());
}

void test_transcript_chunk_vectors_are_paired() {
  require_last_vector_is_paired("chunks", spec_with_chunks());
}

void test_scene_and_shot_vectors_are_paired() {
  for (const auto kind : kSceneAndShotKinds) {
    require_last_vector_is_paired(std::string{svp::package::embedding_input_kind_name(kind)},
                                  spec_with_scene(kind));
  }
}

void test_voice_vectors_are_paired() {
  for (const auto& [name, spec] : voice_specs()) {
    require_last_vector_is_paired(name, spec);
  }
}

void test_depth_block_locators_stay_exact() {
  const auto with_depth_row = [](std::uint64_t block_offset) {
    test::PackageSpec spec = complete_spec();
    spec.edit_index = [block_offset](sqlite3& database) {
      const std::string statement =
          "INSERT INTO binary_blocks (block_id, block_type, block_file, block_offset, "
          "block_length, payload_offset, uncompressed_size, compressed_size, extent_0, "
          "extent_1, extent_2, dtype, start_frame, frame_count, start_us, end_us, "
          "payload_blake3, header_blake3, block_blake3) VALUES ('depth_000001', 'depth', "
          "'spatial/depth.blocks.svpdz', " +
          std::to_string(block_offset) + ", 128, " +
          std::to_string(block_offset + svp::blocks::kBlockHeaderSize) +
          ", 16, 16, 1, 4, 2, 2, 0, 1, 0, 1, 'payload', 'header', 'header')";
      require(sqlite3_exec(&database, statement.c_str(), nullptr, nullptr, nullptr) == SQLITE_OK,
              "insert a depth block row");
    };
    return spec;
  };
  const test::BuiltPackage left("eq-depth-left", with_depth_row(0));
  const test::BuiltPackage right("eq-depth-right", with_depth_row(128));
  const auto report = compare(left, right);
  expect_class(report, EquivalenceClass::not_equivalent, "a depth block at another offset");
  require(std::any_of(report.findings.begin(), report.findings.end(),
                      [](const auto& finding) {
                        return finding.outcome == EquivalenceOutcome::not_equivalent &&
                               finding.rule == "exact" &&
                               finding.location.ends_with(".block_offset");
                      }),
          "a depth block offset is exact");
}

// --- SVPI publication --------------------------------------------------------

// Publishing leaves no draft behind, whatever its outcome.
void require_no_draft_left(const fs::path& directory, const std::string& what) {
  for (const auto& entry : fs::directory_iterator(directory)) {
    require(!entry.path().filename().string().starts_with(
                svp::builder::kSvpiDraftDirectoryPrefix),
            what + ": no draft folder is left");
  }
}

// What the SVPI publication tests write from: a source media file, its
// binding, and a staging folder beside a destination folder.
struct PublicationScene {
  ScratchDirectory scratch;
  fs::path media;
  fs::path staging;
  fs::path destination_dir;
  fs::path destination;
  svp::package::MediaBindingDocument binding;
  std::string blake3_state;
  svp::builder::NullBuildProgressSink sink;

  explicit PublicationScene(const std::string& name)
      : scratch(name),
        media(scratch.path() / "clip.mp4"),
        staging(scratch.path() / "staging"),
        destination_dir(scratch.path() / "out"),
        destination(destination_dir / "clip.svpi") {
    write_file(media, "media bytes");
    fs::create_directories(destination_dir);
    svp::package::MediaBindingFactoryOptions options;
    options.ffprobe_path = "/usr/bin/true";
    binding = svp::package::create_media_binding(media, options);
    blake3_state = svp::package::to_string(binding.bindings[0].identity.blake3_state);
  }

  svp::builder::SvpiWriteRequest request() const {
    return {.source_path = media.string(), .output_path = destination.string()};
  }

  // A semantic staging whose embeddings section cannot pass the SVPI
  // embedding checks: an unparseable sets file and no index or block stream.
  svp::builder::InterlaceCreateResult publish_invalid_semantic_svpi() {
    fs::create_directories(staging / "embeddings");
    fs::create_directories(staging / "provenance");
    write_file(staging / "embeddings" / "embedding_sets.json", "{");
    const nlohmann::json sections = svp::builder::detect_section_states(staging);
    require(svp::builder::has_semantic_content(sections), "the staging is semantic");
    return svp::builder::write_svpi_from_staging(request(), binding, blake3_state, staging,
                                                 sections,
                                                 svp::builder::svpi_provenance_notes(true), sink);
  }

  svp::builder::InterlaceCreateResult publish_valid_core_only_svpi() {
    return svp::builder::write_core_only_svpi(request(), binding, blake3_state, "not_generated",
                                              svp::builder::svpi_provenance_notes(false),
                                              staging, sink);
  }

  void require_no_draft_left(const std::string& what) const {
    ::require_no_draft_left(destination_dir, what);
  }
};

void test_invalid_svpi_never_reaches_an_empty_destination() {
  PublicationScene scene("publication-invalid-new");
  const auto published = scene.publish_invalid_semantic_svpi();
  require(!published.validator_passed, "the invalid sidecar fails validation");
  require(test::has_code(published.validation_errors, svp::validation::kCodeEmbeddingRecordInvalid),
          "the result carries the errors the sidecar was refused for");
  require(!fs::exists(scene.destination), "a sidecar that fails validation is never published");
  scene.require_no_draft_left("invalid sidecar, no previous file");
}

void test_invalid_svpi_keeps_the_existing_destination() {
  PublicationScene scene("publication-invalid-existing");
  const std::string previous = "previous sidecar bytes";
  write_file(scene.destination, previous);
  const auto published = scene.publish_invalid_semantic_svpi();
  require(!published.validator_passed, "the invalid sidecar fails validation");
  require(read_file(scene.destination) == previous,
          "a sidecar that fails validation leaves the existing destination unchanged");
  scene.require_no_draft_left("invalid sidecar over a previous file");
}

void test_valid_svpi_is_published_with_or_without_a_previous_file() {
  for (const bool previous_file : {false, true}) {
    PublicationScene scene(previous_file ? "publication-valid-existing" : "publication-valid-new");
    if (previous_file) write_file(scene.destination, "previous sidecar bytes");
    const auto published = scene.publish_valid_core_only_svpi();
    require(published.success && published.validator_passed,
            "a valid sidecar is published: " + published.error_message);
    const ValidationReport report = validate_svpi(scene.destination);
    require(svp::validation::exit_code(report) == 0,
            "the published destination is the validated sidecar");
    scene.require_no_draft_left("valid sidecar");
  }
}

void test_refused_extraction_says_why_and_keeps_the_destination() {
  const ScratchDirectory scratch("extract-refused");
  test::PackageSpec spec = complete_spec();
  spec.rows = {test::text_observation_row()};
  spec.sets = {test::text_set()};
  const fs::path svp = package_with_media(scratch.path(), "extract-refused", spec);
  const fs::path out_dir = scratch.path() / "extracted";
  fs::create_directories(out_dir);
  const fs::path destination = out_dir / "source.svpi";
  const std::string previous = "previous sidecar bytes";
  write_file(destination, previous);
  const fs::path media_destination = out_dir / kExtractedMediaName;
  const std::string previous_media = "previous media bytes";
  write_file(media_destination, previous_media);

  const auto extracted = extract_svpi(svp, out_dir);
  require(!extracted.success, "a package without required coverage yields no sidecar");
  require(extracted.error_message.find(svp::validation::kCodeEmbeddingRequiredCoverageMissing) !=
              std::string::npos,
          "the refusal names the missing coverage: " + extracted.error_message);
  require(read_file(destination) == previous,
          "a refused extraction leaves the existing sidecar unchanged");
  require(read_file(media_destination) == previous_media,
          "a refused extraction leaves the existing media unchanged");
  require_no_draft_left(out_dir, "refused extraction");

  const fs::path new_dir = scratch.path() / "extracted-new";
  require(!extract_svpi(svp, new_dir).success, "the package is refused again");
  require(fs::is_empty(new_dir), "a refused extraction writes nothing into an empty folder");
}

void test_extraction_replaces_the_media_and_the_sidecar() {
  const ScratchDirectory scratch("extract-replaces");
  const fs::path svp = package_with_media(scratch.path(), "extract-replaces", complete_spec());
  const fs::path out_dir = scratch.path() / "extracted";
  fs::create_directories(out_dir);
  const fs::path media = out_dir / kExtractedMediaName;
  const fs::path svpi = out_dir / "source.svpi";
  write_file(media, "previous media bytes");
  write_file(svpi, "previous sidecar bytes");

  const auto extracted = extract_svpi(svp, out_dir);
  require(extracted.success, "the package is extracted: " + extracted.error_message);
  require(read_file(media) == kExtractedMediaBytes, "the media is the package's");
  require(svp::validation::exit_code(validate_svpi(svpi)) == 0, "the sidecar is the validated one");
  const auto binding = svp::package::parse_media_binding_json(read_entry(svpi, "media_binding.json"));
  const auto& hints = binding.bindings.at(0).location_hints;
  require(hints.original_filename == kExtractedMediaName &&
              hints.original_absolute_path == fs::absolute(media).string(),
          "the binding names the published media: " + hints.original_absolute_path);
  require_no_draft_left(out_dir, "successful extraction");
}

// A folder that is not empty stands where the media belongs, so the media
// cannot follow the sidecar into place.
void test_extraction_that_cannot_move_its_media_keeps_the_sidecar() {
  for (const bool previous_sidecar : {true, false}) {
    const ScratchDirectory scratch("extract-blocked-media");
    const fs::path svp = package_with_media(scratch.path(), "extract-blocked", complete_spec());
    const fs::path out_dir = scratch.path() / "extracted";
    fs::create_directories(out_dir / kExtractedMediaName);
    write_file(out_dir / kExtractedMediaName / "kept", "kept");
    const fs::path svpi = out_dir / "source.svpi";
    const std::string previous = "previous sidecar bytes";
    if (previous_sidecar) write_file(svpi, previous);

    const auto extracted = extract_svpi(svp, out_dir);
    require(!extracted.success && !extracted.error_message.empty(),
            "media that cannot be moved into place fails the extraction");
    require(previous_sidecar ? read_file(svpi) == previous : !fs::exists(svpi),
            "the sidecar is as it was before the extraction");
    require(fs::exists(out_dir / kExtractedMediaName / "kept"), "the blocking folder is kept");
    require_no_draft_left(out_dir, "extraction with blocked media");
  }
}

// The sidecar is refused before anything is hashed or rewritten.
void test_identity_of_an_invalid_sidecar_names_its_errors() {
  const ExtractedSvpi invalid("identity-invalid-input", complete_spec());
  add_shot_without_vector(invalid.svpi);
  svp::builder::CompleteIdentityOptions options;
  options.svpi_path = invalid.svpi.string();
  options.media_path = (invalid.svpi.parent_path() / kExtractedMediaName).string();
  options.ffprobe_path = "/usr/bin/true";
  options.progress_sink = std::make_shared<svp::builder::NullBuildProgressSink>();
  const auto completed = svp::builder::interlace_complete_identity(options);
  require(!completed.success, "an invalid sidecar is refused");
  require(completed.error_message.find(svp::validation::kCodeEmbeddingRequiredCoverageMissing) !=
              std::string::npos,
          "the refusal names the missing coverage: " + completed.error_message);
}

std::size_t occurrences(const std::string& text, std::string_view part) {
  std::size_t count = 0;
  for (auto at = text.find(part); at != std::string::npos; at = text.find(part, at + part.size())) {
    ++count;
  }
  return count;
}

// An embedded build whose SVPI is finished and only the embedding is left, as
// --resume finds it; the SVPI waiting there cannot pass validation.
void test_refused_embedded_build_names_each_error_once() {
  const ExtractedSvpi invalid("embedded-build-invalid", complete_spec());
  add_shot_without_vector(invalid.svpi);
  const ScratchDirectory scratch("embedded-build");
  const fs::path source = scratch.path() / "clip.mp4";
  const fs::path output = scratch.path() / "clip-embedded.mp4";
  write_test_container(source);
  {
    auto journal = svp::builder::detail::EmbedStepJournal::begin(
        output, svp::builder::RecoveryJournalMode::require_new);
    fs::copy_file(invalid.svpi, journal.work_directory() / "semantic-package.svpi");
    journal.keep_failed();
  }

  svp::builder::EmbeddedTransportBuildOptions build;
  build.svpi_options.source_path = source.string();
  build.svpi_options.ffprobe_path = "/usr/bin/true";
  build.svpi_options.journal_mode = svp::builder::RecoveryJournalMode::resume;
  build.svpi_options.progress_sink = std::make_shared<svp::builder::NullBuildProgressSink>();
  build.output_path = output;
  const auto built = svp::builder::build_embedded_svpi_transport(build);
  require(!built.success && !fs::exists(output), "the embedded build is refused");
  require(test::has_code(built.validation_report.errors,
                         svp::validation::kCodeEmbeddingRequiredCoverageMissing),
          "precondition: the embedding was refused for the missing coverage");
  for (const auto& error : built.validation_report.errors) {
    require(occurrences(built.error_message, error.code + " " + error.path + ": " +
                                                 error.message) == 1,
            "the message lists " + error.code + " once: " + built.error_message);
  }
}

// complete-identity validates the sidecar before it hashes the media. The
// stand-in ffprobe runs between the two and replaces the sidecar with an
// invalid one, so only the rewritten sidecar's own validation can catch it.
void test_refused_identity_rewrite_says_why_and_keeps_the_sidecar() {
  const ExtractedSvpi invalid("identity-invalid", complete_spec());
  add_shot_without_vector(invalid.svpi);

  const ScratchDirectory scratch("identity-refused");
  const fs::path directory = scratch.path() / "videos";
  fs::create_directories(directory);
  const fs::path media = directory / "clip.mp4";
  write_file(media, "media bytes");
  const fs::path svpi = directory / "clip.svpi";
  svp::builder::InterlaceCreateOptions create;
  create.source_path = media.string();
  create.output_path = svpi.string();
  create.ffprobe_path = "/usr/bin/true";
  create.core_only_diagnostic = true;
  create.compute_full_blake3 = false;
  create.progress_sink = std::make_shared<svp::builder::NullBuildProgressSink>();
  require(svp::builder::interlace_create(create).success, "a sidecar with a pending hash");

  const fs::path ffprobe = scratch.path() / "ffprobe";
  write_file(ffprobe, "#!/bin/sh\ncp '" + invalid.svpi.string() + "' '" + svpi.string() + "'\n");
  fs::permissions(ffprobe, fs::perms::owner_all);
  svp::builder::CompleteIdentityOptions options;
  options.svpi_path = svpi.string();
  options.media_path = media.string();
  options.ffprobe_path = ffprobe.string();
  options.progress_sink = std::make_shared<svp::builder::NullBuildProgressSink>();
  const auto completed = svp::builder::interlace_complete_identity(options);

  require(!completed.success && !completed.rebuilt, "an invalid rewrite is not published");
  require(completed.error_message.find(svp::validation::kCodeEmbeddingRequiredCoverageMissing) !=
              std::string::npos,
          "the refusal names the missing coverage: " + completed.error_message);
  require(read_file(svpi) == read_file(invalid.svpi),
          "a refused rewrite leaves the sidecar as it was");
  require_no_draft_left(directory, "refused identity rewrite");
}

void test_discovery_skips_sidecar_drafts() {
  const ScratchDirectory scratch("discovery");
  const fs::path nested = scratch.path() / "nested";
  const fs::path draft_directory =
      nested / (std::string{svp::builder::kSvpiDraftDirectoryPrefix} + "a1b2c3");
  fs::create_directories(draft_directory);
  write_file(draft_directory / svp::builder::kSvpiDraftFileName, "unfinished");
  write_file(draft_directory / "clip.mp4", "unfinished");
  const fs::path published = nested / "clip.svpi";
  write_file(published, "published");
  const auto found = svp::builder::discover_svpi_files(scratch.path(), /*recursive=*/true);
  require(found == std::vector<fs::path>{published},
          "a recursive search finds the published sidecar and not the draft");
  const fs::path media = nested / "clip.mp4";
  write_file(media, "published");
  require(svp::builder::discover_media_files(scratch.path(), /*recursive=*/true) ==
              std::vector<fs::path>{media},
          "a recursive search finds the published media and not the one in the draft folder");
}

}  // namespace

int main() {
  try {
    test_core_only_svpi_runs_no_embedding_checks();
    test_invalid_svpi_never_reaches_an_empty_destination();
    test_invalid_svpi_keeps_the_existing_destination();
    test_valid_svpi_is_published_with_or_without_a_previous_file();
    test_extracted_svpi_passes_embedding_checks();
    test_svpi_reports_missing_coverage();
    test_refused_extraction_says_why_and_keeps_the_destination();
    test_extraction_replaces_the_media_and_the_sidecar();
    test_extraction_that_cannot_move_its_media_keeps_the_sidecar();
    test_refused_identity_rewrite_says_why_and_keeps_the_sidecar();
    test_identity_of_an_invalid_sidecar_names_its_errors();
    test_refused_embedded_build_names_each_error_once();
    test_discovery_skips_sidecar_drafts();
    test_manifest_sections_do_not_decide_the_embedding_checks();
    test_svpi_reports_a_missing_index_table();
    test_svpi_reports_a_mutated_index_row();
    test_svpi_reports_a_mutated_record();
    test_svpi_traverses_the_embedding_block_stream();
    test_embedded_svpi_gets_the_embedding_checks();
    test_svpi_checks_entity_crop_rows();
    test_svpi_checks_transcript_chunk_rows();
    test_svpi_checks_scene_and_shot_rows();
    test_svpi_checks_voice_rows();
    test_profile_mirrors_the_registry();
    test_relocated_identical_vectors_are_structurally_equivalent();
    test_vectors_within_tolerance_are_numerically_equivalent();
    test_vectors_beyond_tolerance_are_not_equivalent();
    test_non_finite_vectors_are_not_equivalent();
    test_matching_non_finite_index_vectors_are_not_equivalent();
    test_missing_mapping_is_not_equivalent();
    test_entity_crop_vectors_are_paired();
    test_transcript_chunk_vectors_are_paired();
    test_scene_and_shot_vectors_are_paired();
    test_voice_vectors_are_paired();
    test_depth_block_locators_stay_exact();
  } catch (const std::exception& error) {
    std::cerr << "FAILED: " << error.what() << '\n';
    return 1;
  }
  std::cout << "svp-svpi-equivalence-embedding-tests passed\n";
  return 0;
}
