// A runtime made of svp-builder alone (builder_only, runtime_source.hpp)
// carries the shared libraries the program loaded that macOS does not
// provide, under kRuntimeLibraryDir, so svp-builder starts on a worker that
// has none of them. This test program links ONNX Runtime the way svp-builder
// does (through svp::models), and is not in a bin/ directory, so its own
// runtime is builder_only.

#include "svp/exec/worker/runtime_source.hpp"
#include "svp/exec/worker/worker_layout.hpp"
#include "worker_test_support.hpp"

#include <dlfcn.h>
#include <mach-o/dyld.h>

#include <algorithm>
#include <cstdint>

namespace {

using namespace svp::exec::worker;
using namespace svp::exec::worker::test;
namespace fs = std::filesystem;

fs::path this_program() {
  std::uint32_t size = 0;
  (void)_NSGetExecutablePath(nullptr, &size);
  std::string path(size, '\0');
  expect(_NSGetExecutablePath(path.data(), &size) == 0, "the program's path is known");
  return fs::canonical(path.c_str());
}

// The file the dynamic loader took ONNX Runtime from, found through one of
// its exported symbols rather than the way the runtime lists libraries.
fs::path loaded_onnxruntime() {
  void* const symbol = ::dlsym(RTLD_DEFAULT, "OrtGetApiBase");
  expect(symbol != nullptr, "this program has ONNX Runtime loaded");
  Dl_info info{};
  expect(::dladdr(symbol, &info) != 0 && info.dli_fname != nullptr,
         "dladdr names ONNX Runtime's file");
  return fs::canonical(info.dli_fname);
}

std::string library_path_in_runtime(const fs::path& library) {
  return std::string(kRuntimeLibraryDir) + "/" + library.filename().string();
}

void test_builder_only_runtime_carries_onnxruntime() {
  const CoordinatorRuntime runtime = locate_coordinator_runtime(this_program());
  expect(runtime.kind == RuntimeKind::builder_only,
         "a program outside a bin/ directory has a builder_only runtime");

  const fs::path library = loaded_onnxruntime();
  const std::string expected = library_path_in_runtime(library);
  const auto& files = runtime.manifest.files;
  const auto found = std::find_if(files.begin(), files.end(),
                                  [&](const auto& file) { return file.path == expected; });
  expect(found != files.end(), "the runtime carries " + expected);
  expect_equal(svp::exec::blake3_hex(found->blake3), svp::models::blake3_hex_for_file(library),
               "the carried library is the loaded one");
  expect(found->size_bytes == static_cast<std::uint64_t>(fs::file_size(library)),
         "the carried library's size");
  expect(std::any_of(files.begin(), files.end(),
                     [](const auto& file) { return file.path == kSessionProgram; }),
         "the runtime still carries the program");

  for (const RuntimeFileSource& file : runtime.files) {
    const std::string source = file.blob.file.string();
    expect(!source.starts_with("/usr/lib/") && !source.starts_with("/System/"),
           "no macOS library travels with the runtime: " + source);
  }
}

void test_staged_runtime_holds_the_library_where_the_rpath_looks() {
  const TemporaryDirectory scratch("svp-exec-worker-runtime-source");
  const CoordinatorRuntime runtime = locate_coordinator_runtime(this_program());
  const fs::path staged = scratch.path / "runtime";
  stage_runtime_directory(runtime, staged);

  const fs::path library = loaded_onnxruntime();
  const fs::path copy = staged / library_path_in_runtime(library);
  expect(fs::is_regular_file(copy), "the staged runtime has " + copy.string());
  expect_equal(svp::models::blake3_hex_for_file(copy), svp::models::blake3_hex_for_file(library),
               "the staged library is byte-identical");
}

// A library opened after launch, as sherpa-onnx is during diarization, does
// not change the runtime: a copy of ONNX Runtime from another folder stands
// in for it.
void test_library_opened_later_leaves_the_runtime_unchanged() {
  const CoordinatorRuntime before = locate_coordinator_runtime(this_program());
  const TemporaryDirectory scratch("svp-exec-worker-runtime-source-dlopen");
  const fs::path copy = scratch.path / ("opened-later-" + loaded_onnxruntime().filename().string());
  fs::copy_file(loaded_onnxruntime(), copy);
  void* const handle = ::dlopen(copy.c_str(), RTLD_NOW | RTLD_LOCAL);
  expect(handle != nullptr, "the copy opens with dlopen");

  const CoordinatorRuntime after = locate_coordinator_runtime(this_program());
  expect_equal(svp::exec::blake3_hex(after.runtime_id), svp::exec::blake3_hex(before.runtime_id),
               "the runtime id");
  for (const RuntimeFileSource& file : after.files) {
    expect(file.blob.file != fs::canonical(copy),
           "the runtime does not carry " + copy.string());
  }
  ::dlclose(handle);
}

}  // namespace

int main() {
  return run_tests(
      "svp-exec-worker-runtime-source-tests",
      {
          {"builder_only runtime carries ONNX Runtime",
           test_builder_only_runtime_carries_onnxruntime},
          {"staged runtime holds the library where the rpath looks",
           test_staged_runtime_holds_the_library_where_the_rpath_looks},
          {"a library opened later leaves the runtime unchanged",
           test_library_opened_later_leaves_the_runtime_unchanged},
      });
}
