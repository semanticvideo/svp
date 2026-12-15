#include "vec0_storage_tables.hpp"

#include "sqlite_index_access.hpp"

#include <cctype>
#include <charconv>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string_view>

namespace svp::validation {
namespace {

// The vec0 storage table suffix and its two-digit column number
// (RC2 Section 17.5 step 4).
constexpr std::string_view kVectorChunksSuffix = "_vector_chunks";
constexpr int kVectorChunksDigits = 2;

bool iequals_prefix(std::string_view value, std::string_view prefix) noexcept {
  if (value.size() < prefix.size()) {
    return false;
  }
  for (std::size_t index = 0; index < prefix.size(); ++index) {
    if (std::tolower(static_cast<unsigned char>(value[index])) !=
        std::tolower(static_cast<unsigned char>(prefix[index]))) {
      return false;
    }
  }
  return true;
}

bool iequals(std::string_view left, std::string_view right) noexcept {
  return left.size() == right.size() && iequals_prefix(left, right);
}

bool is_word_char(char value) noexcept {
  return std::isalnum(static_cast<unsigned char>(value)) != 0 || value == '_';
}

bool is_quote(char value) noexcept {
  return value == '\'' || value == '"' || value == '`' || value == '[';
}

// Skips one quoted SQL span ('..', "..", `..`, [..]) starting at pos.
std::size_t skip_quoted(std::string_view sql, std::size_t pos) {
  const char open = sql[pos];
  const char close = open == '[' ? ']' : open;
  for (std::size_t index = pos + 1; index < sql.size(); ++index) {
    if (sql[index] == close) {
      if (close != ']' && index + 1 < sql.size() && sql[index + 1] == close) {
        ++index;  // doubled quote
        continue;
      }
      return index + 1;
    }
  }
  return sql.size();
}

std::string_view trim(std::string_view value) {
  while (!value.empty() && std::isspace(static_cast<unsigned char>(value.front())) != 0) {
    value.remove_prefix(1);
  }
  while (!value.empty() && std::isspace(static_cast<unsigned char>(value.back())) != 0) {
    value.remove_suffix(1);
  }
  return value;
}

// Module name and argument list of "CREATE VIRTUAL TABLE <name> USING
// <module>(<args>)", split the way SQLite splits module arguments: at
// top-level commas, outside quotes and nested parentheses.
bool parse_virtual_table(std::string_view sql,
                         std::string& module,
                         std::vector<std::string_view>& args) {
  std::size_t pos = 0;
  std::size_t using_end = std::string_view::npos;
  while (pos < sql.size()) {
    if (is_quote(sql[pos])) {
      pos = skip_quoted(sql, pos);
      continue;
    }
    if (is_word_char(sql[pos])) {
      const auto start = pos;
      while (pos < sql.size() && is_word_char(sql[pos])) {
        ++pos;
      }
      if (iequals(sql.substr(start, pos - start), "USING")) {
        using_end = pos;
        break;
      }
      continue;
    }
    ++pos;
  }
  if (using_end == std::string_view::npos) {
    return false;
  }

  const auto open = sql.find('(', using_end);
  if (open == std::string_view::npos) {
    return false;
  }
  module = std::string{trim(sql.substr(using_end, open - using_end))};

  int depth = 0;
  std::size_t arg_start = open + 1;
  for (pos = open + 1; pos < sql.size();) {
    const char value = sql[pos];
    if (is_quote(value)) {
      pos = skip_quoted(sql, pos);
      continue;
    }
    if (value == '(') {
      ++depth;
    } else if (value == ')') {
      if (depth == 0) {
        args.push_back(trim(sql.substr(arg_start, pos - arg_start)));
        return true;
      }
      --depth;
    } else if (value == ',' && depth == 0) {
      args.push_back(trim(sql.substr(arg_start, pos - arg_start)));
      arg_start = pos + 1;
    }
    ++pos;
  }
  return false;
}

// Mirrors vec0_parse_vector_column in the pinned sqlite-vec.
std::optional<Vec0VectorColumn> parse_vector_column(std::string_view arg) {
  std::size_t pos = 0;
  const auto skip_space = [&] {
    while (pos < arg.size() && std::isspace(static_cast<unsigned char>(arg[pos])) != 0) {
      ++pos;
    }
  };
  const auto word = [&]() -> std::string_view {
    skip_space();
    const auto start = pos;
    while (pos < arg.size() && is_word_char(arg[pos])) {
      ++pos;
    }
    return arg.substr(start, pos - start);
  };
  const auto name = word();
  if (name.empty()) {
    return std::nullopt;
  }
  const auto type = word();
  if (!(iequals_prefix(type, "float") || iequals_prefix(type, "f32") ||
        iequals_prefix(type, "int8") || iequals_prefix(type, "i8") ||
        iequals_prefix(type, "bit"))) {
    return std::nullopt;
  }
  skip_space();
  if (pos >= arg.size() || arg[pos] != '[') {
    return std::nullopt;
  }
  ++pos;
  skip_space();
  const auto digits_start = pos;
  while (pos < arg.size() && std::isdigit(static_cast<unsigned char>(arg[pos])) != 0) {
    ++pos;
  }
  if (pos == digits_start) {
    return std::nullopt;
  }
  std::uint32_t dimension = 0;
  const auto digits = arg.substr(digits_start, pos - digits_start);
  if (std::from_chars(digits.data(), digits.data() + digits.size(), dimension).ec !=
      std::errc{}) {
    return std::nullopt;
  }
  skip_space();
  if (pos >= arg.size() || arg[pos] != ']') {
    return std::nullopt;
  }
  return Vec0VectorColumn{.name = std::string{name}, .dimension = dimension};
}

std::string read_table_sql(sqlite3& database, const std::string& name) {
  constexpr std::string_view query =
      "SELECT sql FROM main.sqlite_schema WHERE type = 'table' AND name = ?";
  sqlite3_stmt* raw = nullptr;
  if (sqlite3_prepare_v2(&database, query.data(), static_cast<int>(query.size()), &raw,
                         nullptr) != SQLITE_OK) {
    throw std::runtime_error(sqlite3_errmsg(&database));
  }
  std::unique_ptr<sqlite3_stmt, StatementDeleter> statement{raw};
  sqlite3_bind_text(statement.get(), 1, name.c_str(), -1, SQLITE_TRANSIENT);
  if (sqlite3_step(statement.get()) != SQLITE_ROW) {
    return {};
  }
  const auto* text = sqlite3_column_text(statement.get(), 0);
  return text == nullptr ? std::string{} : reinterpret_cast<const char*>(text);
}

std::string two_digit(int value) {
  std::string digits = std::to_string(value);
  while (static_cast<int>(digits.size()) < kVectorChunksDigits) {
    digits.insert(digits.begin(), '0');
  }
  return digits;
}

}  // namespace

std::vector<Vec0VectorColumn> vec0_vector_columns(sqlite3& database,
                                                  const std::string& virtual_table) {
  std::string module;
  std::vector<std::string_view> args;
  const auto sql = read_table_sql(database, virtual_table);
  std::vector<Vec0VectorColumn> columns;
  if (!parse_virtual_table(sql, module, args) || !iequals(module, "vec0")) {
    return columns;
  }
  for (const auto arg : args) {
    if (auto column = parse_vector_column(arg)) {
      columns.push_back(std::move(*column));
    }
  }
  return columns;
}

std::set<std::string> vec0_vector_chunk_tables(sqlite3& database,
                                               const std::string& virtual_table) {
  std::set<std::string> names;
  const auto columns = vec0_vector_columns(database, virtual_table);
  for (int index = 0; index < static_cast<int>(columns.size()); ++index) {
    names.insert(virtual_table + std::string{kVectorChunksSuffix} + two_digit(index));
  }
  return names;
}

}  // namespace svp::validation
