#include "svp/package/vector_index_table.hpp"

#include <sqlite-vec.h>
#include <sqlite3.h>

#include <stdexcept>
#include <string>

namespace svp::package {

std::string vector_index_create_sql() {
  return "CREATE VIRTUAL TABLE " + std::string(kVectorIndexTableName) +
         " USING vec0("
         "embedding float[" +
         std::to_string(kVectorIndexDimension) +
         "], "
         "+object_id TEXT, "
         "+object_type TEXT, "
         "+embedding_set_id TEXT, "
         "+start_us INTEGER, "
         "+end_us INTEGER)";
}

void register_vector_index_module(sqlite3& database) {
  char* error = nullptr;
  const int status = sqlite3_vec_init(&database, &error, nullptr);
  if (status != SQLITE_OK) {
    std::string message = "failed to register the sqlite-vec module";
    if (error != nullptr) {
      message += ": ";
      message += error;
      sqlite3_free(error);
    }
    throw std::runtime_error(message);
  }
}

}  // namespace svp::package
