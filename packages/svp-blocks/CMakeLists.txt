find_path(BLAKE3_INCLUDE_DIR NAMES blake3.h REQUIRED)
find_library(BLAKE3_LIBRARY NAMES blake3 REQUIRED)
find_path(ZSTD_INCLUDE_DIR NAMES zstd.h REQUIRED)
find_library(ZSTD_LIBRARY NAMES zstd REQUIRED)

add_library(svp-blocks
  src/block_payload.cpp
  src/block_payload_reader.cpp
  src/block_stream.cpp
  src/block_writer.cpp
)

add_library(svp::blocks ALIAS svp-blocks)

target_include_directories(svp-blocks
  PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
  PRIVATE
    ${BLAKE3_INCLUDE_DIR}
    ${ZSTD_INCLUDE_DIR}
)

target_compile_features(svp-blocks PUBLIC cxx_std_20)

target_link_libraries(svp-blocks
  PRIVATE
    ${BLAKE3_LIBRARY}
    ${ZSTD_LIBRARY}
)

if(BUILD_TESTING)
  add_executable(svp-blocks-tests
    tests/block_writer_tests.cpp
  )

  target_compile_features(svp-blocks-tests PRIVATE cxx_std_20)

  target_link_libraries(svp-blocks-tests
    PRIVATE
      svp::blocks
  )

  add_test(NAME svp-blocks-tests COMMAND svp-blocks-tests)

  add_executable(svp-block-payload-reader-tests tests/block_payload_reader_tests.cpp)
  target_compile_features(svp-block-payload-reader-tests PRIVATE cxx_std_20)
  target_link_libraries(svp-block-payload-reader-tests PRIVATE svp::blocks)
  add_test(NAME svp-block-payload-reader-tests COMMAND svp-block-payload-reader-tests)

  add_executable(svp-block-sequence-tests tests/block_sequence_tests.cpp)
  target_compile_features(svp-block-sequence-tests PRIVATE cxx_std_20)
  target_link_libraries(svp-block-sequence-tests PRIVATE svp::blocks)
  add_test(NAME svp-block-sequence-tests COMMAND svp-block-sequence-tests)
endif()
