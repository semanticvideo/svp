# sqlite-vec is pinned to the upstream release commit for v0.1.9 (tag
# v0.1.9), so upstream pre-v1 changes never reach SVP without a deliberate
# bump of REF, SHA512 and the version in vcpkg.json.
#
# SVP links the extension statically and registers it in code with
# sqlite3_vec_init, so loadable extensions stay disabled on every connection.
vcpkg_check_linkage(ONLY_STATIC_LIBRARY)

set(svp_sqlite_vec_commit e9f598abfa0c06b328d8fe5da9c3760cce74be10)

vcpkg_from_github(
  OUT_SOURCE_PATH SOURCE_PATH
  REPO asg017/sqlite-vec
  REF "${svp_sqlite_vec_commit}"
  SHA512 f1521e2007151a30d47e0e348aa9240738f102df44a4f0c63783d4410ccca40aa3c4da7f6ce64ddb187f398460ffb611755892bdbc139f5a54790233ac8053be
  HEAD_REF main
)

file(STRINGS "${SOURCE_PATH}/VERSION" svp_sqlite_vec_upstream_version LIMIT_COUNT 1)
if(NOT svp_sqlite_vec_upstream_version STREQUAL VERSION)
  message(FATAL_ERROR "vcpkg.json version ${VERSION} differs from upstream VERSION ${svp_sqlite_vec_upstream_version}")
endif()

file(COPY "${CMAKE_CURRENT_LIST_DIR}/CMakeLists.txt" DESTINATION "${SOURCE_PATH}")

vcpkg_cmake_configure(
  SOURCE_PATH "${SOURCE_PATH}"
  OPTIONS
    "-DSQLITE_VEC_VERSION=${VERSION}"
    "-DSQLITE_VEC_SOURCE_COMMIT=${svp_sqlite_vec_commit}"
)
vcpkg_cmake_install()
vcpkg_cmake_config_fixup(PACKAGE_NAME unofficial-sqlite-vec CONFIG_PATH share/unofficial-sqlite-vec)

file(REMOVE_RECURSE "${CURRENT_PACKAGES_DIR}/debug/include")

vcpkg_install_copyright(FILE_LIST
  "${SOURCE_PATH}/LICENSE-MIT"
  "${SOURCE_PATH}/LICENSE-APACHE"
)
