#pragma once

#include <filesystem>

// A package whose embedding_source_is edges point from transcript chunk and
// voice observation embedding rows to their source records.
std::filesystem::path create_embedding_source_test_package();
