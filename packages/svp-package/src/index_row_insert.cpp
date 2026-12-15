#include "index_row_insert.hpp"

#include <stdexcept>

namespace svp::package {

IndexRowInsert::IndexRowInsert(sqlite3& database, const std::string& sql) : database_(database) {
  sqlite3_stmt* raw = nullptr;
  if (sqlite3_prepare_v2(&database, sql.c_str(), -1, &raw, nullptr) != SQLITE_OK) {
    throw std::runtime_error("failed to prepare '" + sql + "': " + sqlite3_errmsg(&database));
  }
  statement_.reset(raw);
}

IndexRowInsert& IndexRowInsert::text(std::string_view value) {
  sqlite3_bind_text(statement_.get(), ++column_, value.data(), static_cast<int>(value.size()),
                    SQLITE_TRANSIENT);
  return *this;
}

IndexRowInsert& IndexRowInsert::integer(std::int64_t value) {
  sqlite3_bind_int64(statement_.get(), ++column_, value);
  return *this;
}

IndexRowInsert& IndexRowInsert::optional_integer(std::optional<std::int64_t> value) {
  return value.has_value() ? integer(*value) : null();
}

IndexRowInsert& IndexRowInsert::null() {
  sqlite3_bind_null(statement_.get(), ++column_);
  return *this;
}

IndexRowInsert& IndexRowInsert::blob(const std::byte* data, std::size_t size) {
  sqlite3_bind_blob(statement_.get(), ++column_, data, static_cast<int>(size), SQLITE_TRANSIENT);
  return *this;
}

void IndexRowInsert::run(const std::string& row_name) {
  const int status = sqlite3_step(statement_.get());
  sqlite3_reset(statement_.get());
  sqlite3_clear_bindings(statement_.get());
  column_ = 0;
  if (status != SQLITE_DONE) {
    throw std::runtime_error("failed to write index row for " + row_name + ": " +
                             sqlite3_errmsg(&database_));
  }
}

}  // namespace svp::package
