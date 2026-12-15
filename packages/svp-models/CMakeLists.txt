find_package(nlohmann_json CONFIG REQUIRED)

find_path(BLAKE3_INCLUDE_DIR NAMES blake3.h REQUIRED)
find_library(BLAKE3_LIBRARY NAMES blake3 REQUIRED)

# ONNX Runtime is optional. When found, SVP_MODEL_ONNX_RUNTIME_AVAILABLE is defined
# and the runtime layer links against onnxruntime. When not found, the runtime
# layer gracefully reports ONNX Runtime as unavailable. The package is
# Microsoft's prebuilt shared library (cmake/vcpkg-ports/onnxruntime).
find_package(onnxruntime CONFIG QUIET)
if(TARGET onnxruntime::onnxruntime)
  set(SVP_MODEL_ONNX_RUNTIME_AVAILABLE TRUE)
else()
  set(SVP_MODEL_ONNX_RUNTIME_AVAILABLE FALSE)
endif()

if(SVP_MODEL_ONNX_RUNTIME_AVAILABLE)
  find_path(SVP_ONNXRUNTIME_INCLUDE_DIR
    NAMES onnxruntime_cxx_api.h
    PATH_SUFFIXES onnxruntime onnxruntime/core/session
    REQUIRED)

  find_path(SVP_COREML_PROVIDER_INCLUDE_DIR
    NAMES coreml_provider_factory.h
    HINTS ${SVP_ONNXRUNTIME_INCLUDE_DIR}
    PATH_SUFFIXES . onnxruntime core/providers/coreml onnxruntime/core/providers/coreml)

  find_library(SVP_ONNXRUNTIME_COREML_PROVIDER_LIBRARY
    NAMES onnxruntime_providers_coreml)
  find_library(SVP_COREML_PROTO_LIBRARY
    NAMES coreml_proto)
endif()

# Canonical model identity rules (model_id, model_bundle_id). Kept in its own
# target with no ONNX Runtime or BLAKE3 dependency so contract-only libraries
# (svp-exec) can validate model identities without linking the model runtime.
add_library(svp-models-identity
  src/model_id.cpp
)

add_library(svp::models_identity ALIAS svp-models-identity)

target_include_directories(svp-models-identity
  PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

target_compile_features(svp-models-identity PUBLIC cxx_std_20)

target_link_libraries(svp-models-identity
  PUBLIC
    svp::core
)

# Explicit runtime thread counts (ThreadPlan). No ONNX Runtime dependency, so
# contract-only libraries can carry a plan without linking model runtimes.
add_library(svp-models-thread-plan
  src/thread_plan.cpp
  src/thread_plan_json.cpp
  src/thread_plan_overrides.cpp
)

add_library(svp::models_thread_plan ALIAS svp-models-thread-plan)

target_include_directories(svp-models-thread-plan
  PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

target_compile_features(svp-models-thread-plan PUBLIC cxx_std_20)

target_link_libraries(svp-models-thread-plan
  PUBLIC
    nlohmann_json::nlohmann_json
)

add_library(svp-models
  src/bundle_digest.cpp
  src/cache.cpp
  src/canonical_cbor.cpp
  src/canonical_control_json.cpp
  src/error.cpp
  src/hash.cpp
  src/manifest.cpp
  src/model_lock.cpp
  src/reference_model_set.cpp
  src/runtime.cpp
  src/verification.cpp
)

add_library(svp::models ALIAS svp-models)

target_include_directories(svp-models
  PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
  PRIVATE
    ${BLAKE3_INCLUDE_DIR}
)

target_compile_features(svp-models PUBLIC cxx_std_20)

if(SVP_MODEL_ONNX_RUNTIME_AVAILABLE)
  target_compile_definitions(svp-models PUBLIC SVP_ONNX_RUNTIME_AVAILABLE=1)
  target_include_directories(svp-models PUBLIC ${SVP_ONNXRUNTIME_INCLUDE_DIR})
  if(SVP_COREML_PROVIDER_INCLUDE_DIR)
    target_compile_definitions(svp-models PRIVATE SVP_COREML_AVAILABLE=1)
    target_include_directories(svp-models PRIVATE ${SVP_COREML_PROVIDER_INCLUDE_DIR})
    if(SVP_ONNXRUNTIME_COREML_PROVIDER_LIBRARY)
      target_link_libraries(svp-models PRIVATE ${SVP_ONNXRUNTIME_COREML_PROVIDER_LIBRARY})
    endif()
    if(SVP_COREML_PROTO_LIBRARY)
      target_link_libraries(svp-models PRIVATE ${SVP_COREML_PROTO_LIBRARY})
    endif()
  endif()

  # Keep ONNX headers and runtime library from the same CMake package. Sherpa's
  # C API is discovered separately by the audio diarization boundary.
  target_link_libraries(svp-models PUBLIC onnxruntime::onnxruntime)
endif()

target_link_libraries(svp-models
  PUBLIC
    nlohmann_json::nlohmann_json
    svp::core
    svp::models_identity
    svp::models_thread_plan
  PRIVATE
    ${BLAKE3_LIBRARY}
)

if(BUILD_TESTING)
  add_executable(svp-models-bundle-digest-tests
    tests/bundle_digest_tests.cpp
  )

  target_compile_features(svp-models-bundle-digest-tests PRIVATE cxx_std_20)

  target_include_directories(svp-models-bundle-digest-tests PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
  )

  target_link_libraries(svp-models-bundle-digest-tests
    PRIVATE
      svp::models
  )

  add_test(NAME svp-models-bundle-digest-tests
           COMMAND svp-models-bundle-digest-tests)

  add_executable(svp-models-model-lock-tests
    tests/model_lock_tests.cpp
  )

  target_compile_features(svp-models-model-lock-tests PRIVATE cxx_std_20)

  target_link_libraries(svp-models-model-lock-tests
    PRIVATE
      svp::models
  )

  add_test(NAME svp-models-model-lock-tests
           COMMAND svp-models-model-lock-tests)

  add_executable(svp-models-reference-model-set-tests
    tests/reference_model_set_tests.cpp
  )

  target_compile_features(svp-models-reference-model-set-tests PRIVATE cxx_std_20)

  target_link_libraries(svp-models-reference-model-set-tests
    PRIVATE
      svp::models
  )

  add_test(NAME svp-models-reference-model-set-tests
           COMMAND svp-models-reference-model-set-tests
                   ${CMAKE_SOURCE_DIR}/spec/registries/reference-model-set.json)

  # Runs a small model the test writes itself; skips without ONNX Runtime.
  add_executable(svp-models-onnx-outputs-tests
    tests/onnx_outputs_tests.cpp
  )

  target_compile_features(svp-models-onnx-outputs-tests PRIVATE cxx_std_20)

  target_link_libraries(svp-models-onnx-outputs-tests
    PRIVATE
      svp::models
  )

  add_test(NAME svp-models-onnx-outputs-tests
           COMMAND svp-models-onnx-outputs-tests)
  set_tests_properties(svp-models-onnx-outputs-tests PROPERTIES
    SKIP_REGULAR_EXPRESSION "^Skipping:")

  add_executable(svp-models-thread-plan-tests
    tests/thread_plan_tests.cpp
  )

  target_compile_features(svp-models-thread-plan-tests PRIVATE cxx_std_20)
  target_compile_options(svp-models-thread-plan-tests PRIVATE -UNDEBUG)

  target_link_libraries(svp-models-thread-plan-tests
    PRIVATE
      svp::models_thread_plan
  )

  add_test(NAME svp-models-thread-plan-tests
           COMMAND svp-models-thread-plan-tests)
endif()
