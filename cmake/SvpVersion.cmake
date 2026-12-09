# Two versions, owned here and checked against every copy at configure time.
#
# SVP_TOOL_VERSION is the version of these reference tools (svp-builder,
# svp-validator, svp-inspector, ...). It follows Semantic Versioning 2.0.0
# (https://semver.org) and names each release: tag v<SVP_TOOL_VERSION>, with
# a CHANGELOG.md section of the same number (docs/releasing.md).
#
# SVP_SPEC_VERSION and SVP_RELEASE_STAGE identify the SVP specification the
# tools implement (spec/), which is versioned on its own.
set(SVP_TOOL_VERSION "0.2.0")
set(SVP_SPEC_VERSION "1.0")
set(SVP_RELEASE_STAGE "RC2")

# Semantic Versioning 2.0.0's own pattern, without build metadata.
set(SVP_SEMVER_REGEX
  "^(0|[1-9][0-9]*)\\.(0|[1-9][0-9]*)\\.(0|[1-9][0-9]*)(-((0|[1-9][0-9]*|[0-9]*[a-zA-Z-][0-9a-zA-Z-]*)(\\.(0|[1-9][0-9]*|[0-9]*[a-zA-Z-][0-9a-zA-Z-]*))*))?$")
if(NOT SVP_TOOL_VERSION MATCHES "${SVP_SEMVER_REGEX}")
  message(FATAL_ERROR "SVP_TOOL_VERSION '${SVP_TOOL_VERSION}' is not a Semantic Version")
endif()
# project(VERSION) takes the numeric part only.
set(SVP_TOOL_VERSION_NUMBER "${CMAKE_MATCH_1}.${CMAKE_MATCH_2}.${CMAKE_MATCH_3}")
if(NOT SVP_SPEC_VERSION MATCHES "^[0-9]+\\.[0-9]+$")
  message(FATAL_ERROR "SVP_SPEC_VERSION '${SVP_SPEC_VERSION}' must be major.minor")
endif()

file(READ "${CMAKE_CURRENT_LIST_DIR}/../vcpkg.json" SVP_VCPKG_MANIFEST)
string(JSON SVP_VCPKG_VERSION GET "${SVP_VCPKG_MANIFEST}" version-string)
if(NOT SVP_VCPKG_VERSION STREQUAL SVP_TOOL_VERSION)
  message(FATAL_ERROR
    "vcpkg.json version-string '${SVP_VCPKG_VERSION}' must match '${SVP_TOOL_VERSION}'")
endif()

file(READ
  "${CMAKE_CURRENT_LIST_DIR}/../packages/svp-core/include/svp/core/version.hpp"
  SVP_VERSION_HEADER
)
foreach(SVP_REQUIRED_HEADER_VALUE
    "kSpecVersion = \"${SVP_SPEC_VERSION}\""
    "kSpecReleaseStage = \"${SVP_RELEASE_STAGE}\""
    "kToolVersion = \"${SVP_TOOL_VERSION}\"")
  string(FIND "${SVP_VERSION_HEADER}" "${SVP_REQUIRED_HEADER_VALUE}" SVP_VALUE_POSITION)
  if(SVP_VALUE_POSITION EQUAL -1)
    message(FATAL_ERROR
      "version.hpp must contain '${SVP_REQUIRED_HEADER_VALUE}'")
  endif()
endforeach()

file(READ "${CMAKE_CURRENT_LIST_DIR}/../README.md" SVP_README)
set(SVP_README_VERSION_LABEL "SVP v${SVP_SPEC_VERSION} ${SVP_RELEASE_STAGE}")
string(FIND "${SVP_README}" "${SVP_README_VERSION_LABEL}" SVP_README_VERSION_POSITION)
if(SVP_README_VERSION_POSITION EQUAL -1)
  message(FATAL_ERROR
    "README.md must identify the specification as '${SVP_README_VERSION_LABEL}'")
endif()
