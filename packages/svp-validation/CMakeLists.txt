find_package(libzip CONFIG REQUIRED)
find_package(nlohmann_json CONFIG REQUIRED)
find_package(SQLite3 REQUIRED)
find_path(BLAKE3_INCLUDE_DIR NAMES blake3.h REQUIRED)
find_library(BLAKE3_LIBRARY NAMES blake3 REQUIRED)

add_library(svp-validation
  src/block_manifest_digest_validation.cpp
  src/block_stream_validation.cpp
  src/capture_validation.cpp
  src/color_record_validation.cpp
  src/code_registry.cpp
  src/diarization_validation.cpp
  src/entity_record_validation.cpp
  src/embedded_sidecar_copy.cpp
  src/embedded_svpi_transport_validator.cpp
  src/embedded_media_binding_validation.cpp
  src/embedding_category_validations.cpp
  # One coverage category's expected sources and checks each.
  src/transcript_chunk_embedding_validation.cpp
  src/visible_text_embedding_validation.cpp
  src/shot_keyframe_embedding_validation.cpp
  src/scene_embedding_validation.cpp
  src/entity_crop_embedding_validation.cpp
  src/speaker_embedding_validation.cpp
  src/speaker_voice/exclusive_speech.cpp
  src/speaker_voice/observation_check.cpp
  src/speaker_voice/diarization_status_check.cpp
  src/speaker_voice/omission_check.cpp
  src/speaker_voice/packaged_wav_extent.cpp
  src/speaker_voice/processor_check.cpp
  src/speaker_voice/processor_model_check.cpp
  src/speaker_voice/speaker_check.cpp
  src/speaker_voice/speaker_row_check.cpp
  src/speaker_voice/speaker_source.cpp
  src/speaker_voice/voice_package.cpp
  src/speaker_voice/voice_source_timelines.cpp
  src/speaker_voice/waveform_evidence.cpp
  # The optional face appearance layer.
  src/face_capture/absent_layer_check.cpp
  src/face_capture/appearance_check.cpp
  src/face_capture/capture_counts_check.cpp
  src/face_capture/capture_parameters.cpp
  src/face_capture/capture_record.cpp
  src/face_capture/detection_check.cpp
  src/face_capture/entity_check.cpp
  src/face_capture/face_ids.cpp
  src/face_capture/face_layer_validation.cpp
  src/face_capture/face_records.cpp
  src/face_capture/face_schema.cpp
  src/face_capture/processor_check.cpp
  src/face_capture/recorded_box.cpp
  src/face_capture/sample_coverage.cpp
  src/face_capture/snapshot_check.cpp
  src/face_capture/snapshot_file_check.cpp
  src/face_capture/snapshot_jpeg.cpp
  src/embedding_coverage_enumerators.cpp
  src/embedding_coverage_record.cpp
  src/embedding_coverage_validation.cpp
  src/embedding_finding_aggregator.cpp
  src/embedding_index_validation.cpp
  src/embedding_kind_rules.cpp
  src/embedding_model_provenance.cpp
  src/embedding_processor_records.cpp
  src/embedding_record_validation.cpp
  src/embedding_records.cpp
  src/embedding_reference_validation.cpp
  src/embedding_set_contracts.cpp
  src/embedding_source_layers.cpp
  src/embedding_unreferenced_blocks.cpp
  src/frame_source_identity_validation.cpp
  src/embedding_validation.cpp
  src/embedding_vector_reader.cpp
  src/equivalence/block_compare.cpp
  src/equivalence/block_payload_rules.cpp
  src/equivalence/build_metadata_registry.cpp
  src/equivalence/canonical_json_compare.cpp
  src/equivalence/derived_digest_registry.cpp
  src/equivalence/embedding_block_pairing.cpp
  src/equivalence/entry_layers.cpp
  src/equivalence/equivalence_ledger.cpp
  src/equivalence/finite_vector_rule.cpp
  src/equivalence/geometry_metrics.cpp
  src/equivalence/index_compare.cpp
  src/equivalence/json_entry_preparation.cpp
  src/equivalence/json_field_rules.cpp
  src/equivalence/json_pointer_pattern.cpp
  src/equivalence/json_value_diff.cpp
  src/equivalence/mask_metrics.cpp
  src/equivalence/package_archive.cpp
  src/equivalence/package_equivalence.cpp
  src/equivalence/package_equivalence_report.cpp
  src/equivalence/payload_metrics.cpp
  src/equivalence/sqlite_column_rules.cpp
  src/index_validation.cpp
  src/json_schema_subset.cpp
  src/json_text_encoding.cpp
  src/loudness_record_validation.cpp
  src/picture_health_validation.cpp
  src/camera_shake_validation.cpp
  src/spatial_block_record_validation.cpp
  src/spectrum_record_validation.cpp
  src/signal_health_validation.cpp
  src/signal_health/record_validation.cpp
  src/signal_health/recorded_ids.cpp
  src/signal_health/signal_health_context.cpp
  src/signal_health/summary_validation.cpp
  src/signal_health/value_shapes.cpp
  src/ocr_color_spec.cpp
  src/ocr_color_index_consistency.cpp
  src/record_file_reader.cpp
  src/report.cpp
  src/report_json.cpp
  src/resource_availability.cpp
  src/runtime_resources.cpp
  src/spec_asset_validation.cpp
  src/spec_assets.cpp
  src/transcript_language_validation.cpp
  src/sqlite_index_access.cpp
  src/temporary_path.cpp
  src/text_record_validation.cpp
  src/undecodable_audio_validation.cpp
  src/validator.cpp
  src/vec0_storage_tables.cpp
  src/svpi_embedding_validation.cpp
  src/svpi_validator.cpp
  src/zip_entry_reader.cpp
)

add_library(svp::validation ALIAS svp-validation)

target_include_directories(svp-validation
  PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
  PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
    ${BLAKE3_INCLUDE_DIR}
)

target_compile_features(svp-validation PUBLIC cxx_std_20)

target_link_libraries(svp-validation
  PUBLIC
    nlohmann_json::nlohmann_json
  PRIVATE
    libzip::zip
    SQLite::SQLite3
    ${BLAKE3_LIBRARY}
    svp::audio_transcript_language
    svp::audio_voice_selection
    svp::blocks
    svp::core
    svp::exec
    svp::models
    svp::package
    svp::vision
)

add_dependencies(svp-validation svp-runtime-resources)

if(BUILD_TESTING)
  set(SVP_VALIDATION_RUNTIME_RESOURCE_TEST_CWD
      "${CMAKE_CURRENT_BINARY_DIR}/runtime-resource-cwd")
  file(MAKE_DIRECTORY "${SVP_VALIDATION_RUNTIME_RESOURCE_TEST_CWD}")

  add_executable(svp-diarization-validation-tests
    tests/diarization_validation_tests.cpp
  )

  add_executable(svp-embedded-svpi-validation-tests
    tests/embedded_svpi_validation_tests.cpp
  )

  add_executable(svp-entity-record-validation-tests
    tests/entity_record_validation_tests.cpp
  )

  add_executable(svp-capture-validation-tests
    tests/capture_validation_tests.cpp
  )

  add_executable(svp-runtime-resource-tests
    tests/runtime_resource_tests.cpp
  )

  # These tests check with assert, so they keep it in every build type.
  add_executable(svp-transcript-language-validation-tests
    tests/transcript_language_validation_tests.cpp
  )
  target_compile_features(svp-transcript-language-validation-tests PRIVATE cxx_std_20)
  target_compile_options(svp-transcript-language-validation-tests PRIVATE -UNDEBUG)
  target_compile_definitions(svp-transcript-language-validation-tests PRIVATE
    SVP_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
  )
  target_link_libraries(svp-transcript-language-validation-tests PRIVATE
    svp::validation
    svp::package
  )
  add_test(NAME svp-transcript-language-validation-tests
           COMMAND svp-transcript-language-validation-tests)

  add_executable(svp-validation-temporary-file-tests
    tests/temporary_file_tests.cpp
  )
  target_compile_features(svp-validation-temporary-file-tests PRIVATE cxx_std_20)
  target_include_directories(svp-validation-temporary-file-tests PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
  )
  target_link_libraries(svp-validation-temporary-file-tests PRIVATE
    svp::exec
    SQLite::SQLite3
  )
  add_test(NAME svp-validation-temporary-file-tests
           COMMAND svp-validation-temporary-file-tests)

  add_executable(svp-package-equivalence-tests
    tests/package_equivalence_tests.cpp
  )
  target_compile_features(svp-package-equivalence-tests PRIVATE cxx_std_20)
  target_include_directories(svp-package-equivalence-tests PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
  )
  target_link_libraries(svp-package-equivalence-tests PRIVATE
    svp::validation
    svp::blocks
    libzip::zip
    SQLite::SQLite3
  )
  add_test(NAME svp-package-equivalence-tests
           COMMAND svp-package-equivalence-tests
                   ${CMAKE_SOURCE_DIR}/spec/registries/equivalence-profile.json)

  add_executable(svp-schema-fixture-tests
    tests/schema_fixture_tests.cpp
  )
  target_compile_features(svp-schema-fixture-tests PRIVATE cxx_std_20)
  target_include_directories(svp-schema-fixture-tests PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
  )
  target_compile_definitions(svp-schema-fixture-tests PRIVATE
    SVP_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
  )
  target_link_libraries(svp-schema-fixture-tests PRIVATE svp::validation)
  add_test(NAME svp-schema-fixture-tests COMMAND svp-schema-fixture-tests)

  add_executable(svp-signal-health-validation-tests
    tests/signal_health_validation_tests.cpp
  )
  target_compile_features(svp-signal-health-validation-tests PRIVATE cxx_std_20)
  # Checks with assert, so it keeps it in every build type.
  target_compile_options(svp-signal-health-validation-tests PRIVATE -UNDEBUG)
  target_compile_definitions(svp-signal-health-validation-tests PRIVATE
    SVP_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
  )
  target_link_libraries(svp-signal-health-validation-tests PRIVATE
    svp::validation
    svp::package
  )
  add_test(NAME svp-signal-health-validation-tests
           COMMAND svp-signal-health-validation-tests)

  add_executable(svp-undecodable-audio-validation-tests
    tests/undecodable_audio_validation_tests.cpp
  )
  target_compile_features(svp-undecodable-audio-validation-tests PRIVATE cxx_std_20)
  # Checks with assert, so it keeps it in every build type.
  target_compile_options(svp-undecodable-audio-validation-tests PRIVATE -UNDEBUG)
  target_compile_definitions(svp-undecodable-audio-validation-tests PRIVATE
    SVP_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
  )
  target_link_libraries(svp-undecodable-audio-validation-tests PRIVATE
    svp::validation
    svp::package
  )
  add_test(NAME svp-undecodable-audio-validation-tests
           COMMAND svp-undecodable-audio-validation-tests)

  add_executable(svp-picture-health-validation-tests
    tests/picture_health_validation_tests.cpp
  )
  target_compile_features(svp-picture-health-validation-tests PRIVATE cxx_std_20)
  # Checks with assert, so it keeps it in every build type.
  target_compile_options(svp-picture-health-validation-tests PRIVATE -UNDEBUG)
  target_compile_definitions(svp-picture-health-validation-tests PRIVATE
    SVP_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
  )
  target_link_libraries(svp-picture-health-validation-tests PRIVATE
    svp::validation
    svp::package
  )
  add_test(NAME svp-picture-health-validation-tests
           COMMAND svp-picture-health-validation-tests)

  add_executable(svp-camera-shake-validation-tests
    tests/camera_shake_validation_tests.cpp
  )
  target_compile_features(svp-camera-shake-validation-tests PRIVATE cxx_std_20)
  # Checks with assert, so it keeps it in every build type.
  target_compile_options(svp-camera-shake-validation-tests PRIVATE -UNDEBUG)
  target_compile_definitions(svp-camera-shake-validation-tests PRIVATE
    SVP_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
  )
  target_link_libraries(svp-camera-shake-validation-tests PRIVATE
    svp::validation
    svp::package
  )
  add_test(NAME svp-camera-shake-validation-tests
           COMMAND svp-camera-shake-validation-tests)

  add_executable(svp-report-json-tests tests/report_json_tests.cpp)
  target_compile_features(svp-report-json-tests PRIVATE cxx_std_20)
  target_link_libraries(svp-report-json-tests PRIVATE svp::validation)
  add_test(NAME svp-report-json-tests COMMAND svp-report-json-tests)

  # The tests of records and blocks, on packages the shared fixture builds.
  foreach(record_test IN ITEMS
      embedding_record embedding_coverage embedding_index spatial_block_record)
    string(REPLACE "_" "-" embedding_test_target svp-${record_test}-validation-tests)
    add_executable(${embedding_test_target}
      tests/${record_test}_validation_tests.cpp
      tests/embedding_test_package.cpp
    )
    target_compile_features(${embedding_test_target} PRIVATE cxx_std_20)
    target_include_directories(${embedding_test_target} PRIVATE
      ${CMAKE_CURRENT_SOURCE_DIR}/src
      ${CMAKE_CURRENT_SOURCE_DIR}/tests
    )
    target_compile_definitions(${embedding_test_target} PRIVATE
      SVP_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
    )
    target_link_libraries(${embedding_test_target} PRIVATE
      svp::validation
      svp::blocks
      svp::exec
      svp::models
      svp::package
      SQLite::SQLite3
    )
    add_test(NAME ${embedding_test_target} COMMAND ${embedding_test_target})
  endforeach()

  add_executable(svp-frame-source-identity-validation-tests
    tests/frame_source_identity_validation_tests.cpp
    tests/embedding_test_package.cpp
  )
  target_compile_features(svp-frame-source-identity-validation-tests PRIVATE cxx_std_20)
  target_include_directories(svp-frame-source-identity-validation-tests PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/tests
  )
  target_compile_definitions(svp-frame-source-identity-validation-tests PRIVATE
    SVP_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
  )
  target_link_libraries(svp-frame-source-identity-validation-tests PRIVATE
    svp::validation
    svp::blocks
    svp::models
    svp::package
    SQLite::SQLite3
  )
  add_test(NAME svp-frame-source-identity-validation-tests
           COMMAND svp-frame-source-identity-validation-tests)

  # The optional face appearance layer.
  foreach(face_test IN ITEMS face_capture_state face_record face_snapshot)
    string(REPLACE "_" "-" face_test_target svp-${face_test}-validation-tests)
    add_executable(${face_test_target}
      tests/${face_test}_validation_tests.cpp
      tests/embedding_test_package.cpp
      tests/face_test_layer.cpp
      tests/face_test_picture.cpp
    )
    target_compile_features(${face_test_target} PRIVATE cxx_std_20)
    target_include_directories(${face_test_target} PRIVATE
      ${CMAKE_CURRENT_SOURCE_DIR}/src
      ${CMAKE_CURRENT_SOURCE_DIR}/tests
    )
    target_compile_definitions(${face_test_target} PRIVATE
      SVP_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
    )
    target_link_libraries(${face_test_target} PRIVATE
      svp::validation
      svp::blocks
      svp::models
      svp::package
      svp::vision
      libzip::zip
      SQLite::SQLite3
    )
    add_test(NAME ${face_test_target} COMMAND ${face_test_target})
  endforeach()

  add_executable(svp-face-snapshot-jpeg-tests
    tests/face_snapshot_jpeg_tests.cpp
    tests/face_test_picture.cpp
  )
  target_compile_features(svp-face-snapshot-jpeg-tests PRIVATE cxx_std_20)
  target_include_directories(svp-face-snapshot-jpeg-tests PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
    ${CMAKE_CURRENT_SOURCE_DIR}/tests
  )
  target_link_libraries(svp-face-snapshot-jpeg-tests PRIVATE svp::validation svp::vision)
  add_test(NAME svp-face-snapshot-jpeg-tests COMMAND svp-face-snapshot-jpeg-tests)

  target_compile_features(svp-diarization-validation-tests PRIVATE cxx_std_20)
  target_compile_features(svp-embedded-svpi-validation-tests PRIVATE cxx_std_20)
  target_compile_features(svp-entity-record-validation-tests PRIVATE cxx_std_20)
  target_compile_features(svp-capture-validation-tests PRIVATE cxx_std_20)
  target_compile_features(svp-runtime-resource-tests PRIVATE cxx_std_20)
  # These tests check with assert, so they keep it in every build type.
  foreach(assert_test IN ITEMS
      svp-diarization-validation-tests
      svp-entity-record-validation-tests
      svp-capture-validation-tests
      svp-runtime-resource-tests)
    target_compile_options(${assert_test} PRIVATE -UNDEBUG)
  endforeach()
  target_compile_definitions(svp-runtime-resource-tests PRIVATE
    SVP_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
    SVP_RUNTIME_RESOURCE_DIR="${SVP_RUNTIME_RESOURCE_ROOT}"
    SVP_VALID_FIXTURE="${CMAKE_SOURCE_DIR}/fixtures/phase-04-ocr-color/valid/dashboard_number.svp"
  )
  set_target_properties(svp-runtime-resource-tests PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/tools/svp-validation"
  )
  set_target_properties(svp-embedded-svpi-validation-tests PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/tools/svp-validation"
  )

  target_link_libraries(svp-diarization-validation-tests
    PRIVATE
      svp::validation
      svp::package
  )

  target_link_libraries(svp-embedded-svpi-validation-tests PRIVATE
    svp::validation
    svp::package
    libzip::zip
  )

  target_link_libraries(svp-entity-record-validation-tests PRIVATE
    svp::validation
    svp::package
  )

  target_link_libraries(svp-capture-validation-tests PRIVATE
    svp::validation
    svp::package
  )

  target_link_libraries(svp-runtime-resource-tests PRIVATE
    svp::core
    svp::package
    svp::validation
  )

  add_test(NAME svp-diarization-validation-tests
           COMMAND svp-diarization-validation-tests
           WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR})
  add_test(NAME svp-embedded-svpi-validation-tests
           COMMAND svp-embedded-svpi-validation-tests
           WORKING_DIRECTORY ${SVP_VALIDATION_RUNTIME_RESOURCE_TEST_CWD})
  add_test(NAME svp-entity-record-validation-tests
           COMMAND svp-entity-record-validation-tests
           WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR})
  add_test(NAME svp-capture-validation-tests
           COMMAND svp-capture-validation-tests
           WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR})
  add_test(NAME svp-runtime-resource-tests
           COMMAND svp-runtime-resource-tests)
endif()
