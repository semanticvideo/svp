include(GNUInstallDirs)

find_program(SVP_RMDIR_EXECUTABLE NAMES rmdir REQUIRED)

set(SVP_PUBLIC_CLI_TARGETS
  svp-builder
  svp-validator
  svp-inspector
  svp-models-tool
)

foreach(target IN LISTS SVP_PUBLIC_CLI_TARGETS)
  if(NOT TARGET "${target}")
    message(FATAL_ERROR "Public CLI target does not exist: ${target}")
  endif()
endforeach()

# --- ONNX Runtime ------------------------------------------------------------
# The CLI tools link Microsoft's prebuilt ONNX Runtime shared library
# (cmake/vcpkg-ports/onnxruntime). It is installed where the runtime bundle
# keeps its libraries, so one file serves svp-builder and sherpa-onnx, and a
# coordinator's runtime (which carries that directory) gives each worker the
# library its svp-builder loads. A worker lays every runtime out as
# bin/svp-builder and libexec/svp/runtime/lib (kRuntimeLibraryDir in
# svp/exec/worker/worker_layout.hpp), so that location is in the rpath of
# both build-tree and installed tools.
set(SVP_ONNXRUNTIME_LIBRARY "")
# Set when the library is installed on its own (no bundle), for the install
# verification test (SvpInstallVerification.cmake.in).
set(SVP_ONNXRUNTIME_LIBRARY_INSTALL_PATH "")
set(SVP_RUNTIME_LIBRARY_INSTALL_DIR "${CMAKE_INSTALL_LIBEXECDIR}/svp/runtime/lib")
if(TARGET onnxruntime::onnxruntime)
  get_target_property(SVP_ONNXRUNTIME_LIBRARY onnxruntime::onnxruntime IMPORTED_LOCATION)
  if(APPLE)
    set(svp_executable_origin "@executable_path")
  else()
    set(svp_executable_origin "$ORIGIN")
  endif()
  # The FULL_ forms stay right when an install directory is absolute.
  file(RELATIVE_PATH svp_bin_to_runtime_lib
    "${CMAKE_INSTALL_FULL_BINDIR}"
    "${CMAKE_INSTALL_FULL_LIBEXECDIR}/svp/runtime/lib"
  )
  set(svp_worker_runtime_rpath "${svp_executable_origin}/../libexec/svp/runtime/lib")
  set(svp_install_rpath
    "${svp_executable_origin}/${svp_bin_to_runtime_lib}"
    "${svp_worker_runtime_rpath}"
  )
  list(REMOVE_DUPLICATES svp_install_rpath)
  set_property(TARGET ${SVP_PUBLIC_CLI_TARGETS} PROPERTY INSTALL_RPATH "${svp_install_rpath}")
  set_property(TARGET ${SVP_PUBLIC_CLI_TARGETS} APPEND PROPERTY BUILD_RPATH
    "${svp_worker_runtime_rpath}"
  )
endif()

install(TARGETS ${SVP_PUBLIC_CLI_TARGETS}
  RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}"
)

file(GLOB_RECURSE SVP_INSTALL_REGISTRY_RELATIVE_FILES
  CONFIGURE_DEPENDS
  LIST_DIRECTORIES false
  RELATIVE "${CMAKE_SOURCE_DIR}/spec/registries"
  "${CMAKE_SOURCE_DIR}/spec/registries/*.json"
)
file(GLOB_RECURSE SVP_INSTALL_SCHEMA_RELATIVE_FILES
  CONFIGURE_DEPENDS
  LIST_DIRECTORIES false
  RELATIVE "${CMAKE_SOURCE_DIR}/spec/schemas"
  "${CMAKE_SOURCE_DIR}/spec/schemas/*.json"
)
list(SORT SVP_INSTALL_REGISTRY_RELATIVE_FILES)
list(SORT SVP_INSTALL_SCHEMA_RELATIVE_FILES)

foreach(relative_path IN LISTS SVP_INSTALL_REGISTRY_RELATIVE_FILES)
  cmake_path(GET relative_path PARENT_PATH relative_directory)
  install(FILES "${CMAKE_SOURCE_DIR}/spec/registries/${relative_path}"
    DESTINATION "${CMAKE_INSTALL_DATADIR}/svp/registries/${relative_directory}"
  )
endforeach()

foreach(relative_path IN LISTS SVP_INSTALL_SCHEMA_RELATIVE_FILES)
  cmake_path(GET relative_path PARENT_PATH relative_directory)
  install(FILES "${CMAKE_SOURCE_DIR}/spec/schemas/${relative_path}"
    DESTINATION "${CMAKE_INSTALL_DATADIR}/svp/schemas/${relative_directory}"
  )
endforeach()

# The speech calibration clip (cmake/SvpRuntimeResources.cmake), where
# svp-builder looks for it: share/svp beside the installed bin/.
set(SVP_INSTALL_SPEECH_CALIBRATION_CLIP
  "${CMAKE_INSTALL_DATADIR}/svp/${SVP_SPEECH_CALIBRATION_CLIP_DATA_PATH}")
install(FILES "${SVP_SPEECH_CALIBRATION_CLIP}"
  DESTINATION "${CMAKE_INSTALL_DATADIR}/svp/${SVP_SPEECH_CALIBRATION_CLIP_DATA_DIR}"
)

# --- Optional runtime bundle ----------------------------------------------------
# A runtime bundle built by distribution/runtime-bundle (pinned ffmpeg, ffprobe,
# sherpa-onnx, and ONNX Runtime) is installed only when this variable names
# its output directory. Left empty, the install is exactly the CLI tools and
# resources above, and svp-builder uses tools from PATH as before.
set(SVP_RUNTIME_BUNDLE_DIR "" CACHE PATH
  "Built runtime bundle directory to install into <prefix>/libexec/svp/runtime (empty: none)")

set(SVP_INSTALL_RUNTIME_RELATIVE_FILES)
set(SVP_RUNTIME_INSTALL_DIR "")
if(NOT SVP_RUNTIME_BUNDLE_DIR STREQUAL "")
  # svp-builder looks for the bundle at <real exe dir>/../libexec/svp/runtime
  # (kRuntimeBundleDirFromExecutableDir in svp/builder/runtime_tools.hpp), so
  # the bundle can only be installed with the default bin/libexec layout.
  if(NOT CMAKE_INSTALL_BINDIR STREQUAL "bin" OR
     NOT CMAKE_INSTALL_LIBEXECDIR STREQUAL "libexec")
    message(FATAL_ERROR
      "SVP_RUNTIME_BUNDLE_DIR requires CMAKE_INSTALL_BINDIR=bin and "
      "CMAKE_INSTALL_LIBEXECDIR=libexec; svp-builder finds the bundle at "
      "../libexec/svp/runtime relative to itself."
    )
  endif()
  set(SVP_RUNTIME_INSTALL_DIR "${CMAKE_INSTALL_LIBEXECDIR}/svp/runtime")

  set(svp_runtime_components "${SVP_RUNTIME_BUNDLE_DIR}/components.json")
  if(NOT EXISTS "${svp_runtime_components}")
    message(FATAL_ERROR
      "SVP_RUNTIME_BUNDLE_DIR has no components.json: ${SVP_RUNTIME_BUNDLE_DIR}\n"
      "Build the bundle and run distribution/runtime-bundle/write-components-manifest.sh first."
    )
  endif()
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
    "${svp_runtime_components}"
  )

  # The executables and libraries are exactly the files components.json
  # declares; the license texts ship with them for redistribution.
  file(READ "${svp_runtime_components}" svp_runtime_components_json)
  string(JSON svp_runtime_component_count
    LENGTH "${svp_runtime_components_json}" components)
  if(svp_runtime_component_count EQUAL 0)
    message(FATAL_ERROR "components.json declares no components: ${svp_runtime_components}")
  endif()
  math(EXPR svp_runtime_last_component "${svp_runtime_component_count} - 1")
  foreach(component_index RANGE ${svp_runtime_last_component})
    string(JSON svp_runtime_file_count
      LENGTH "${svp_runtime_components_json}" components ${component_index} files)
    if(svp_runtime_file_count EQUAL 0)
      continue()
    endif()
    math(EXPR svp_runtime_last_file "${svp_runtime_file_count} - 1")
    foreach(file_index RANGE ${svp_runtime_last_file})
      string(JSON relative_path GET "${svp_runtime_components_json}"
        components ${component_index} files ${file_index} path)
      if(NOT EXISTS "${SVP_RUNTIME_BUNDLE_DIR}/${relative_path}")
        message(FATAL_ERROR
          "components.json lists a file the bundle does not contain: "
          "${SVP_RUNTIME_BUNDLE_DIR}/${relative_path}"
        )
      endif()
      list(APPEND SVP_INSTALL_RUNTIME_RELATIVE_FILES "${relative_path}")
    endforeach()
  endforeach()
  file(GLOB_RECURSE svp_runtime_license_files
    LIST_DIRECTORIES false
    RELATIVE "${SVP_RUNTIME_BUNDLE_DIR}"
    "${SVP_RUNTIME_BUNDLE_DIR}/licenses/*"
  )
  list(APPEND SVP_INSTALL_RUNTIME_RELATIVE_FILES
    ${svp_runtime_license_files}
    components.json
  )

  # The bundle's ONNX Runtime is the library the tools are linked and tested
  # against: both come from the package pinned in
  # cmake/vcpkg-ports/onnxruntime/package.env, unmodified.
  if(SVP_ONNXRUNTIME_LIBRARY)
    cmake_path(GET SVP_ONNXRUNTIME_LIBRARY FILENAME svp_onnxruntime_name)
    set(svp_bundle_onnxruntime "${SVP_RUNTIME_BUNDLE_DIR}/lib/${svp_onnxruntime_name}")
    if(NOT "lib/${svp_onnxruntime_name}" IN_LIST SVP_INSTALL_RUNTIME_RELATIVE_FILES)
      message(FATAL_ERROR
        "The runtime bundle has no lib/${svp_onnxruntime_name}, which svp-builder links: "
        "${SVP_RUNTIME_BUNDLE_DIR}"
      )
    endif()
    file(SHA256 "${SVP_ONNXRUNTIME_LIBRARY}" svp_linked_onnxruntime_sha256)
    file(SHA256 "${svp_bundle_onnxruntime}" svp_bundle_onnxruntime_sha256)
    if(NOT svp_linked_onnxruntime_sha256 STREQUAL svp_bundle_onnxruntime_sha256)
      message(FATAL_ERROR
        "The runtime bundle's ONNX Runtime differs from the one svp-builder links:\n"
        "  ${svp_bundle_onnxruntime}\n  ${SVP_ONNXRUNTIME_LIBRARY}\n"
        "Rebuild the bundle (distribution/runtime-bundle/build-sherpa-onnx.sh)."
      )
    endif()
  endif()
  list(REMOVE_DUPLICATES SVP_INSTALL_RUNTIME_RELATIVE_FILES)
  list(SORT SVP_INSTALL_RUNTIME_RELATIVE_FILES)

  foreach(relative_path IN LISTS SVP_INSTALL_RUNTIME_RELATIVE_FILES)
    cmake_path(GET relative_path PARENT_PATH relative_directory)
    set(svp_runtime_destination "${SVP_RUNTIME_INSTALL_DIR}/${relative_directory}")
    if(relative_path MATCHES "^bin/")
      install(PROGRAMS "${SVP_RUNTIME_BUNDLE_DIR}/${relative_path}"
        DESTINATION "${svp_runtime_destination}"
      )
    else()
      install(FILES "${SVP_RUNTIME_BUNDLE_DIR}/${relative_path}"
        DESTINATION "${svp_runtime_destination}"
      )
    endif()
  endforeach()

  # A worker that coordinates a whole video (build-batch) runs the full build,
  # including strict validation, which needs the registries and schemas, so
  # they are part of the runtime a coordinator sends its workers, as is the
  # speech calibration clip, so a worker's svp-builder finds it as an
  # installed one does.
  set(svp_runtime_data_arguments --add "svp-data=${SVP_INSTALL_SPEECH_CALIBRATION_CLIP}")
  foreach(relative_path IN LISTS SVP_INSTALL_REGISTRY_RELATIVE_FILES)
    list(APPEND svp_runtime_data_arguments --add
         "svp-data=${CMAKE_INSTALL_DATADIR}/svp/registries/${relative_path}")
  endforeach()
  foreach(relative_path IN LISTS SVP_INSTALL_SCHEMA_RELATIVE_FILES)
    list(APPEND svp_runtime_data_arguments --add
         "svp-data=${CMAKE_INSTALL_DATADIR}/svp/schemas/${relative_path}")
  endforeach()

  # The runtime identity covers the installed svp-builder as well as the
  # bundle, so it is written after both are in place. svp-runtime-manifest
  # also checks every bundled file against its components.json digest, and
  # first writes release.json, the install's release stamp that orders
  # runtimes for worker self-update (runtime_release.hpp).
  install(CODE "
    set(svp_runtime_data_arguments \"${svp_runtime_data_arguments}\")
    set(svp_runtime_root \"\$ENV{DESTDIR}\${CMAKE_INSTALL_PREFIX}\")
    execute_process(
      COMMAND \"$<TARGET_FILE:svp-runtime-manifest>\" write
              --root \"\${svp_runtime_root}\"
              --bundle-dir \"${SVP_RUNTIME_INSTALL_DIR}\"
              --add \"svp-builder=${CMAKE_INSTALL_BINDIR}/$<TARGET_FILE_NAME:svp-builder>\"
              \${svp_runtime_data_arguments}
      RESULT_VARIABLE svp_runtime_manifest_result
      OUTPUT_VARIABLE svp_runtime_id
      ERROR_VARIABLE svp_runtime_manifest_error
      OUTPUT_STRIP_TRAILING_WHITESPACE
    )
    if(NOT svp_runtime_manifest_result EQUAL 0)
      message(FATAL_ERROR \"Writing the runtime manifest failed: \${svp_runtime_manifest_error}\")
    endif()
    list(APPEND CMAKE_INSTALL_MANIFEST_FILES
      \"\${CMAKE_INSTALL_PREFIX}/${SVP_RUNTIME_INSTALL_DIR}/release.json\"
      \"\${CMAKE_INSTALL_PREFIX}/${SVP_RUNTIME_INSTALL_DIR}/manifest.json\")
    message(STATUS \"Installed runtime manifest (runtime_id \${svp_runtime_id})\")
  ")
elseif(SVP_ONNXRUNTIME_LIBRARY)
  # Without a bundle, the tools' ONNX Runtime is installed on its own.
  install(FILES "${SVP_ONNXRUNTIME_LIBRARY}"
    DESTINATION "${SVP_RUNTIME_LIBRARY_INSTALL_DIR}"
  )
  cmake_path(GET SVP_ONNXRUNTIME_LIBRARY FILENAME svp_onnxruntime_name)
  set(SVP_ONNXRUNTIME_LIBRARY_INSTALL_PATH
    "${SVP_RUNTIME_LIBRARY_INSTALL_DIR}/${svp_onnxruntime_name}")
endif()

# The install verification test (SvpInstallVerification.cmake.in) runs the
# manifest verifier; configure_file cannot expand generator expressions.
set(SVP_RUNTIME_MANIFEST_TOOL_FILE "${CMAKE_BINARY_DIR}/cmake/svp-runtime-manifest-path.txt")
file(GENERATE
  OUTPUT "${SVP_RUNTIME_MANIFEST_TOOL_FILE}"
  CONTENT "$<TARGET_FILE:svp-runtime-manifest>"
)

configure_file(
  "${CMAKE_SOURCE_DIR}/cmake/SvpUninstall.cmake.in"
  "${CMAKE_BINARY_DIR}/cmake/SvpUninstall.cmake"
  @ONLY
)

add_custom_target(uninstall
  COMMAND "${CMAKE_COMMAND}" -P "${CMAKE_BINARY_DIR}/cmake/SvpUninstall.cmake"
  COMMENT "Uninstalling files from the most recent CMake install"
  VERBATIM
)
