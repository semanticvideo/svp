set(SVP_RUNTIME_RESOURCE_ROOT "${CMAKE_BINARY_DIR}/tools/share/svp")

# The speech clip svp-builder's audio capacity calibration runs on
# (tools/svp-builder/src/calibration/speech_calibration_clip.hpp), found at
# share/svp/<SVP_SPEECH_CALIBRATION_CLIP_DATA_PATH> beside the tools: staged
# here for the build tree and installed by cmake/SvpInstall.cmake.
set(SVP_SPEECH_CALIBRATION_CLIP
  "${CMAKE_SOURCE_DIR}/tools/svp-builder/resources/calibration/speech-calibration.wav")
set(SVP_SPEECH_CALIBRATION_CLIP_DATA_PATH "calibration/speech-calibration.wav")
cmake_path(GET SVP_SPEECH_CALIBRATION_CLIP_DATA_PATH PARENT_PATH
  SVP_SPEECH_CALIBRATION_CLIP_DATA_DIR)

file(GLOB_RECURSE SVP_RUNTIME_RESOURCE_INPUTS CONFIGURE_DEPENDS
  "${CMAKE_SOURCE_DIR}/spec/registries/*"
  "${CMAKE_SOURCE_DIR}/spec/schemas/*"
)

add_custom_target(svp-runtime-resources
  COMMAND ${CMAKE_COMMAND} -E remove_directory
          "${SVP_RUNTIME_RESOURCE_ROOT}"
  COMMAND ${CMAKE_COMMAND} -E make_directory
          "${SVP_RUNTIME_RESOURCE_ROOT}"
  COMMAND ${CMAKE_COMMAND} -E copy_directory
          "${CMAKE_SOURCE_DIR}/spec/registries"
          "${SVP_RUNTIME_RESOURCE_ROOT}/registries"
  COMMAND ${CMAKE_COMMAND} -E copy_directory
          "${CMAKE_SOURCE_DIR}/spec/schemas"
          "${SVP_RUNTIME_RESOURCE_ROOT}/schemas"
  COMMAND ${CMAKE_COMMAND} -E make_directory
          "${SVP_RUNTIME_RESOURCE_ROOT}/${SVP_SPEECH_CALIBRATION_CLIP_DATA_DIR}"
  COMMAND ${CMAKE_COMMAND} -E copy
          "${SVP_SPEECH_CALIBRATION_CLIP}"
          "${SVP_RUNTIME_RESOURCE_ROOT}/${SVP_SPEECH_CALIBRATION_CLIP_DATA_PATH}"
  DEPENDS ${SVP_RUNTIME_RESOURCE_INPUTS} "${SVP_SPEECH_CALIBRATION_CLIP}"
  COMMENT "Staging SVP runtime registries, schemas, and the speech calibration clip"
  VERBATIM
)
