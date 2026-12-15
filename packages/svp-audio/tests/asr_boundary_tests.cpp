#include "audio_test_support.hpp"
#include "svp/audio/asr_chunk_context.hpp"

void test_asr_chunk_plan_produces_correct_overlapping_chunks() {
  const svp::audio::AsrChunkPlanResult plan =
      svp::audio::build_asr_chunk_plan(65000000, 30000000, 5000000);
  const nlohmann::json encoded = svp::audio::asr_chunk_plan_to_json(plan);

  assert(encoded["chunk_count"] == 3);
  assert(encoded["chunk_duration_us"] == 30000000);
  assert(encoded["overlap_us"] == 5000000);
  assert(encoded["total_duration_us"] == 65000000);

  assert(plan.chunks.size() == 3);
  assert(plan.chunks[0].source_start_us == 0);
  assert(plan.chunks[0].source_end_us == 30000000);
  assert(plan.chunks[0].overlap_before_us == 0);
  assert(plan.chunks[0].overlap_after_us == 5000000);
  assert(plan.chunks[0].chunk_id == "asr_chunk_000000");
  assert(plan.chunks[0].output_ref == "transcript/words.chunk_000000.jsonl");

  assert(plan.chunks[1].source_start_us == 25000000);
  assert(plan.chunks[1].source_end_us == 55000000);
  assert(plan.chunks[1].overlap_before_us == 5000000);
  assert(plan.chunks[1].overlap_after_us == 5000000);

  assert(plan.chunks[2].source_start_us == 50000000);
  assert(plan.chunks[2].source_end_us == 65000000);
  assert(plan.chunks[2].overlap_before_us == 5000000);
  assert(plan.chunks[2].overlap_after_us == 0);
}

void test_asr_chunk_plan_zero_duration_produces_no_chunks() {
  const svp::audio::AsrChunkPlanResult plan =
      svp::audio::build_asr_chunk_plan(0, 30000000, 5000000);
  assert(plan.chunks.empty());
}

void test_asr_chunk_plan_rejects_bad_parameters() {
  bool threw = false;
  try {
    (void)svp::audio::build_asr_chunk_plan(-1, 30000000, 5000000);
  } catch (const std::invalid_argument&) {
    threw = true;
  }
  assert(threw);

  threw = false;
  try {
    (void)svp::audio::build_asr_chunk_plan(1000000, 0, 5000000);
  } catch (const std::invalid_argument&) {
    threw = true;
  }
  assert(threw);

  threw = false;
  try {
    (void)svp::audio::build_asr_chunk_plan(1000000, 30000000, 30000000);
  } catch (const std::invalid_argument&) {
    threw = true;
  }
  assert(threw);
}

void test_asr_chunk_plan_exact_multiple_has_no_trailing_chunk() {
  const svp::audio::AsrChunkPlanResult plan =
      svp::audio::build_asr_chunk_plan(60000000, 30000000, 0);
  assert(plan.chunks.size() == 2);
  assert(plan.chunks[0].source_start_us == 0);
  assert(plan.chunks[0].source_end_us == 30000000);
  assert(plan.chunks[1].source_start_us == 30000000);
  assert(plan.chunks[1].source_end_us == 60000000);
  assert(plan.chunks[1].overlap_before_us == 0);
  assert(plan.chunks[1].overlap_after_us == 0);
}

void test_asr_chunk_context_uses_declared_overlap_as_decoder_preroll() {
  const auto plan =
      svp::audio::build_asr_chunk_plan(30000000, 15000000, 2000000);
  assert(plan.chunks.size() == 3);

  const auto first = svp::audio::plan_asr_chunk_context(plan.chunks[0]);
  assert(first.slice_start_us == 0);
  assert(first.slice_end_us == 15000000);
  assert(first.nominal_start_offset_us == 0);

  const auto second = svp::audio::plan_asr_chunk_context(plan.chunks[1]);
  assert(second.slice_start_us == 11000000);
  assert(second.slice_end_us == 28000000);
  assert(second.nominal_start_offset_us == 2000000);
}

void test_asr_chunk_context_discards_preroll_words_and_restores_local_time() {
  const auto plan =
      svp::audio::build_asr_chunk_plan(30000000, 15000000, 2000000);
  const auto context = svp::audio::plan_asr_chunk_context(plan.chunks[1]);
  const std::vector<svp::audio::AsrWord> decoded = {
      {"context", 500000, 1500000, 0.8, 0},
      {"crossing", 1800000, 2400000, 0.9, 0},
      {"retained", 3000000, 3500000, 0.9, 0},
  };

  const auto retained = svp::audio::retain_nominal_chunk_words(
      decoded, context, plan.chunks[1], 1);
  assert(retained.size() == 2);
  assert(retained[0].text == "crossing");
  assert(retained[0].start_us == 0);
  assert(retained[0].end_us == 400000);
  assert(retained[0].chunk_ordinal == 1);
  assert(retained[1].text == "retained");
  assert(retained[1].start_us == 1000000);
  assert(retained[1].end_us == 1500000);
}

namespace {

std::vector<std::string> texts_kept_at_chunk_end(
    std::vector<svp::audio::AsrWord> words, std::size_t expected_dropped) {
  const std::size_t dropped =
      svp::audio::drop_words_collapsed_at_chunk_end(words);
  assert(dropped == expected_dropped);
  std::vector<std::string> texts;
  for (const svp::audio::AsrWord& word : words) texts.push_back(word.text);
  return texts;
}

}  // namespace

void test_asr_chunk_end_drops_words_collapsed_onto_the_last_timed_word() {
  using Texts = std::vector<std::string>;
  // Collapsed onto the last timed word, and after it.
  assert((texts_kept_at_chunk_end({{"a", 0, 100, 0.9, 0},
                                   {"b", 200, 200, 0.9, 0},
                                   {"c", 200, 200, 0.9, 0},
                                   {"d", 200, 300, 0.9, 0},
                                   {"e", 300, 300, 0.9, 0}},
                                  3) == Texts{"a", "d"}));
  // A word also collapses when its successor starts at its own start.
  assert((texts_kept_at_chunk_end({{"a", 0, 100, 0.9, 0},
                                   {"b", 200, 300, 0.9, 0},
                                   {"c", 200, 300, 0.9, 0}},
                                  1) == Texts{"a", "c"}));
  // Nothing was timed at all.
  assert(texts_kept_at_chunk_end({{"a", 100, 100, 0.9, 0}, {"b", 100, 100, 0.9, 0}}, 2)
             .empty());
  assert(texts_kept_at_chunk_end({}, 0).empty());
}

void test_asr_chunk_end_keeps_words_collapsed_before_later_speech() {
  using Texts = std::vector<std::string>;
  assert((texts_kept_at_chunk_end({{"a", 0, 0, 0.9, 0},
                                   {"b", 0, 100, 0.9, 0},
                                   {"c", 200, 200, 0.9, 0},
                                   {"d", 200, 300, 0.9, 0},
                                   {"e", 300, 400, 0.9, 0}},
                                  0) == Texts{"a", "b", "c", "d", "e"}));
  // Out of order is not collapsed: "b" has time of its own, whether or not the
  // last word has any.
  assert((texts_kept_at_chunk_end({{"a", 0, 100, 0.9, 0},
                                   {"b", 500, 900, 0.9, 0},
                                   {"c", 400, 1000, 0.9, 0}},
                                  0) == Texts{"a", "b", "c"}));
  assert((texts_kept_at_chunk_end({{"a", 0, 100, 0.9, 0},
                                   {"b", 500, 900, 0.9, 0},
                                   {"c", 400, 400, 0.9, 0}},
                                  1) == Texts{"a", "b"}));
  // It collapsed before the last timed word, not onto it.
  assert((texts_kept_at_chunk_end({{"a", 100, 100, 0.9, 0}, {"b", 200, 300, 0.9, 0}}, 0) ==
          Texts{"a", "b"}));
}

void test_overlap_reconciliation_deduplicates_boundary_words() {
  svp::audio::AsrChunkPlanResult plan =
      svp::audio::build_asr_chunk_plan(30000000, 20000000, 5000000);
  assert(plan.chunks.size() == 2);
  assert(plan.chunks[0].source_start_us == 0);
  assert(plan.chunks[0].source_end_us == 20000000);
  assert(plan.chunks[1].source_start_us == 15000000);
  assert(plan.chunks[1].source_end_us == 30000000);
  assert(plan.chunks[1].overlap_before_us == 5000000);

  std::vector<std::vector<svp::audio::AsrWord>> chunk_words(2);

  chunk_words[0].push_back({"hello", 1000000, 1500000, 0.9, 0});
  chunk_words[0].push_back({"world", 16000000, 16500000, 0.9, 0});
  chunk_words[0].push_back({"overlap_word", 17000000, 17500000, 0.85, 0});

  chunk_words[1].push_back({"overlap_word", 17000000 - 15000000, 17500000 - 15000000, 0.85, 1});
  chunk_words[1].push_back({"final", 25000000 - 15000000, 26000000 - 15000000, 0.9, 1});

  std::vector<svp::audio::AsrWord> reconciled =
      svp::audio::reconcile_overlapping_chunks(chunk_words, plan.chunks);

  assert(reconciled.size() == 4);
  assert(reconciled[0].text == "hello");
  assert(reconciled[0].start_us == 1000000);
  assert(reconciled[1].text == "world");
  assert(reconciled[1].start_us == 16000000);
  assert(reconciled[2].text == "overlap_word");
  assert(reconciled[2].start_us == 17000000);
  assert(reconciled[3].text == "final");
  assert(reconciled[3].start_us == 25000000);
}

void test_overlap_reconciliation_duplicate_in_actual_overlap_region() {
  svp::audio::AsrChunkPlanResult plan =
      svp::audio::build_asr_chunk_plan(30000000, 20000000, 5000000);
  assert(plan.chunks[1].source_start_us == 15000000);
  assert(plan.chunks[1].overlap_before_us == 5000000);

  std::vector<std::vector<svp::audio::AsrWord>> chunk_words(2);
  chunk_words[0].push_back({"alpha", 16000000, 16500000, 0.9, 0});
  chunk_words[1].push_back({"alpha", 16000000 - 15000000, 16500000 - 15000000, 0.9, 1});
  chunk_words[1].push_back({"beta", 22000000 - 15000000, 23000000 - 15000000, 0.9, 1});

  std::vector<svp::audio::AsrWord> reconciled =
      svp::audio::reconcile_overlapping_chunks(chunk_words, plan.chunks);

  assert(reconciled.size() == 2);
  assert(reconciled[0].text == "alpha");
  assert(reconciled[0].start_us == 16000000);
  assert(reconciled[1].text == "beta");
  assert(reconciled[1].start_us == 22000000);
}

void test_overlap_reconciliation_word_start_equals_prior_end_at_boundary() {
  svp::audio::AsrChunkPlanResult plan =
      svp::audio::build_asr_chunk_plan(30000000, 20000000, 5000000);

  std::vector<std::vector<svp::audio::AsrWord>> chunk_words(2);
  chunk_words[0].push_back({"first", 16000000, 17000000, 0.9, 0});
  chunk_words[1].push_back({"first", 16000000 - 15000000, 17000000 - 15000000, 0.9, 1});
  chunk_words[1].push_back({"second", 17000000 - 15000000, 18000000 - 15000000, 0.9, 1});

  std::vector<svp::audio::AsrWord> reconciled =
      svp::audio::reconcile_overlapping_chunks(chunk_words, plan.chunks);

  assert(reconciled.size() == 2);
  assert(reconciled[0].text == "first");
  assert(reconciled[0].start_us == 16000000);
  assert(reconciled[0].end_us == 17000000);
  assert(reconciled[1].text == "second");
  assert(reconciled[1].start_us == 17000000);
  assert(reconciled[1].end_us == 18000000);
}

void test_overlap_reconciliation_shifted_token_inside_overlap() {
  svp::audio::AsrChunkPlanResult plan =
      svp::audio::build_asr_chunk_plan(30000000, 20000000, 5000000);

  std::vector<std::vector<svp::audio::AsrWord>> chunk_words(2);
  chunk_words[0].push_back({"original", 17000000, 17500000, 0.9, 0});
  chunk_words[1].push_back({"shifted", 17200000 - 15000000, 17700000 - 15000000, 0.85, 1});
  chunk_words[1].push_back({"after", 21000000 - 15000000, 22000000 - 15000000, 0.9, 1});

  std::vector<svp::audio::AsrWord> reconciled =
      svp::audio::reconcile_overlapping_chunks(chunk_words, plan.chunks);

  assert(reconciled.size() == 2);
  assert(reconciled[0].text == "original");
  assert(reconciled[0].start_us == 17000000);
  assert(reconciled[1].text == "after");
  assert(reconciled[1].start_us == 21000000);
}

void test_overlap_reconciliation_retains_continuation_after_content_anchor() {
  const auto plan =
      svp::audio::build_asr_chunk_plan(30000000, 15000000, 2000000);
  std::vector<std::vector<svp::audio::AsrWord>> chunk_words(3);
  chunk_words[0] = {
      {"service", 12000000, 12500000, 0.9, 0},
      {"strategy", 12500000, 13000000, 0.9, 0},
      {"by", 13500000, 14000000, 0.9, 0},
      {"sub", 14000000, 14500000, 0.9, 0},
      {"renovate", 14500000, 15000000, 0.9, 0},
  };
  chunk_words[1] = {
      {"service", 0, 400000, 0.9, 1},
      {"strategy", 400000, 800000, 0.9, 1},
      {"by", 800000, 1000000, 0.9, 1},
      {"sub", 1000000, 1200000, 0.9, 1},
      {"rent", 1200000, 1400000, 0.9, 1},
      {"it", 1400000, 1600000, 0.9, 1},
      {"out", 1600000, 1800000, 0.9, 1},
      {"refinance", 1800000, 2300000, 0.9, 1},
  };

  const auto reconciled =
      svp::audio::reconcile_overlapping_chunks(chunk_words, plan.chunks);
  // Chunk 0's "renovate" is its cut-off copy of "rent it out": dropped, not
  // kept at zero length. The anchor's "sub" ends where "rent" starts.
  assert(reconciled.size() == 8);
  assert(reconciled[3].text == "sub");
  assert(reconciled[3].end_us == 14200000);
  assert(reconciled[4].text == "rent");
  assert(reconciled[5].text == "it");
  assert(reconciled[6].text == "out");
  assert(reconciled[7].text == "refinance");
  for (std::size_t i = 1; i < reconciled.size(); ++i) {
    assert(reconciled[i].start_us >= reconciled[i - 1].end_us);
  }
  for (const auto& word : reconciled) assert(word.end_us > word.start_us);
}

void test_overlap_reconciliation_empty_token_breaks_content_anchor() {
  const auto plan =
      svp::audio::build_asr_chunk_plan(30000000, 20000000, 5000000);
  std::vector<std::vector<svp::audio::AsrWord>> chunk_words(2);
  chunk_words[0] = {
      {"one", 16000000, 16500000, 0.9, 0},
      {"two", 16500000, 17000000, 0.9, 0},
      {"three", 17000000, 17500000, 0.9, 0},
      {"...", 17500000, 18000000, 0.9, 0},
      {"four", 18000000, 18500000, 0.9, 0},
  };
  chunk_words[1] = {
      {"one", 1000000, 1500000, 0.9, 1},
      {"two", 1500000, 2000000, 0.9, 1},
      {"three", 2000000, 2500000, 0.9, 1},
      {"four", 3000000, 3500000, 0.9, 1},
      {"new", 6000000, 6500000, 0.9, 1},
  };

  const auto reconciled =
      svp::audio::reconcile_overlapping_chunks(chunk_words, plan.chunks);
  assert(reconciled.back().text == "new");
  assert(reconciled.back().start_us == 21000000);
}

void test_overlap_reconciliation_skips_lcs_after_empty_chunk() {
  const auto plan =
      svp::audio::build_asr_chunk_plan(30000000, 15000000, 2000000);
  std::vector<std::vector<svp::audio::AsrWord>> chunk_words(3);
  chunk_words[0] = {
      {"same", 1000000, 1500000, 0.9, 0},
      {"four", 1500000, 2000000, 0.9, 0},
      {"word", 2000000, 2500000, 0.9, 0},
      {"phrase", 2500000, 3000000, 0.9, 0},
  };
  chunk_words[2] = {
      {"same", 0, 500000, 0.9, 2},
      {"four", 500000, 1000000, 0.9, 2},
      {"word", 1000000, 1500000, 0.9, 2},
      {"phrase", 1500000, 2000000, 0.9, 2},
  };

  const auto reconciled =
      svp::audio::reconcile_overlapping_chunks(chunk_words, plan.chunks);
  assert(reconciled.size() == 8);
  assert(reconciled[4].chunk_ordinal == 2);
  assert(reconciled[4].start_us == plan.chunks[2].source_start_us);
}

void test_overlap_reconciliation_no_false_dedepe_outside_overlap() {
  svp::audio::AsrChunkPlanResult plan =
      svp::audio::build_asr_chunk_plan(30000000, 20000000, 5000000);
  assert(plan.chunks[1].source_start_us == 15000000);
  assert(plan.chunks[1].overlap_before_us == 5000000);

  std::vector<std::vector<svp::audio::AsrWord>> chunk_words(2);
  chunk_words[0].push_back({"early", 1000000, 2000000, 0.9, 0});
  chunk_words[0].push_back({"mid", 12000000, 13000000, 0.9, 0});
  chunk_words[1].push_back({"mid_dup", 12000000 - 15000000, 13000000 - 15000000, 0.9, 1});
  chunk_words[1].push_back({"late", 25000000 - 15000000, 26000000 - 15000000, 0.9, 1});

  std::vector<svp::audio::AsrWord> reconciled =
      svp::audio::reconcile_overlapping_chunks(chunk_words, plan.chunks);

  assert(reconciled.size() == 3);
  assert(reconciled[0].text == "early");
  assert(reconciled[0].start_us == 1000000);
  assert(reconciled[1].text == "mid");
  assert(reconciled[1].start_us == 12000000);
  assert(reconciled[2].text == "late");
  assert(reconciled[2].start_us == 25000000);
}

void test_overlap_reconciliation_empty_chunks() {
  svp::audio::AsrChunkPlanResult plan =
      svp::audio::build_asr_chunk_plan(30000000, 20000000, 5000000);
  std::vector<std::vector<svp::audio::AsrWord>> chunk_words(2);
  std::vector<svp::audio::AsrWord> reconciled =
      svp::audio::reconcile_overlapping_chunks(chunk_words, plan.chunks);
  assert(reconciled.empty());
}

void test_asr_model_present_vs_verified_distinction() {
  const std::filesystem::path root =
      std::filesystem::temp_directory_path() / "svp-asr-model-verify-test";
  std::filesystem::remove_all(root);
  std::filesystem::create_directories(root / "model_whisper_small_en");

  const std::string model_id = "model_whisper_small_en";

  assert(svp::audio::check_asr_model_in_cache(model_id, root) == false);
  assert(svp::audio::verify_asr_model_files(model_id, root) == false);

  {
    std::ofstream manifest(root / "model_whisper_small_en" / "model.svpmodel.json");
    manifest << R"({"schema_version":"svp-model-bundle-1",)"
             << R"("model_bundle_id":"model_whisper_small_en@v1+blake3_000000000000",)"
             << R"("model_id":")" << model_id << R"(","model_version":"v1",)"
             << R"("bundle_blake3":"blake3:0000000000000000000000000000000000000000000000000000000000000000",)"
             << R"("runtime":"whisper.cpp","format":"ggml","license":"MIT",)"
             << R"("supported_execution_providers":["cpu"],)"
             << R"("files":[{"path":"ggml-small.en.bin","role":"weights",)"
             << R"("blake3":"blake3:0000000000000000000000000000000000000000000000000000000000000000"}],)"
             << R"("input_contract":{},"output_contract":{},)"
             << R"("preprocessor_contract":{},"postprocessor_contract":{}})";
  }

  assert(svp::audio::check_asr_model_in_cache(model_id, root) == true);
  assert(svp::audio::verify_asr_model_files(model_id, root) == false);

  {
    std::ofstream model_file(root / "model_whisper_small_en" /
                             "ggml-small.en.bin");
    model_file << "dummy";
  }

  assert(svp::audio::check_asr_model_in_cache(model_id, root) == true);
  assert(svp::audio::verify_asr_model_files(model_id, root) == true);

  std::filesystem::remove_all(root);
}

void test_asr_execution_boundary_blocked_when_model_missing() {
  svp::audio::AsrChunkPlanResult plan =
      svp::audio::build_asr_chunk_plan(30000000, 20000000, 5000000);

  svp::audio::AsrExecutionBoundary boundary =
      svp::audio::build_asr_execution_boundary(plan, true, true, false, false);
  const nlohmann::json encoded =
      svp::audio::asr_execution_boundary_to_json(boundary);

  assert(encoded["asr_status"] == "blocked");
  assert(encoded["analysis_audio_available"] == true);
  assert(encoded["model_runtime_available"] == true);
  assert(encoded["model_available"] == false);
  assert(encoded["model_verified"] == false);
  assert(!encoded["blockers"].empty());
}

void test_asr_execution_boundary_blocked_when_runtime_missing() {
  svp::audio::AsrChunkPlanResult plan =
      svp::audio::build_asr_chunk_plan(30000000, 20000000, 5000000);

  svp::audio::AsrExecutionBoundary boundary =
      svp::audio::build_asr_execution_boundary(plan, true, false, false, false);
  assert(boundary.asr_status == svp::audio::AsrStatus::blocked);
  assert(!boundary.blockers.empty());
}

void test_asr_execution_boundary_planned_when_all_available() {
  svp::audio::AsrChunkPlanResult plan =
      svp::audio::build_asr_chunk_plan(30000000, 20000000, 5000000);

  svp::audio::AsrExecutionBoundary boundary =
      svp::audio::build_asr_execution_boundary(plan, true, true, true, true);
  assert(boundary.asr_status == svp::audio::AsrStatus::planned);
  assert(boundary.blockers.empty());
}

void test_asr_execution_boundary_json_reports_decoder_token_softmax_mean() {
  svp::audio::AsrChunkPlanResult plan =
      svp::audio::build_asr_chunk_plan(30000000, 20000000, 5000000);

  svp::audio::AsrExecutionBoundary boundary =
      svp::audio::build_asr_execution_boundary(plan, true, true, true, true);
  const nlohmann::json encoded =
      svp::audio::asr_execution_boundary_to_json(boundary);

  assert(encoded["asr_limitations"]["confidence_status"] ==
         "whisper_cpp_token_probability_mean");
  std::string note = encoded["asr_limitations"]["confidence_note"];
  assert(note.find("uncalibrated") != std::string::npos);
}
