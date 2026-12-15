// How the embedding join runs its units: those with different models at once,
// those sharing one in turn, each result and failure going to the unit it
// belongs to, and nothing running once the runs are gone.

#include "embedding_categories/embedding_join_shared.hpp"
#include "embedding_categories/embedding_join_text_request.hpp"
#include "embedding_categories/embedding_unit_runs.hpp"

#include <atomic>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <future>
#include <iostream>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

namespace {

using namespace svp::builder;
using namespace std::chrono_literals;
using svp::vision::EmbeddingGenerationResult;

// Long enough for a thread to start on a loaded machine; only a failing test
// waits it out.
constexpr auto kPatience = 30s;

void require(bool condition, const std::string& message) {
  if (!condition) {
    std::cerr << "Test failed: " << message << "\n";
    std::exit(1);
  }
}

EmbeddingGenerationResult named(std::string blocker) {
  EmbeddingGenerationResult result;
  result.blocker = std::move(blocker);
  return result;
}

struct NullSink : BuildProgressSink {
  void emit(const ProgressEvent&) override {}
};

// Everything a join refers to, for as long as the join lives.
struct Join {
  BuildPipelineOptions options;
  BuildStageExecutionPlan stage_plan;
  svp::media::MediaIngestPlan plan;
  std::filesystem::path staging_dir;
  svp::models::ThreadPlan thread_plan;
  nlohmann::json output;
  NullSink sink;
  BuildPipelineContext context{.options = options,
                               .stage_plan = stage_plan,
                               .plan = plan,
                               .staging_dir = staging_dir,
                               .thread_plan = thread_plan,
                               .model_runtime_available = false,
                               .output = output,
                               .frame_catalog = {},
                               .progress_sink = sink};
  PackageEmbeddingSettings settings;
  EmbeddingGenerationResult vision_lane;
  EmbeddingJoinShared shared;
  EmbeddingJoinInputs inputs{.context = context,
                             .settings = settings,
                             .vision_lane = vision_lane,
                             .shared = shared,
                             .environment = nullptr};
};

EmbeddingCategoryProducer unit(EmbeddingGenerationResult (*produce)(const EmbeddingJoinInputs&),
                               EmbeddingUnitInference inference) {
  EmbeddingCategoryProducer producer{};
  producer.produce = produce;
  producer.inference = inference;
  return producer;
}

std::promise<void> text_started;
std::promise<void> vision_started;
std::atomic<int> text_running{0};
std::atomic<bool> vision_finished{false};

void test_models_run_at_once() {
  // Each waits for the other to have started: in turn, neither would end.
  const EmbeddingCategoryProducer text = unit(
      [](const EmbeddingJoinInputs&) {
        text_started.set_value();
        require(vision_started.get_future().wait_for(kPatience) == std::future_status::ready,
                "the vision unit starts beside the text unit");
        return named("text");
      },
      EmbeddingUnitInference::text);
  const EmbeddingCategoryProducer vision = unit(
      [](const EmbeddingJoinInputs&) {
        vision_started.set_value();
        require(text_started.get_future().wait_for(kPatience) == std::future_status::ready,
                "the text unit starts beside the vision unit");
        return named("vision");
      },
      EmbeddingUnitInference::vision);
  const EmbeddingCategoryProducer committed = unit(
      [](const EmbeddingJoinInputs&) { return named("committed"); }, EmbeddingUnitInference::none);
  Join join;
  const std::vector<const EmbeddingCategoryProducer*> units{&text, &committed, &vision};
  EmbeddingUnitRuns runs(units, join.inputs);
  require(runs.take(text).result.blocker == "text" &&
              runs.take(committed).result.blocker == "committed" &&
              runs.take(vision).result.blocker == "vision",
          "each unit gets its own result");
}

void test_text_units_take_turns() {
  const auto alone = [](const EmbeddingJoinInputs&) {
    require(++text_running == 1, "one text unit runs at a time");
    --text_running;
    return named("text");
  };
  const EmbeddingCategoryProducer first = unit(alone, EmbeddingUnitInference::text);
  const EmbeddingCategoryProducer second = unit(alone, EmbeddingUnitInference::text);
  Join join;
  const std::vector<const EmbeddingCategoryProducer*> units{&first, &second};
  EmbeddingUnitRuns runs(units, join.inputs);
  (void)runs.take(first);
  (void)runs.take(second);
}

// Whether another thread could take `turn` now.
bool is_free(std::mutex& turn) {
  return std::async(std::launch::async, [&turn] {
           return std::unique_lock(turn, std::try_to_lock).owns_lock();
         }).get();
}

// Text embedded on this Mac waits for the join's inference turn, whether
// there is no dispatcher, it declined, or it failed the item; the dispatch
// itself does not hold it. (The model here is not loaded: an inference ends
// at once with an error, which only its turn can delay.)
void test_local_text_inference_takes_the_turn() {
  const svp::vision::LoadedTextEmbeddingModel unloaded{};
  const std::vector<svp::vision::TextEmbeddingItem> items{{.id = "a", .text = "alpha"}};
  Join join;
  std::mutex& turn = join.shared.inference();
  svp::vision::SearchDocumentEmbeddingRequest request = embedding_join_text_request(join.inputs);
  request.producer = "transcript_chunk";
  using Outcomes = std::vector<svp::vision::TextEmbeddingOutcome>;
  std::atomic<bool> dispatched{false};
  const auto answering = [&](std::optional<Outcomes> answer) {
    return [&, answer](const auto&, const auto&, std::uint32_t, const auto&) {
      dispatched = true;
      return answer;
    };
  };
  const Outcomes failed{{.vector = {}, .error = "failed on a worker"}};
  for (const svp::vision::TextEmbeddingDispatcher& dispatcher :
       {svp::vision::TextEmbeddingDispatcher{},
        svp::vision::TextEmbeddingDispatcher(answering(std::nullopt)),
        svp::vision::TextEmbeddingDispatcher(answering(failed))}) {
    request.dispatcher = dispatcher;
    dispatched = false;
    std::unique_lock held(turn);
    std::future<Outcomes> embedding = std::async(std::launch::async, [&] {
      return svp::vision::embed_search_documents(unloaded, request, items);
    });
    require(embedding.wait_for(100ms) == std::future_status::timeout,
            "local text inference waits for its turn");
    require(dispatched == static_cast<bool>(dispatcher), "a dispatch does not wait for the turn");
    held.unlock();
    require(embedding.wait_for(kPatience) == std::future_status::ready &&
                embedding.get().size() == items.size() && is_free(turn),
            "it runs once the turn is free, and gives it back");
  }
  request.dispatcher = [&](const auto&, const auto&, std::uint32_t dimension, const auto&) {
    require(is_free(turn), "a dispatch leaves the turn to the other units");
    return std::optional(Outcomes{{.vector = std::vector<float>(dimension), .error = {}}});
  };
  require(svp::vision::embed_search_documents(unloaded, request, items).front().error.empty(),
          "delivered texts are not embedded again");
}

void test_failures_belong_to_their_unit() {
  vision_finished = false;
  const EmbeddingCategoryProducer failing = unit(
      [](const EmbeddingJoinInputs&) -> EmbeddingGenerationResult {
        throw std::runtime_error("text failed");
      },
      EmbeddingUnitInference::text);
  const EmbeddingCategoryProducer slow = unit(
      [](const EmbeddingJoinInputs&) {
        std::this_thread::sleep_for(100ms);
        vision_finished = true;
        return named("vision");
      },
      EmbeddingUnitInference::vision);
  Join join;
  const std::vector<const EmbeddingCategoryProducer*> units{&failing, &slow};
  bool threw = false;
  try {
    EmbeddingUnitRuns runs(units, join.inputs);
    (void)runs.take(failing);
  } catch (const std::runtime_error& error) {
    threw = std::string(error.what()) == "text failed";
  }
  require(threw, "a unit's failure is thrown when its result is taken");
  require(vision_finished, "the other units have ended before the failure leaves the join");
}

// One load serves every text request of the join.
void test_text_model_is_loaded_once() {
  Join join;
  join.settings.model_cache_dir = "/nonexistent-svp-model-cache";
  const auto first = embedding_join_text_request(join.inputs);
  const auto second = embedding_join_text_request(join.inputs);
  require(&first.shared_model() == &second.shared_model(), "both requests get one load");
  svp::vision::SearchDocumentEmbeddingRequest own = first;
  own.producer = "transcript_chunk";
  svp::vision::SearchDocumentEmbeddingRequest apart = own;
  apart.shared_model = {};
  const std::vector<svp::vision::TextEmbeddingItem> items{{.id = "a", .text = "alpha"}};
  require(!svp::vision::embed_search_documents(own, items).blocker.empty() &&
              svp::vision::embed_search_documents(own, items).blocker ==
                  svp::vision::embed_search_documents(apart, items).blocker,
          "a shared load fails with the blocker a load of its own gives");
}

}  // namespace

int main() {
  test_models_run_at_once();
  test_text_units_take_turns();
  test_local_text_inference_takes_the_turn();
  test_failures_belong_to_their_unit();
  test_text_model_is_loaded_once();
  std::cout << "embedding unit runs tests passed\n";
  return 0;
}
