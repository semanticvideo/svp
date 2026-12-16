find_package(libzip CONFIG REQUIRED)
find_package(nlohmann_json CONFIG REQUIRED)
find_package(SQLite3 REQUIRED)
find_package(unofficial-sqlite-vec CONFIG REQUIRED)
find_path(BLAKE3_INCLUDE_DIR NAMES blake3.h REQUIRED)
find_library(BLAKE3_LIBRARY NAMES blake3 REQUIRED)
find_path(ZSTD_INCLUDE_DIR NAMES zstd.h REQUIRED)
find_library(ZSTD_LIBRARY NAMES zstd REQUIRED)

add_library(svp-package
  src/package_contract.cpp
  src/package_layout.cpp
  src/package_source.cpp
  src/embedded_package_session.cpp
  src/package_probe.cpp
  src/package_summary.cpp
  src/isobmff_top_level.cpp
  src/iso_bmff_container.cpp
  src/embedded_svpi_box.cpp
  src/embedded_file_io.cpp
  src/embedded_isobmff_copy.cpp
  src/embedded_svpi_reader.cpp
  src/embedded_svpi_writer.cpp
  src/embedded_svpi_extract.cpp
  src/embedded_svpi_strip.cpp
  src/output_directory.cpp
  src/package_writer.cpp
  src/package_entries.cpp
  src/package_measure.cpp
  src/index_logical_rows.cpp
  src/index_writer.cpp
  src/binary_block_rows.cpp
  src/binary_blocks_manifest.cpp
  src/block_index_record.cpp
  src/embedding_index_rows.cpp
  src/index_record_fields.cpp
  src/index_row_insert.cpp
  src/spatial_block_rows.cpp
  src/staged_jsonl_reader.cpp
  src/vector_index_table.cpp
  src/verified_block_stream.cpp
  src/embedding_block_writer.cpp
  src/embedding_coverage_category.cpp
  src/embedding_input_kind.cpp
  src/embedding_record_id.cpp
  src/embedding_reference_writer.cpp
  src/embedding_vector_validity.cpp
  # One coverage category's owning-reference application each.
  src/transcript_chunk_embedding_references.cpp
  src/scene_embedding_references.cpp
  src/entity_primary_crop_embedding_references.cpp
  src/speaker_voice_embedding_references.cpp
  src/entity_primary_crop_policy.cpp
  src/frame_source_identity.cpp
  src/entity_writer.cpp
  src/face_artifact_writer.cpp
  src/face_entity_writer.cpp
  src/relationship_provenance_writer.cpp
  src/relationship_type_policy.cpp
  src/spatial_embedding_placeholders.cpp
  src/vision_embedding_commit.cpp
  src/vision_lane_files.cpp
  src/vision_lane_placeholders.cpp
  src/vision_lane_stages.cpp
  src/vision_tracking_stage.cpp
  src/vision_lane_stage_json.cpp
  src/timeline_writer.cpp
  src/transcript_chunk_policy.cpp
  src/transcript_chunk_records.cpp
  src/validation_report_storage.cpp
  src/visual_entity_artifact_writer.cpp
  src/media_binding.cpp
  src/media_binding_parse.cpp
  src/media_binding_factory.cpp
  src/svpi_writer.cpp
  src/svpi_media_policy.cpp
)

add_library(svp::package ALIAS svp-package)

add_executable(svp-visual-entity-streaming-diagnostic
  tools/visual_entity_streaming_diagnostic.cpp
)

target_compile_features(svp-visual-entity-streaming-diagnostic PRIVATE cxx_std_20)

target_link_libraries(svp-visual-entity-streaming-diagnostic PRIVATE
  svp::package
  svp::media
  svp::vision
)

target_include_directories(svp-package
  PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
  PRIVATE
    ${BLAKE3_INCLUDE_DIR}
    ${ZSTD_INCLUDE_DIR}
)

target_compile_features(svp-package PUBLIC cxx_std_20)

target_link_libraries(svp-package
  PUBLIC
    nlohmann_json::nlohmann_json
    svp::core
    svp::vision
  PRIVATE
    libzip::zip
    svp::blocks
    svp::exec
    svp::progress
    SQLite::SQLite3
    unofficial::sqlite-vec::sqlite-vec
    ${BLAKE3_LIBRARY}
    ${ZSTD_LIBRARY}
    svp::media
)

if(BUILD_TESTING)
  add_executable(svp-package-tests
    tests/package_writer_tests.cpp
  )

  add_executable(svp-svpi-tests
    tests/svpi_writer_tests.cpp
  )

  add_executable(svp-relationship-type-policy-tests
    tests/relationship_type_policy_tests.cpp
  )

  add_executable(svp-visual-entity-artifact-writer-tests
    tests/visual_entity_artifact_writer_tests.cpp
  )

  add_executable(svp-embedding-block-writer-tests
    tests/embedding_block_writer_tests.cpp
  )
  target_compile_features(svp-embedding-block-writer-tests PRIVATE cxx_std_20)
  target_include_directories(svp-embedding-block-writer-tests PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
  )
  target_link_libraries(svp-embedding-block-writer-tests PRIVATE svp::package svp::blocks)
  add_test(NAME svp-embedding-block-writer-tests COMMAND svp-embedding-block-writer-tests)

  # The vision embedding producer through the writer: real text vectors when
  # SVP_MODEL_CACHE_ROOT names a model cache, and the missing-region error
  # without one.
  add_executable(svp-package-vision-embedding-smoke-test
    tests/vision_embedding_smoke_test.cpp
  )
  target_compile_features(svp-package-vision-embedding-smoke-test PRIVATE cxx_std_20)
  target_include_directories(svp-package-vision-embedding-smoke-test PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
  )
  target_link_libraries(svp-package-vision-embedding-smoke-test
    PRIVATE svp::package svp::vision svp::blocks)
  add_test(NAME svp-package-vision-embedding-smoke-test
           COMMAND svp-package-vision-embedding-smoke-test)
  set_tests_properties(svp-package-vision-embedding-smoke-test PROPERTIES
    SKIP_REGULAR_EXPRESSION "^Skipping:")
  add_test(NAME svp-package-vision-embedding-missing-region-test
           COMMAND svp-package-vision-embedding-smoke-test --missing-region)

  # Searchable embedding rows of the staging index: objects, spans, block
  # lookup and vec0 rows, deterministic rowids and the block manifest digest.
  add_executable(svp-embedding-index-rows-tests
    tests/embedding_index_rows_tests.cpp
  )
  target_compile_features(svp-embedding-index-rows-tests PRIVATE cxx_std_20)
  target_include_directories(svp-embedding-index-rows-tests PRIVATE ${BLAKE3_INCLUDE_DIR})
  target_link_libraries(svp-embedding-index-rows-tests
    PRIVATE svp::package svp::blocks SQLite::SQLite3 ${BLAKE3_LIBRARY})
  add_test(NAME svp-embedding-index-rows-tests COMMAND svp-embedding-index-rows-tests)

  add_executable(svp-embedding-coverage-category-tests
    tests/embedding_coverage_category_tests.cpp
  )
  target_compile_features(svp-embedding-coverage-category-tests PRIVATE cxx_std_20)
  target_link_libraries(svp-embedding-coverage-category-tests PRIVATE svp::package)
  add_test(NAME svp-embedding-coverage-category-tests
           COMMAND svp-embedding-coverage-category-tests)

  add_executable(svp-embedding-reference-writer-tests
    tests/embedding_reference_writer_tests.cpp
  )
  target_compile_features(svp-embedding-reference-writer-tests PRIVATE cxx_std_20)
  target_compile_options(svp-embedding-reference-writer-tests PRIVATE -UNDEBUG)
  target_link_libraries(svp-embedding-reference-writer-tests PRIVATE svp::package)
  add_test(NAME svp-embedding-reference-writer-tests
           COMMAND svp-embedding-reference-writer-tests)

  add_executable(svp-transcript-chunk-policy-tests
    tests/transcript_chunk_policy_tests.cpp
  )
  target_compile_features(svp-transcript-chunk-policy-tests PRIVATE cxx_std_20)
  target_link_libraries(svp-transcript-chunk-policy-tests PRIVATE svp::package svp::media)
  add_test(NAME svp-transcript-chunk-policy-tests COMMAND svp-transcript-chunk-policy-tests)

  add_executable(svp-embedded-svpi-tests
    tests/embedded_svpi_tests_main.cpp
    tests/embedded_svpi_test_support.cpp
    tests/embedded_svpi_reader_tests.cpp
    tests/embedded_svpi_writer_tests.cpp
    tests/embedded_output_mode_tests.cpp
  )

  target_compile_features(svp-package-tests PRIVATE cxx_std_20)
  # The tests check with assert, which the release preset compiles out.
  target_compile_options(svp-package-tests PRIVATE -UNDEBUG)
  target_compile_features(svp-svpi-tests PRIVATE cxx_std_20)
  target_compile_features(svp-relationship-type-policy-tests PRIVATE cxx_std_20)
  target_compile_features(svp-visual-entity-artifact-writer-tests PRIVATE cxx_std_20)
  target_compile_features(svp-embedded-svpi-tests PRIVATE cxx_std_20)
  target_include_directories(svp-embedded-svpi-tests PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
  )

  target_compile_definitions(svp-svpi-tests PRIVATE
    SVP_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
  )

  target_link_libraries(svp-package-tests
    PRIVATE
      svp::package
      svp::media
      svp::vision
  )

  target_link_libraries(svp-svpi-tests
    PRIVATE
      svp::package
      svp::validation
      SQLite::SQLite3
  )

  target_link_libraries(svp-relationship-type-policy-tests
    PRIVATE
      svp::package
  )

  target_link_libraries(svp-visual-entity-artifact-writer-tests PRIVATE
    svp::package
  )

  target_link_libraries(svp-embedded-svpi-tests PRIVATE svp::package svp::exec)

  add_executable(svp-vision-tracking-reduce-tests
    tests/vision_tracking_reduce_tests.cpp
  )
  target_compile_features(svp-vision-tracking-reduce-tests PRIVATE cxx_std_20)
  target_link_libraries(svp-vision-tracking-reduce-tests
    PRIVATE
      svp::package
      svp::media
      svp::vision
  )
  add_test(NAME svp-vision-tracking-reduce-tests COMMAND svp-vision-tracking-reduce-tests)

  add_executable(svp-frame-source-identity-tests
    tests/frame_source_identity_tests.cpp
  )
  target_compile_features(svp-frame-source-identity-tests PRIVATE cxx_std_20)
  target_link_libraries(svp-frame-source-identity-tests
    PRIVATE
      svp::package
      svp::media
      svp::vision
  )
  add_test(NAME svp-frame-source-identity-tests COMMAND svp-frame-source-identity-tests)

  add_executable(svp-face-writers-tests
    tests/face_capture/face_writers_tests.cpp
  )
  target_compile_features(svp-face-writers-tests PRIVATE cxx_std_20)
  target_link_libraries(svp-face-writers-tests
    PRIVATE
      svp::package
      svp::models
      svp::vision
  )
  add_test(NAME svp-face-writers-tests COMMAND svp-face-writers-tests)

  add_test(NAME svp-package-tests COMMAND svp-package-tests)
  add_test(NAME svp-svpi-tests COMMAND svp-svpi-tests)
  add_test(NAME svp-relationship-type-policy-tests COMMAND svp-relationship-type-policy-tests)
  add_test(NAME svp-visual-entity-artifact-writer-tests COMMAND svp-visual-entity-artifact-writer-tests)
  add_test(NAME svp-embedded-svpi-tests COMMAND svp-embedded-svpi-tests)
endif()
