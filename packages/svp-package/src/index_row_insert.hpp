#pragma once

// One prepared INSERT of the staging index, bound by column position and run
// once per row.

#include <sqlite3.h>

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

namespace svp::package {

class IndexRowInsert {
 public:
  // Throws std::runtime_error when `sql` does not prepare.
  IndexRowInsert(sqlite3& database, const std::string& sql);

  IndexRowInsert& text(std::string_view value);
  IndexRowInsert& integer(std::int64_t value);
  IndexRowInsert& optional_integer(std::optional<std::int64_t> value);
  IndexRowInsert& null();
  IndexRowInsert& blob(const std::byte* data, std::size_t size);

  // Steps the bound row and resets the statement. Throws std::runtime_error
  // naming `row_name` when the row is not written.
  void run(const std::string& row_name);

 private:
  struct StatementDeleter {
    void operator()(sqlite3_stmt* statement) const noexcept { sqlite3_finalize(statement); }
  };

  sqlite3& database_;
  std::unique_ptr<sqlite3_stmt, StatementDeleter> statement_;
  int column_ = 0;
};

}  // namespace svp::package
