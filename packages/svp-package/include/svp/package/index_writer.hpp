#pragma once

#include <filesystem>
#include <nlohmann/json.hpp>

namespace svp::package {

/**
 * Generates the SQLite index (`index.sqlite`) and its manifest
 * (`index_manifest.json`) inside the package staging directory.
 *
 * It populates the tables from the committed staging records: OCR text, color,
 * entity, spatial and relationship rows, and the searchable embedding rows
 * (transcript chunk and embedding locators, embedding block lookup rows and
 * the sqlite-vec `vector_index` table, RC2 §17.2-§17.3). It records the
 * logical row stream digest, the file digest and the in-memory block manifest
 * digest (RC2 §17.6).
 *
 * Returns true if successful. Embedding rows are required, so a committed
 * embedding record that cannot be resolved to its verified block, or any
 * row that cannot be written, makes it return false.
 */
[[nodiscard]] bool write_index_foundation(
    const std::filesystem::path& staging_dir,
    const nlohmann::json& manifest_json);

}  // namespace svp::package
