#pragma once

// sqlite-vec `vec0` declarations as RC2 Section 17.5 step 4 reads them.
// A vec0 table V with n vector columns stores its vectors in the internal
// tables V_vector_chunks00 .. V_vector_chunksNN (NN = n - 1, two digits).
// SQLite cannot report those as shadow tables, because it splits a shadow
// name at its last underscore, so the logical row stream excludes exactly
// those names and nothing else.

#include <sqlite3.h>

#include <cstdint>
#include <set>
#include <string>
#include <vector>

namespace svp::validation {

struct Vec0VectorColumn {
  std::string name;
  std::uint32_t dimension = 0;
};

// The vector columns of `virtual_table`'s declaration, in declaration order.
// Empty when the table is not a vec0 virtual table. Parsing mirrors the
// pinned sqlite-vec vector column grammar: an identifier, an element type
// (float, f32, int8, i8, bit) and "[<digits>]".
[[nodiscard]] std::vector<Vec0VectorColumn> vec0_vector_columns(sqlite3& database,
                                                                const std::string& virtual_table);

// The internal vector storage tables owned by `virtual_table`; empty when it
// is not a vec0 table.
[[nodiscard]] std::set<std::string> vec0_vector_chunk_tables(sqlite3& database,
                                                             const std::string& virtual_table);

}  // namespace svp::validation
