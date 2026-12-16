#include "speaker_voice/voice_package_contents.hpp"

#include "svp/package/embedding_coverage_category.hpp"
#include "svp/package/embedding_input_kind.hpp"
#include "svp/package/embedding_record_id.hpp"
#include "svp/package/speaker_voice_embedding_references.hpp"
#include "svp/package/transcript_chunk_records.hpp"
#include "svp/validation/code_registry.hpp"

#include <fstream>
#include <iterator>
#include <stdexcept>
#include <variant>

namespace svp::builder::test {
namespace {

namespace fs = std::filesystem;
using namespace svp::validation::test;
using svp::package::EmbeddingInputKind;
using svp::validation::ValidationFinding;

constexpr std::string_view kTranscriptEntry = "transcript/transcript.json";
constexpr std::string_view kWordsEntry = "transcript/words.jsonl";
constexpr std::string_view kSegmentsEntry = "transcript/speaker_segments.jsonl";
constexpr std::string_view kSpeechRegionsEntry = "transcript/speech_regions.jsonl";
constexpr std::string_view kAudioAbsenceEntry = "media/audio/audio_absence.json";
constexpr std::string_view kWaveformEntry = "media/audio/waveform.jsonl";

std::string read_file(const fs::path& path) {
  std::ifstream input(path, std::ios::binary);
  if (!input) throw std::runtime_error("cannot read " + path.string());
  return {std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
}

void write_file(const fs::path& path, const std::string& bytes) {
  fs::create_directories(path.parent_path());
  std::ofstream(path, std::ios::binary | std::ios::trunc) << bytes;
}

VoicePackageContents staged_contents(const VoiceStaging& staging) {
  const fs::path dir = staging.dir();
  VoicePackageContents contents;
  contents.transcript = nlohmann::json::parse(read_file(dir / kTranscriptEntry));
  contents.words = read_jsonl(dir / kWordsEntry);
  contents.speakers = read_jsonl(dir / svp::audio::kSpeakersEntry);
  contents.segments = read_jsonl(dir / kSegmentsEntry);
  contents.speech_regions = read_jsonl(dir / kSpeechRegionsEntry);
  contents.chunks = svp::package::plan_staged_transcript_chunks(dir).chunks;
  if (fs::exists(dir / svp::audio::kSpeakerVoiceObservationsEntry)) {
    contents.observations = read_jsonl(dir / svp::audio::kSpeakerVoiceObservationsEntry);
  }
  if (fs::exists(dir / "media" / "audio")) {
    for (const auto& file : fs::directory_iterator(dir / "media" / "audio")) {
      const std::string ref = "media/audio/" + file.path().filename().string();
      if (ref == kAudioAbsenceEntry) {
        contents.audio_absence = nlohmann::json::parse(read_file(file.path()));
      } else {
        contents.audio[ref] = read_file(file.path());
      }
    }
  }
  return contents;
}

FixtureRow chunk_row(const svp::package::TranscriptChunk& chunk, std::size_t ordinal) {
  FixtureRow fixture;
  fixture.row.id = svp::package::transcript_chunk_embedding_id(chunk);
  fixture.row.set_id = text_set().id;
  fixture.row.input_kind = EmbeddingInputKind::transcript_chunk;
  fixture.row.input_ref = chunk.id;
  fixture.row.source_order = ordinal;
  fixture.row.time =
      svp::package::EmbeddingInterval{.start_us = chunk.start_us, .end_us = chunk.end_us};
  fixture.vector = unit_vector(text_set().dimension, static_cast<std::uint32_t>(ordinal));
  return fixture;
}

FixtureRow voice_row(const svp::audio::SpeakerVoiceVector& vector, const std::string& set_id) {
  const auto kind = vector.input_kind == svp::audio::kSpeakerVoiceInputKind
                        ? EmbeddingInputKind::speaker_voice
                        : EmbeddingInputKind::speaker_voice_observation;
  FixtureRow fixture;
  fixture.row.id = svp::package::embedding_record_id(kind, vector.input_ref);
  fixture.row.set_id = set_id;
  fixture.row.input_kind = kind;
  fixture.row.input_ref = vector.input_ref;
  fixture.row.source_order = vector.source_order;
  fixture.row.time =
      svp::package::EmbeddingInterval{.start_us = vector.start_us, .end_us = vector.end_us};
  fixture.vector = vector.vector;
  return fixture;
}

void declare_unused_set(const fs::path& staging, const svp::package::EmbeddingSetDescriptor& set) {
  const fs::path path = staging / "embeddings" / "embedding_sets.json";
  auto document = nlohmann::json::parse(read_file(path));
  auto record = document["sets"].front();
  record["id"] = set.id;
  record["modality"] = set.modality;
  record["model_id"] = set.model_id;
  record["model_bundle_id"] = set.model_bundle_id;
  record["model_blake3"] = set.model_blake3;
  record["model_file_blake3"] = set.model_file_blake3;
  record["preprocessing_id"] = set.preprocessing_id;
  record["dimension"] = set.dimension;
  document["sets"].push_back(record);
  write_file(path, document.dump(2) + "\n");
}

}  // namespace

VoicePackageContents voice_package(const VoiceStaging& staging,
                                   const svp::audio::SpeakerVoiceEmbeddingRun& run) {
  VoicePackageContents contents = staged_contents(staging);
  contents.coverage = coverage_record();
  if (!run.processor_record.is_null()) contents.processor = run.processor_record;
  contents.voice_set = {.id = std::string(svp::audio::kVoiceEmbeddingSetId),
                        .modality = std::string(svp::audio::kVoiceEmbeddingModality),
                        .model_id = run.model.model_id,
                        .model_bundle_id = run.model.model_bundle_id,
                        .model_blake3 = run.model.model_blake3,
                        .model_file_blake3 = run.model.model_file_blake3,
                        .preprocessing_id = std::string(svp::audio::kVoicePreprocessingId),
                        .dimension = svp::audio::kVoiceEmbeddingDimension};
  for (const auto& vector : run.vectors) {
    contents.voice_rows.push_back(voice_row(vector, contents.voice_set.id));
  }
  return contents;
}

VoicePackageContents omitted_voice_package(const VoiceStaging& staging) {
  svp::audio::write_speaker_voice_omission(staging.dir());
  VoicePackageContents contents = staged_contents(staging);
  contents.coverage =
      coverage_record({{"speaker_voice", std::string(svp::package::kVoiceEmbeddingsSwitch.flag)}});
  return contents;
}

nlohmann::json& speaker_record(VoicePackageContents& contents, std::string_view id) {
  for (auto& speaker : contents.speakers) {
    if (speaker["id"] == id) return speaker;
  }
  throw std::runtime_error("no speaker " + std::string(id));
}

std::vector<svp::vision::ProducedEmbedding> produced_embeddings(
    const std::vector<FixtureRow>& rows) {
  std::vector<svp::vision::ProducedEmbedding> produced;
  for (const auto& fixture : rows) {
    const auto& interval = std::get<svp::package::EmbeddingInterval>(fixture.row.time);
    produced.push_back(
        {.source_id = fixture.row.input_ref,
         .set_id = fixture.row.set_id,
         .input_kind = std::string(svp::package::embedding_input_kind_name(fixture.row.input_kind)),
         .input_ref = fixture.row.input_ref,
         .source_order = fixture.row.source_order,
         .start_us = interval.start_us,
         .end_us = interval.end_us,
         .vector = fixture.vector});
  }
  return produced;
}

PackageSpec voice_package_spec(const VoicePackageContents& contents) {
  PackageSpec spec;
  spec.rows = complete_rows();
  for (std::size_t ordinal = 0; ordinal < contents.chunks.size(); ++ordinal) {
    spec.rows.push_back(chunk_row(contents.chunks[ordinal], ordinal));
  }
  spec.rows.insert(spec.rows.end(), contents.voice_rows.begin(), contents.voice_rows.end());
  if (!contents.voice_rows.empty()) spec.sets.push_back(contents.voice_set);
  spec.coverage = contents.coverage;
  spec.edit_staging = [&contents](const fs::path& staging) {
    write_file(staging / kTranscriptEntry, contents.transcript.dump());
    write_jsonl(staging / kWordsEntry, contents.words);
    write_jsonl(staging / svp::audio::kSpeakersEntry, contents.speakers);
    write_jsonl(staging / kSegmentsEntry, contents.segments);
    write_jsonl(staging / kSpeechRegionsEntry, contents.speech_regions);
    svp::package::write_transcript_chunk_records(staging, contents.chunks);
    if (contents.observations.has_value()) {
      write_jsonl(staging / svp::audio::kSpeakerVoiceObservationsEntry, *contents.observations);
    }
    // The join's owning references for the committed voice rows.
    if (!contents.voice_rows.empty()) {
      svp::package::apply_speaker_voice_embedding_references(
          staging, produced_embeddings(contents.voice_rows));
    }
    for (const auto& [ref, bytes] : contents.audio) write_file(staging / ref, bytes);
    if (contents.audio_absence.has_value()) {
      write_file(staging / kAudioAbsenceEntry, contents.audio_absence->dump());
    }
    if (!contents.waveform.empty()) write_jsonl(staging / kWaveformEntry, contents.waveform);
    std::vector<nlohmann::json> processors;
    if (contents.processor.has_value()) processors.push_back(*contents.processor);
    write_jsonl(staging / "provenance" / "processors.jsonl", processors);
    auto models = model_hash_records();
    if (!contents.voice_set.id.empty()) {
      models.push_back({{"id", contents.voice_set.model_id},
                        {"model_bundle_id", contents.voice_set.model_bundle_id},
                        {"bundle_blake3", "blake3:" + contents.voice_set.model_blake3}});
    }
    write_jsonl(staging / "provenance" / "model_hashes.jsonl", models);
    if (contents.unused_voice_set) declare_unused_set(staging, contents.voice_set);
  };
  return spec;
}

std::vector<ValidationFinding> voice_findings(const VoicePackageContents& contents,
                                              const std::string& name) {
  return voice_findings_of(build_and_validate(name, voice_package_spec(contents)));
}

std::vector<ValidationFinding> voice_findings_of(const svp::validation::ValidationReport& report) {
  auto findings = embedding_findings(report);
  for (const auto* bucket : {&report.errors, &report.warnings, &report.infos}) {
    for (const auto& finding : *bucket) {
      if (finding.code == svp::validation::kCodeSpeakerVoiceEvidenceInvalid) {
        findings.push_back(finding);
      }
    }
  }
  return findings;
}

std::string describe(const std::vector<ValidationFinding>& findings) {
  std::string text;
  for (const auto& finding : findings) {
    text += "\n  " + finding.code + " " + finding.path + ": " + finding.message;
  }
  return text;
}

}  // namespace svp::builder::test
