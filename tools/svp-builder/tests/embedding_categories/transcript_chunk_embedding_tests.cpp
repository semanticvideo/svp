// Owned by Wave 2 area A (transcript chunks): the area's tests.
//
// RC2 §16.2.5 transcript chunks, end to end: the join unit embeds the staged
// transcript's chunks, the chunk records are staged with their references,
// and the validator recomputes the chunks from the words and requires one
// record, one vector and one index row per chunk.
//
// The builder cases embed with the pinned text model and run only when its
// bundle is cached (SVP_MODEL_CACHE_DIR, or the default model cache); the
// validator cases use made-up vectors and always run.
//
// Memory measurement: with SVP_TEXT_EMBEDDING_MEMORY_TOKENS=<N> set, the
// binary only embeds one input of exactly N tokens (text_embedding_longest_
// input_tokens) with the cached model and exits, so `/usr/bin/time -l` reports
// the peak memory of that one input
// (svp/vision/tasks/embed_text_batch_spec.hpp).

#include "embedding_categories/embedding_category_producers.hpp"
#include "embedding_categories/transcript_chunk_embedding_producer.hpp"
#include "embedding_category_validations.hpp"
#include "embedding_test_package.hpp"

#include "svp/models/cache.hpp"
#include "svp/models/reference_processor_model_ids.hpp"
#include "svp/package/embedding_input_kind.hpp"
#include "svp/package/embedding_record_id.hpp"
#include "svp/package/embedding_reference_writer.hpp"
#include "svp/package/transcript_chunk_embedding_references.hpp"
#include "svp/package/transcript_chunk_policy.hpp"
#include "svp/package/transcript_chunk_records.hpp"
#include "svp/validation/code_registry.hpp"
#include "svp/vision/text_embedding_work.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <map>
#include <mutex>
#include <numeric>
#include <optional>
#include <random>
#include <string>
#include <thread>
#include <vector>

namespace {

namespace fs = std::filesystem;
namespace package = svp::package;
namespace vision = svp::vision;
using namespace svp::validation;
using namespace svp::validation::test;
using Category = package::EmbeddingCoverageCategory;
using package::EmbeddingInputKind;

const std::string kIndexPath = "/embeddings/embeddings.index.jsonl";
const std::string kChunksPath = "/" + std::string(package::kTranscriptChunksPath);
const std::string kCoverageCategoryPath = "/provenance/embedding_coverage.json#/categories/";
constexpr std::string_view kChunkCategory = "transcript_chunk";
constexpr std::string_view kChunkSwitch = "--transcript-chunk-embeddings";

// Spoken words, one sentence per topic, repeated to fill the transcript.
constexpr std::array kCookingWords{"we", "simmer", "the", "tomato", "sauce", "with", "garlic",
                                   "and", "basil", "then", "boil", "the", "pasta", "until",
                                   "tender"};
constexpr std::array kRocketWords{"the", "rocket", "engines", "ignite", "and", "the",
                                  "spacecraft", "climbs", "toward", "orbit", "after",
                                  "liftoff"};

// Enough cooking words that the first chunk holds nothing else, and enough
// rocket words after them for a later chunk.
constexpr std::size_t kCookingUnits =
    package::kTranscriptChunkTargetWords + package::kTranscriptChunkOverlapWords;
constexpr std::size_t kRocketUnits = package::kTranscriptChunkTargetWords;

// A word stream: `cooking` units about cooking, then `rockets` units about a
// launch, each 400 ms long.
std::vector<nlohmann::json> word_records(std::size_t cooking, std::size_t rockets) {
  std::vector<nlohmann::json> words;
  constexpr std::int64_t kWordUs = 400'000;
  for (std::size_t index = 0; index < cooking + rockets; ++index) {
    const char* text = index < cooking ? kCookingWords[index % kCookingWords.size()]
                                       : kRocketWords[(index - cooking) % kRocketWords.size()];
    char id[32];
    std::snprintf(id, sizeof(id), "word_%06zu", index + 1);
    words.push_back({{"id", id},
                     {"text", text},
                     {"start_us", static_cast<std::int64_t>(index) * kWordUs},
                     {"end_us", static_cast<std::int64_t>(index + 1) * kWordUs},
                     {"speaker_id", "speaker_0001"}});
  }
  return words;
}

void write_transcript(const fs::path& staging, std::string_view asr_status,
                      const std::vector<nlohmann::json>& words) {
  fs::create_directories(staging / "transcript");
  std::ofstream(staging / package::kTranscriptMetadataPath)
      << nlohmann::json{{"asr_status", asr_status}, {"word_count", words.size()}}.dump();
  write_jsonl(staging / package::kTranscriptWordsPath, words);
}

std::vector<package::TranscriptChunk> planned_chunks(const std::vector<nlohmann::json>& words) {
  return package::plan_transcript_chunks(package::kTranscriptCompletedAsrStatus,
                                         package::transcript_chunk_words_from_records(words));
}

FixtureRow chunk_row(const package::TranscriptChunk& chunk, std::vector<float> vector,
                     std::uint64_t order) {
  FixtureRow fixture;
  fixture.row.id = package::transcript_chunk_embedding_id(chunk);
  fixture.row.set_id = text_set().id;
  fixture.row.input_kind = EmbeddingInputKind::transcript_chunk;
  fixture.row.input_ref = chunk.id;
  fixture.row.source_order = order;
  fixture.row.time = package::EmbeddingInterval{.start_us = chunk.start_us, .end_us = chunk.end_us};
  fixture.vector = std::move(vector);
  return fixture;
}

std::vector<FixtureRow> chunk_rows(const std::vector<package::TranscriptChunk>& chunks) {
  std::vector<FixtureRow> rows;
  for (std::size_t index = 0; index < chunks.size(); ++index) {
    rows.push_back(chunk_row(chunks[index],
                             unit_vector(text_set().dimension, static_cast<std::uint32_t>(100 + index)),
                             index));
  }
  return rows;
}

// The default fixture plus a transcript of `words` and, unless `chunks` is
// nullopt, its staged chunk records.
PackageSpec transcript_package(const std::vector<nlohmann::json>& words,
                               std::optional<std::vector<package::TranscriptChunk>> chunks,
                               std::vector<FixtureRow> chunk_vectors) {
  PackageSpec spec;
  spec.rows = complete_rows();
  spec.rows.insert(spec.rows.begin(), chunk_vectors.begin(), chunk_vectors.end());
  spec.coverage = coverage_record();
  spec.edit_staging = [words, chunks](const fs::path& staging) {
    write_transcript(staging, package::kTranscriptCompletedAsrStatus, words);
    if (chunks.has_value()) {
      package::write_transcript_chunk_records(staging, *chunks);
    } else {
      fs::remove(staging / package::kTranscriptChunksPath);
    }
  };
  return spec;
}

bool has_code_at(const std::vector<ValidationFinding>& findings, std::string_view code,
                 std::string_view path_prefix) {
  return std::any_of(findings.begin(), findings.end(), [&](const ValidationFinding& finding) {
    return finding.code == code && finding.path.starts_with(path_prefix);
  });
}

// --- validation --------------------------------------------------------------

void test_categories_are_registered() {
  (void)svp::builder::embedding_category_producer_of(Category::transcript_chunk);
  require(embedding_category_validation(Category::transcript_chunk).category ==
              Category::transcript_chunk,
          "transcript_chunk has its validation unit");
  require(package::embedding_coverage_category_info(Category::transcript_chunk).active,
          "transcript_chunk coverage is active");
  std::cout << "registered: PASS\n";
}

void test_chunks_with_vectors_validate() {
  const auto words = word_records(200, 100);
  const auto chunks = planned_chunks(words);
  require(chunks.size() == 2, "300 units make two windows");
  const auto findings =
      embedding_findings(build_and_validate("chunks-valid", transcript_package(words, chunks, chunk_rows(chunks))));
  require(findings.empty(), "one record, vector and index row per chunk validate");
  std::cout << "chunks validate: PASS\n";
}

void test_missing_chunk_vector_fails() {
  const auto words = word_records(200, 100);
  const auto chunks = planned_chunks(words);
  auto rows = chunk_rows(chunks);
  rows.pop_back();
  const auto findings =
      embedding_findings(build_and_validate("chunk-missing", transcript_package(words, chunks, rows)));
  require(has_finding(findings, kCodeEmbeddingRequiredCoverageMissing,
                      kIndexPath + "#" + std::string(kChunkCategory)),
          "a chunk without a vector is missing coverage");
  std::cout << "missing vector: PASS\n";
}

void test_phantom_chunk_fails() {
  const auto words = word_records(200, 100);
  const auto chunks = planned_chunks(words);

  // A chunk record that is no window of the policy.
  auto with_phantom = chunks;
  package::TranscriptChunk phantom = chunks.front();
  phantom.id = "chunk_000002_000003";
  phantom.first_word_id = "word_000002";
  phantom.last_word_id = "word_000003";
  with_phantom.push_back(phantom);
  const auto record_findings = embedding_findings(
      build_and_validate("chunk-phantom-record", transcript_package(words, with_phantom, chunk_rows(chunks))));
  require(has_code_at(record_findings, kCodeEmbeddingRecordInvalid, kChunksPath),
          "a chunk record that is no policy window is invalid");

  // A vector for a chunk that is no window of the policy.
  auto rows = chunk_rows(chunks);
  rows.push_back(chunk_row(phantom, unit_vector(text_set().dimension, 7), rows.size()));
  const auto row_findings =
      embedding_findings(build_and_validate("chunk-phantom-row", transcript_package(words, chunks, rows)));
  require(has_code(row_findings, kCodeEmbeddingRequiredCoverageMissing) ||
              has_code(row_findings, kCodeEmbeddingUnresolvedReference),
          "a vector for no policy window is reported");
  require(!row_findings.empty() &&
              std::all_of(row_findings.begin(), row_findings.end(),
                          [](const ValidationFinding& finding) {
                            return finding.severity == FindingSeverity::error;
                          }),
          "the phantom vector's findings are errors");
  std::cout << "phantom chunk: PASS\n";
}

void test_omission_is_info_until_the_record_is_removed() {
  const auto words = word_records(200, 100);
  PackageSpec omitted = transcript_package(words, std::nullopt, {});
  omitted.coverage = coverage_record({{std::string(kChunkCategory), std::string(kChunkSwitch)}});
  const auto omitted_findings = embedding_findings(build_and_validate("chunk-omitted", omitted));
  require(omitted_findings.size() == 1 &&
              has_finding(omitted_findings, kCodeEmbeddingOmittedByRequest,
                          kCoverageCategoryPath + std::string(kChunkCategory)) &&
              omitted_findings.front().severity == FindingSeverity::info,
          "a recorded omission is one info finding");

  PackageSpec legacy = transcript_package(words, std::nullopt, {});
  legacy.coverage.reset();
  const auto legacy_findings = embedding_findings(build_and_validate("chunk-unrecorded", legacy));
  require(has_finding(legacy_findings, kCodeEmbeddingRequiredCoverageMissing,
                      kIndexPath + "#" + std::string(kChunkCategory)),
          "without the record the chunks are missing coverage");
  std::cout << "omission: PASS\n";
}

void test_empty_transcript_passes() {
  const auto findings = embedding_findings(
      build_and_validate("chunk-empty", transcript_package({}, std::vector<package::TranscriptChunk>{}, {})));
  require(findings.empty(), "a completed transcript without words needs no chunk vectors");
  const auto absent_layer =
      embedding_findings(build_and_validate("chunk-layer-absent", transcript_package({}, std::nullopt, {})));
  require(has_finding(absent_layer, kCodeEmbeddingRequiredCoverageMissing,
                      kIndexPath + "#" + std::string(kChunkCategory)),
          "an enabled category without its chunk layer is missing coverage");
  std::cout << "empty transcript: PASS\n";
}

void test_blocked_transcript_is_missing_coverage() {
  PackageSpec spec;
  spec.rows = complete_rows();
  spec.coverage = coverage_record();
  spec.edit_staging = [](const fs::path& staging) {
    write_transcript(staging, "blocked", {});
    package::write_transcript_chunk_records(staging, {});
  };
  const auto findings = embedding_findings(build_and_validate("chunk-blocked", spec));
  require(has_finding(findings, kCodeEmbeddingRequiredCoverageMissing,
                      kIndexPath + "#" + std::string(kChunkCategory)),
          "a blocked transcript never establishes zero chunks");
  std::cout << "blocked transcript: PASS\n";
}

// --- chunk records and references ---------------------------------------------

svp::vision::ProducedEmbedding produced_chunk(const package::TranscriptChunk& chunk) {
  return {.source_id = chunk.id,
          .set_id = std::string(vision::kTextEmbeddingSetId),
          .input_kind = std::string(kChunkCategory),
          .input_ref = chunk.id,
          .start_us = chunk.start_us,
          .end_us = chunk.end_us,
          .vector = unit_vector(vision::kTextEmbeddingDimension, 3)};
}

struct Staging {
  fs::path path = fs::temp_directory_path() /
                  ("svp-chunk-staging-" + std::to_string(std::random_device{}()));
  Staging() { fs::create_directories(path); }
  ~Staging() {
    std::error_code ignored;
    fs::remove_all(path, ignored);
  }
};

void test_references_stage_records_only_for_committed_chunks() {
  const Staging staging;
  const auto words = word_records(200, 100);
  write_transcript(staging.path, package::kTranscriptCompletedAsrStatus, words);
  const auto chunks = planned_chunks(words);

  std::vector<vision::ProducedEmbedding> partial{produced_chunk(chunks.front())};
  bool refused = false;
  try {
    package::apply_transcript_chunk_embedding_references(staging.path, partial);
  } catch (const package::EmbeddingReferenceError&) {
    refused = true;
  }
  require(refused && !fs::exists(staging.path / package::kTranscriptChunksPath),
          "a chunk without a committed vector stages no chunk records");

  std::vector<vision::ProducedEmbedding> committed;
  for (const auto& chunk : chunks) committed.push_back(produced_chunk(chunk));
  package::apply_transcript_chunk_embedding_references(staging.path, committed);
  const auto records = read_jsonl(staging.path / package::kTranscriptChunksPath);
  require(records.size() == chunks.size(), "one chunk record per chunk");
  for (std::size_t index = 0; index < chunks.size(); ++index) {
    require(records[index].at("id") == chunks[index].id &&
                records[index].at("embedding_ref") ==
                    package::embedding_record_id(EmbeddingInputKind::transcript_chunk,
                                                 chunks[index].id),
            "each chunk record references its committed vector");
  }

  write_transcript(staging.path, "blocked", {});
  package::apply_transcript_chunk_embedding_references(staging.path, {});
  require(fs::exists(staging.path / package::kTranscriptChunksPath) &&
              read_jsonl(staging.path / package::kTranscriptChunksPath).empty(),
          "a blocked transcript stages an empty chunk layer");
  std::cout << "references: PASS\n";
}

// --- builder, with the cached text model ----------------------------------------

std::optional<fs::path> cached_text_model() {
  const fs::path cache = svp::models::model_cache_root();
  if (!fs::exists(cache / svp::models::kNomicEmbedTextV15ModelId / "model.svpmodel.json")) {
    return std::nullopt;
  }
  return cache;
}

vision::SearchDocumentEmbeddingRequest request_for(const fs::path& cache) {
  vision::SearchDocumentEmbeddingRequest request;
  request.model_cache_root = cache;
  request.threads = {.intra_op = 2, .inter_op = 1};
  return request;
}

double cosine(const std::vector<float>& left, const std::vector<float>& right) {
  double dot = 0.0;
  for (std::size_t index = 0; index < left.size(); ++index) dot += double{left[index]} * right[index];
  return dot;
}

// Embeds each item on its own thread, the last item first: an item starts only
// when every later one has finished. `completed` receives the item indices in
// completion order.
std::vector<vision::TextEmbeddingOutcome> embed_last_item_first(
    const vision::LoadedTextEmbeddingModel& model,
    const std::vector<vision::TextEmbeddingItem>& items, std::uint32_t embedding_dim,
    std::vector<std::size_t>& completed) {
  std::vector<vision::TextEmbeddingOutcome> outcomes(items.size());
  std::mutex mutex;
  std::condition_variable finished;
  std::vector<std::thread> workers;
  for (std::size_t index = 0; index < items.size(); ++index) {
    workers.emplace_back([&, index] {
      std::unique_lock lock(mutex);
      finished.wait(lock, [&] { return completed.size() == items.size() - 1 - index; });
      lock.unlock();
      vision::TextEmbeddingOutcome outcome =
          vision::embed_text_item(model.session, model.tokenizer, items[index], embedding_dim);
      lock.lock();
      outcomes[index] = std::move(outcome);
      completed.push_back(index);
      finished.notify_all();
    });
  }
  for (std::thread& worker : workers) worker.join();
  return outcomes;
}

void test_build_and_meaning_search(const fs::path& cache) {
  const Staging staging;
  const auto words = word_records(kCookingUnits, kRocketUnits);
  write_transcript(staging.path, package::kTranscriptCompletedAsrStatus, words);
  const auto chunks = planned_chunks(words);

  const vision::EmbeddingGenerationResult local =
      svp::builder::embed_transcript_chunks(staging.path, request_for(cache));
  require(local.blocker.empty() && local.embeddings.size() == chunks.size() &&
              local.sets.size() == 1 && local.sets.front().id == vision::kTextEmbeddingSetId &&
              local.sets.front().preprocessing_id == vision::kTextEmbeddingPreprocessingId,
          "one search-document vector per chunk in the text set");
  for (std::size_t index = 0; index < chunks.size(); ++index) {
    const auto& embedding = local.embeddings[index];
    require(embedding.input_kind == kChunkCategory && embedding.input_ref == chunks[index].id &&
                embedding.source_id == chunks[index].id && embedding.source_order == index &&
                embedding.start_us == chunks[index].start_us &&
                embedding.end_us == chunks[index].end_us,
            "each vector names its chunk and the chunk's interval");
  }

  // The built package validates with the producer's vectors.
  std::vector<FixtureRow> rows;
  for (std::size_t index = 0; index < chunks.size(); ++index) {
    rows.push_back(chunk_row(chunks[index], local.embeddings[index].vector, index));
  }
  const auto findings = embedding_findings(
      build_and_validate("chunk-built", transcript_package(words, chunks, rows)));
  require(findings.empty(), "the built chunks validate");

  const auto loaded = vision::load_text_embedding_model(
      cache, std::string(svp::models::kNomicEmbedTextV15ModelId), "cpu",
      {.intra_op = 2, .inter_op = 1});
  require(loaded.model.has_value(), "the text model loads");

  // Dispatched work completes last item first; IDs, order and vectors do not
  // depend on it.
  std::string seen_producer;
  std::size_t seen_tokens = 0;
  std::vector<std::size_t> completed;
  vision::SearchDocumentEmbeddingRequest dispatched = request_for(cache);
  dispatched.dispatcher = [&](const vision::TextEmbeddingDispatch& dispatch,
                              const vision::DispatchedModel&, std::uint32_t embedding_dim,
                              const std::function<void(std::size_t, std::size_t)>&)
      -> std::optional<std::vector<vision::TextEmbeddingOutcome>> {
    seen_producer = std::string(dispatch.producer);
    seen_tokens = dispatch.longest_input_tokens.size();
    return embed_last_item_first(*loaded.model, dispatch.items, embedding_dim, completed);
  };
  const vision::EmbeddingGenerationResult reordered =
      svp::builder::embed_transcript_chunks(staging.path, dispatched);
  require(seen_producer == kChunkCategory && seen_tokens == chunks.size(),
          "the dispatch names the transcript_chunk producer and each item's tokens");
  require(completed.size() > 1 && completed.size() == chunks.size() &&
              std::is_sorted(completed.rbegin(), completed.rend()),
          "the dispatched chunks completed last first");
  require(reordered.embeddings == local.embeddings && reordered.sets == local.sets,
          "completion order changes no ID, order or vector");

  // A meaning query resolves to a chunk about it and through the chunk to its
  // words. The first chunk has no words about the launch, so a search that
  // ignores meaning does not pass by returning it.
  const auto records = read_jsonl(staging.path / package::kTranscriptWordsPath);
  const auto spoken_in = [&](const package::TranscriptChunk& chunk, std::string_view word) {
    for (std::size_t record = chunk.first_record; record <= chunk.last_record; ++record) {
      if (records.at(record).at("text").get<std::string>() == word) return true;
    }
    return false;
  };
  require(!spoken_in(chunks.front(), "spacecraft") && !spoken_in(chunks.front(), "liftoff"),
          "the first chunk is only about cooking");
  const auto query = vision::embed_text(loaded.model->session, loaded.model->tokenizer, "query",
                                        "spacecraft launch into orbit",
                                        vision::TextEmbeddingRole::search_query,
                                        vision::kTextEmbeddingDimension);
  require(query.error.empty(), "the query embeds");
  std::size_t best = 0;
  for (std::size_t index = 1; index < local.embeddings.size(); ++index) {
    if (cosine(query.vector, local.embeddings[index].vector) >
        cosine(query.vector, local.embeddings[best].vector)) {
      best = index;
    }
  }
  const package::TranscriptChunk& hit = chunks.at(best);
  require(records.at(hit.first_record).at("id") == hit.first_word_id &&
              records.at(hit.last_record).at("id") == hit.last_word_id,
          "the hit's word bounds resolve to word records");
  require(spoken_in(hit, "spacecraft") && spoken_in(hit, "liftoff"),
          "the meaning hit resolves to the words about the launch");
  std::cout << "build and meaning search: PASS\n";
}

// The byte bound the calibration workload uses never undercounts the
// tokenizer, on scripts whose normalization decomposes or expands.
void test_token_bound(const fs::path& cache) {
  const auto loaded = vision::load_text_embedding_model(
      cache, std::string(svp::models::kNomicEmbedTextV15ModelId), "cpu",
      {.intra_op = 1, .inter_op = 1});
  require(loaded.model.has_value(), "the text model loads");
  const std::array texts{
      std::string("Total: $1,234 (approx.)"),
      std::string("Caf\u00e9 cr\u00e8me br\u00fbl\u00e9e \u00c5ngstr\u00f6m"),
      std::string("\u6771\u4eac\u3067\u4f1a\u8b70\u304c\u3042\u308a\u307e\u3059"),
      std::string("\ud55c\uad6d\uc5b4 \ud14c\uc2a4\ud2b8 \ubb38\uc7a5"),
      std::string("\u1f82\u1f00\u03b9 \u0390 \u0130stanbul"),
      std::string("\u0645\u0631\u062d\u0628\u0627 \u0628\u0627\u0644\u0639\u0627\u0644\u0645"),
      std::string("\U0001F680\U0001F30D!!! ... ---"),
      std::string(300, 'x')};
  for (const std::string& text : texts) {
    require(vision::text_embedding_longest_input_tokens(loaded.model->tokenizer, text,
                                                        vision::TextEmbeddingRole::search_document) <=
                vision::text_embedding_input_token_bound(text,
                                                         vision::TextEmbeddingRole::search_document),
            "the byte bound covers the tokenizer's count");
  }
  std::cout << "token bound: PASS\n";
}

// One input of exactly `tokens` tokens, for the memory measurement.
int measure_one_input(const fs::path& cache, std::size_t tokens) {
  const auto loaded = vision::load_text_embedding_model(
      cache, std::string(svp::models::kNomicEmbedTextV15ModelId), "cpu",
      {.intra_op = 4, .inter_op = 1});
  require(loaded.model.has_value(), "the text model loads");
  // "word" is one token: fill the input after [CLS], the prefix and [SEP].
  const std::size_t framing = vision::text_embedding_longest_input_tokens(
      loaded.model->tokenizer, "", vision::TextEmbeddingRole::search_document);
  std::string text;
  for (std::size_t word = framing; word < tokens; ++word) {
    text += text.empty() ? "word" : " word";
  }
  const std::size_t actual = vision::text_embedding_longest_input_tokens(
      loaded.model->tokenizer, text, vision::TextEmbeddingRole::search_document);
  const auto outcome = vision::embed_text_item(loaded.model->session, loaded.model->tokenizer,
                                               {.id = "measure", .text = text},
                                               vision::kTextEmbeddingDimension);
  std::cout << "measured input tokens: " << actual << " error: '" << outcome.error << "'\n";
  return outcome.error.empty() && actual == tokens ? 0 : 1;
}

}  // namespace

int main() {
  try {
    if (const char* measure = std::getenv("SVP_TEXT_EMBEDDING_MEMORY_TOKENS")) {
      const auto cache = cached_text_model();
      require(cache.has_value(), "the measurement needs the cached text model");
      return measure_one_input(*cache, static_cast<std::size_t>(std::stoull(measure)));
    }
    test_categories_are_registered();
    test_chunks_with_vectors_validate();
    test_missing_chunk_vector_fails();
    test_phantom_chunk_fails();
    test_omission_is_info_until_the_record_is_removed();
    test_empty_transcript_passes();
    test_blocked_transcript_is_missing_coverage();
    test_references_stage_records_only_for_committed_chunks();
    if (const auto cache = cached_text_model()) {
      test_build_and_meaning_search(*cache);
      test_token_bound(*cache);
    } else {
      std::cout << "build and meaning search: not run (no cached "
                << svp::models::kNomicEmbedTextV15ModelId << " bundle)\n";
    }
  } catch (const std::exception& error) {
    std::cerr << "FAILED: " << error.what() << '\n';
    return 1;
  }
  return 0;
}
