#include "query_test_registry.hpp"
#include "fixtures/embedding_source_fixture.hpp"
#include "svp/query/traversal.hpp"

#include <iostream>
#include <stdexcept>
#include <string>

namespace {

// Throws instead of assert() so the checks also run in release builds.
void require(bool condition, const std::string& what) {
  if (!condition) {
    throw std::runtime_error("embedding source traversal: " + what);
  }
}

// Traverses the embedding_source_is edge into `source_id` and checks that both
// endpoints resolve, the source through `source_layer`.
void check_embedding_source_resolves(const std::string& source_id,
                                     const std::string& embedding_id,
                                     const std::string& source_layer) {
  const auto package = create_embedding_source_test_package();
  svp::query::TraversalOptions options;
  options.start_id = source_id;
  options.max_depth = 1;
  options.direction = svp::query::TraversalDirection::Incoming;

  const auto result = svp::query::traverse_relationships(package, options);
  require(result.error_message.empty(), "traversal error");
  require(result.missing_object_ids.empty(), "missing objects");

  bool source_resolved = false;
  bool embedding_resolved = false;
  for (const auto& node : result.nodes) {
    if (node.object_id == source_id) {
      source_resolved = node.resolved && node.source_layer == source_layer;
    }
    if (node.object_id == embedding_id) {
      embedding_resolved =
          node.resolved && node.source_layer == "embeddings/embeddings.index.jsonl";
    }
  }
  require(source_resolved, "source " + source_id + " resolves through " + source_layer);
  require(embedding_resolved, "embedding " + embedding_id + " resolves");
  require(result.edges.size() == 1, "one edge");
  require(result.edges.front().relationship_type == "embedding_source_is", "edge type");
}

}  // namespace

void test_traversal_resolves_transcript_chunk_embedding_source() {
  check_embedding_source_resolves("chunk_000001_000002", "embed_chunk_000001_000002",
                                  "transcript/chunks.jsonl");
  std::cout << "test_traversal_resolves_transcript_chunk_embedding_source: passed\n";
}

REGISTER_QUERY_TEST(test_traversal_resolves_transcript_chunk_embedding_source)

void test_traversal_resolves_voice_observation_embedding_source() {
  check_embedding_source_resolves("voiceobs_w000000_0001", "embed_voice_voiceobs_w000000_0001",
                                  "transcript/speaker_voice_observations.jsonl");
  std::cout << "test_traversal_resolves_voice_observation_embedding_source: passed\n";
}

REGISTER_QUERY_TEST(test_traversal_resolves_voice_observation_embedding_source)

void test_graph_health_has_no_unresolved_embedding_sources() {
  const auto package = create_embedding_source_test_package();
  const auto health = svp::query::compute_graph_health(package);
  require(health.error_message.empty(), "graph health error");
  require(health.unresolved_nodes == 0, "no unresolved nodes");
  std::cout << "test_graph_health_has_no_unresolved_embedding_sources: passed\n";
}

REGISTER_QUERY_TEST(test_graph_health_has_no_unresolved_embedding_sources)
