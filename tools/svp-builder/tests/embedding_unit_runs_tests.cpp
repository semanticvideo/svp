// How the embedding join runs its units: those with different models at once,
// those sharing one in turn, each result and failure going to the unit it
// belongs to, and nothing running once the runs are gone.

#include "embedding_categories/embedding_join_shared.hpp"
#include "embedding_categories/embedding_join_text_request.hpp"
#include "embedding_categories/embedding_unit_runs.hpp"

#include <atomic>
#include <chrono>
#include <cstdlib>
#include <future>
#include <iostream>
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

struct Join {
  BuildPipelineOptions options;
  nlohmann::json output;
  NullSink sink;
  BuildPipelineContext context{options, {}, {}, {}, {}, false, output, {}, sink};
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
  const auto alone = [](const EmbeddingJoinInputs& inputs) {
    require(++text_running == 1, "one text unit runs at a time");
    // A build without workers: no other unit may run a model meanwhile.
    std::future<bool> free = std::async(std::launch::async, [&inputs] {
      const std::unique_lock turn(inputs.shared.inference(), std::try_to_lock);
      return turn.owns_lock();
    });
    require(!free.get(), "the text units hold the inference turn");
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
  test_failures_belong_to_their_unit();
  test_text_model_is_loaded_once();
  std::cout << "embedding unit runs tests passed\n";
  return 0;
}
