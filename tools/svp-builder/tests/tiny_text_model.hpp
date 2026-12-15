#pragma once

// A real ONNX model, small enough to write here, with the inputs and output
// of the Nomic text model: token IDs, token types and an attention mask of
// [batch, tokens] in, [batch, tokens, dimension] token states out. A token's
// state is its ID's row of a fixed table, so a text's vector follows from the
// tokens of its text alone. The token types and the mask are taken and not
// used; the pooling applies the mask itself.

#include "onnx_wire.hpp"

#include "svp/vision/text_embedding_work.hpp"

#include <cstdint>
#include <cstring>
#include <random>
#include <string>
#include <string_view>

namespace svp::builder::test {

// The vocabulary file: the special tokens, the words of the search document
// prefix, and "word". Every other word is [UNK].
inline constexpr std::string_view kTinyTextVocabulary =
    "[PAD]\n[UNK]\n[CLS]\n[SEP]\nsearch\n_\ndocument\n:\nword\n";

inline std::string tiny_text_model_bytes() {
  using namespace onnx_wire;
  constexpr std::int64_t kDimension = svp::vision::kTextEmbeddingDimension;
  std::int64_t tokens = 0;
  for (const char character : kTinyTextVocabulary) tokens += character == '\n' ? 1 : 0;

  std::mt19937 generator(1);
  std::string table;
  for (std::int64_t index = 0; index < tokens * kDimension; ++index) {
    // Dividing by the generator's range keeps every value in [0, 1] and
    // exact on every standard library.
    const float value = static_cast<float>(static_cast<double>(generator()) / generator.max());
    char bytes[sizeof(value)];
    std::memcpy(bytes, &value, sizeof(value));
    table.append(bytes, sizeof(bytes));
  }
  // NodeProto, TensorProto and GraphProto fields by number.
  const std::string gather = message(1, "token_states") + message(1, "input_ids") +
                             message(2, "last_hidden_state") + message(4, "Gather");
  const std::string states = number(1, static_cast<std::uint64_t>(tokens)) +
                             number(1, static_cast<std::uint64_t>(kDimension)) +
                             number(2, kFloat) + message(8, "token_states") + message(9, table);
  const std::string_view batch = "batch";
  const std::string_view length = "tokens";
  return model(message(1, gather) + message(2, "tiny_text_model") + message(5, states) +
               message(11, tensor_value("input_ids", kInt64, {batch, length})) +
               message(11, tensor_value("token_type_ids", kInt64, {batch, length})) +
               message(11, tensor_value("attention_mask", kInt64, {batch, length})) +
               message(12, tensor_value("last_hidden_state", kFloat,
                                        {batch, length, kDimension})));
}

}  // namespace svp::builder::test
