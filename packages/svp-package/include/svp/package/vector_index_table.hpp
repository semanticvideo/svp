#pragma once

// The RC2 §17.2 vector table of index/index.sqlite: a sqlite-vec `vec0`
// virtual table of the declared dimension, whose module is statically linked
// and registered in code on every connection that creates or reads it.
// Loadable extensions stay disabled.

#include <cstdint>
#include <string>
#include <string_view>

struct sqlite3;

namespace svp::package {

inline constexpr std::string_view kVectorIndexTableName = "vector_index";

// The declared dimension of the vector table. RC2 §17.2 fixes it at 768, the
// output dimension of the reference text and vision contracts (§5.10). Sets
// of any other dimension are never padded or truncated into it; their vectors
// are resolved from the block stream through binary_blocks.
inline constexpr std::uint32_t kVectorIndexDimension = 768;

// The table declaration of RC2 §17.2 at kVectorIndexDimension. A leading `+`
// declares an auxiliary column; vec0 exposes `rowid` as the table's first
// column.
[[nodiscard]] std::string vector_index_create_sql();

// Registers the statically linked sqlite-vec module (and its SQL functions)
// on `database`. Throws std::runtime_error when registration fails.
void register_vector_index_module(sqlite3& database);

}  // namespace svp::package
