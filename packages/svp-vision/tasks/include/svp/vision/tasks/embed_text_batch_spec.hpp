#pragma once

#include "svp/exec/task_graph.hpp"
#include "svp/exec/task_spec.hpp"
#include "svp/vision/tasks/embed_text_batch_parameters.hpp"
#include "svp/vision/tasks/item_batch_policy.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace svp::vision::tasks {

// Coordinator side of embed.text_batch.

inline constexpr std::string_view kEmbedTextBatchLane = "embed.text_batch";

// Memory admission (plan §3.5). A task embeds its items one model input at
// a time, so its peak is the peak of its longest model input
// (text_embedding_longest_input_tokens, [CLS] and [SEP] included), and that
// grows with the square of the input's length through attention.
//
//   estimate_mib = base                                  up to base_tokens
//                  base + per_squared_token x tokens^2   above, rounded up.
//
// Peak memory footprint of one process embedding one input of N tokens with
// the pinned nomic-embed-text v1.5 bundle on ONNX Runtime CPU, intra-op
// threads 4 (svp-transcript-chunk-embedding-tests with
// SVP_TEXT_EMBEDDING_MEMORY_TOKENS=N under /usr/bin/time -l, 16 GB Apple
// Silicon Mac):
//
//   N        64    512   1024   2048   3072   4096   6144    8192
//   MiB     699    734    862   1436   2314   3490   6709   11211
//
// A text of two or three full 8,192-token inputs peaks at 18,397 MiB
// (19.3 GB): the second input needs new memory beside what the first left
// reserved. A 16 GB Mac swaps, and finished three in 65 s.
//
// The footprint, not the resident size, is used: in that case the resident
// size was 12 GB because the system compresses and swaps the attention
// buffers, which understates what the task demands.
//
// A process that embeds many inputs of different lengths peaks higher,
// because the runtime keeps memory sized for earlier inputs. The same
// measurement with 40 inputs of 20% to 100% of N tokens before the last one,
// on a 16 GB Apple Silicon Mac:
//
//   N       400    700    800    900   1049   1400   2048   3072   4096   5120
//   MiB     736    894    971   1053   1163   1536   2343   4528   6099   9823
//
// The base is the earlier short-input estimate: a worker process peaked at
// 716 MiB embedding OCR lines, and the base leaves about 40% above that. It
// covers a task of many inputs up to base_tokens, the longest measured length
// whose peak stays within it, so OCR lines and ordinary transcript chunks
// (256 words, transcript_chunk_policy.hpp) cost the base and nothing more.
//
// The squared-token cost is the smallest round value whose estimate covers
// the 19.3 GB footprint, read as GiB; it covers every one-input measurement
// above. A task of many inputs of 2,048 to 5,120 tokens can peak above its
// estimate, by up to 24% (3,072 tokens). The admission reserve (at least
// 2 GB, svp/exec/worker/admission.hpp) covers the largest measured gap, about
// 1.5 GB (5,120 tokens).
inline constexpr std::uint64_t kEmbedTextBatchBaseFootprintMb = 1024;
inline constexpr std::size_t kEmbedTextBatchBaseTokens = 800;
inline constexpr double kEmbedTextBatchFootprintMbPerSquaredToken = 2.8e-4;

// The estimated peak memory, in MiB, of a task whose longest model input is
// `longest_input_tokens` tokens long.
[[nodiscard]] std::uint64_t embed_text_batch_estimated_peak_mb(std::size_t longest_input_tokens);

struct EmbedTextBatchTaskInputs {
  // The deterministic identity of the producer whose items these are: its
  // RC2 §16.2 input kind, for example "text_observation" or
  // "transcript_chunk". Task IDs carry it, so the dispatches of different
  // producers never share an ID. Required: an empty producer is refused.
  std::string producer;
  std::string build_session_id;
  std::vector<std::string> depends_on;
  // The text model's bundle (cached_model_ref).
  svp::exec::TaskModelRef model_ref;
  OnnxModelParameters model;
  std::uint32_t embedding_dim = 0;
  ItemBatchPolicy batch_policy;
};

// The validated TaskSpec for items [batch.first, batch.first + batch.count)
// of `items` (ordinals are positions in `items`). `longest_input_tokens`
// holds each item's longest model input in tokens
// (text_embedding_longest_input_tokens) and sets the memory estimate. Throws
// std::invalid_argument for a batch outside `items`, token counts that are
// not one per item, or a producer that is not a nonempty [a-z0-9_] token.
[[nodiscard]] svp::exec::TaskSpec make_embed_text_batch_task_spec(
    const EmbedTextBatchTaskInputs& inputs, const std::vector<TextEmbeddingItem>& items,
    const std::vector<std::size_t>& longest_input_tokens, const ItemBatch& batch);

[[nodiscard]] svp::exec::TaskOrderKey embed_text_batch_order_key(const ItemBatch& batch);

// Decodes a committed embed.text_batch result: one outcome per spec item, in
// spec order. Throws std::invalid_argument for outputs that do not match the
// spec.
[[nodiscard]] std::vector<TextEmbeddingOutcome> read_embed_text_batch_output(
    const svp::exec::TaskSpec& spec, const std::vector<svp::exec::ArtifactRef>& outputs,
    const std::vector<std::vector<std::byte>>& payloads);

}  // namespace svp::vision::tasks
