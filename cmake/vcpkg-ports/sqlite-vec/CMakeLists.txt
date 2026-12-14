cmake_minimum_required(VERSION 3.24)
project(sqlite-vec LANGUAGES C)

find_package(unofficial-sqlite3 CONFIG REQUIRED)

# Upstream generates sqlite-vec.h from this template in its Makefile. The
# release date stays empty so the generated header depends only on the pinned
# source; SQLITE_VEC_SOURCE records the pinned commit.
string(REPLACE "." ";" _svp_version_parts "${SQLITE_VEC_VERSION}")
list(GET _svp_version_parts 0 VERSION_MAJOR)
list(GET _svp_version_parts 1 VERSION_MINOR)
list(GET _svp_version_parts 2 VERSION_PATCH)
set(VERSION "${SQLITE_VEC_VERSION}")
set(DATE "")
set(SOURCE "${SQLITE_VEC_SOURCE_COMMIT}")
configure_file(sqlite-vec.h.tmpl "${CMAKE_CURRENT_BINARY_DIR}/sqlite-vec.h")

add_library(sqlite-vec STATIC sqlite-vec.c)
# SQLITE_CORE compiles against sqlite3.h instead of the loadable-extension API
# table; SQLITE_VEC_STATIC drops the export attribute. No SIMD flags are set,
# so distance math is the same portable code on every supported platform.
target_compile_definitions(sqlite-vec PUBLIC SQLITE_CORE SQLITE_VEC_STATIC)
target_include_directories(sqlite-vec PUBLIC
  "$<BUILD_INTERFACE:${CMAKE_CURRENT_BINARY_DIR}>"
  "$<INSTALL_INTERFACE:include>"
)
target_link_libraries(sqlite-vec PUBLIC unofficial::sqlite3::sqlite3)
if(UNIX)
  target_link_libraries(sqlite-vec PUBLIC m)
endif()

install(TARGETS sqlite-vec EXPORT unofficial-sqlite-vec-targets
  ARCHIVE DESTINATION lib
)
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/sqlite-vec.h" DESTINATION include)
install(EXPORT unofficial-sqlite-vec-targets
  NAMESPACE unofficial::sqlite-vec::
  DESTINATION share/unofficial-sqlite-vec
)
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/unofficial-sqlite-vec-config.cmake"
  "include(CMakeFindDependencyMacro)\n"
  "find_dependency(unofficial-sqlite3 CONFIG)\n"
  "include(\"\${CMAKE_CURRENT_LIST_DIR}/unofficial-sqlite-vec-targets.cmake\")\n"
)
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/unofficial-sqlite-vec-config.cmake"
  DESTINATION share/unofficial-sqlite-vec
)
