# Installs Microsoft's official prebuilt ONNX Runtime (NuGet package
# Microsoft.ML.OnnxRuntime) instead of building it from source, whose GitHub
# repository returns 404. The library is installed byte for byte as Microsoft
# signed it: the runtime bundle ships the same file (package.env), and the
# install checks that they match (cmake/SvpInstall.cmake).
vcpkg_check_linkage(ONLY_DYNAMIC_LIBRARY)
set(VCPKG_BUILD_TYPE release)
# vcpkg rewrites rpaths and install names of the libraries it installs, which
# would change the file and break Microsoft's code signature. Its install
# name is already @rpath/libonnxruntime.1.dylib (SONAME libonnxruntime.so.1).
set(VCPKG_FIXUP_MACHO_RPATH OFF)
set(VCPKG_FIXUP_ELF_RPATH OFF)

file(STRINGS "${CMAKE_CURRENT_LIST_DIR}/package.env" svp_ort_pins REGEX "^ONNXRUNTIME_[A-Z0-9_]+=")
foreach(pin IN LISTS svp_ort_pins)
  string(REGEX MATCH "^([A-Z0-9_]+)=(.*)$" _ "${pin}")
  set("${CMAKE_MATCH_1}" "${CMAKE_MATCH_2}")
endforeach()
if(NOT VERSION STREQUAL ONNXRUNTIME_VERSION)
  message(FATAL_ERROR "vcpkg.json version ${VERSION} differs from package.env ${ONNXRUNTIME_VERSION}")
endif()

if(VCPKG_TARGET_IS_OSX AND VCPKG_TARGET_ARCHITECTURE STREQUAL "arm64")
  set(svp_ort_runtime "osx-arm64")
  set(svp_ort_package_library "libonnxruntime.dylib")
  set(SVP_ORT_LIBRARY "libonnxruntime.1.dylib")
  set(SVP_ORT_SONAME "@rpath/libonnxruntime.1.dylib")
elseif(VCPKG_TARGET_IS_LINUX AND VCPKG_TARGET_ARCHITECTURE STREQUAL "x64")
  set(svp_ort_runtime "linux-x64")
  set(svp_ort_package_library "libonnxruntime.so")
  set(SVP_ORT_LIBRARY "libonnxruntime.so.1")
  set(SVP_ORT_SONAME "libonnxruntime.so.1")
else()
  message(FATAL_ERROR "The NuGet ONNX Runtime port supports osx-arm64 and linux-x64 only")
endif()

vcpkg_download_distfile(svp_ort_archive
  URLS "${ONNXRUNTIME_NUGET_URL}"
  FILENAME "microsoft.ml.onnxruntime.${VERSION}.zip"
  SHA512 "${ONNXRUNTIME_NUGET_SHA512}"
)
vcpkg_extract_source_archive(svp_ort_package
  ARCHIVE "${svp_ort_archive}"
  NO_REMOVE_ONE_LEVEL
)

file(INSTALL "${svp_ort_package}/runtimes/${svp_ort_runtime}/native/${svp_ort_package_library}"
  DESTINATION "${CURRENT_PACKAGES_DIR}/lib"
  RENAME "${SVP_ORT_LIBRARY}"
)
file(INSTALL "${svp_ort_package}/build/native/include/"
  DESTINATION "${CURRENT_PACKAGES_DIR}/include/onnxruntime"
)
configure_file("${CMAKE_CURRENT_LIST_DIR}/onnxruntimeConfig.cmake.in"
  "${CURRENT_PACKAGES_DIR}/share/${PORT}/onnxruntimeConfig.cmake"
  @ONLY
)
vcpkg_install_copyright(FILE_LIST
  "${svp_ort_package}/LICENSE"
  "${svp_ort_package}/ThirdPartyNotices.txt"
)
