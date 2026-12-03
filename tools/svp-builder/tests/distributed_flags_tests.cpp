// --max-workers and SVP_MAX_WORKERS: the flag only caps (it never makes a
// build distributed), parses strictly, and is refused below
// --require-workers whichever flag comes first; the environment variable is
// read only by a distributed build, where a malformed value or one below
// --require-workers is a usage error, and is ignored by any other build and
// by parsing.

#include "cli/distributed_flags.hpp"

#include <CLI/CLI.hpp>

#include <cstddef>
#include <cstdlib>
#include <iostream>
#include <optional>
#include <string>
#include <vector>

namespace {

void require(bool condition, const std::string& message) {
  if (!condition) {
    std::cerr << "Test failed: " << message << "\n";
    std::exit(1);
  }
}

struct Parsed {
  bool distributed = false;
  std::size_t require_workers = 0;
  std::optional<std::size_t> max_workers;
};

// Parses `svp-builder build <arguments>` with only the distributed flags.
// Throws what CLI11 throws.
Parsed parse(std::vector<std::string> arguments) {
  Parsed parsed;
  CLI::App app{"test"};
  CLI::App* build = app.add_subcommand("build");
  add_distributed_flags(*build, parsed.distributed, parsed.require_workers, parsed.max_workers);
  arguments.insert(arguments.begin(), {"svp-builder", "build"});
  std::vector<const char*> argv;
  for (const std::string& argument : arguments) {
    argv.push_back(argument.c_str());
  }
  app.parse(static_cast<int>(argv.size()), argv.data());
  return parsed;
}

bool refused(std::vector<std::string> arguments) {
  try {
    (void)parse(std::move(arguments));
  } catch (const CLI::ParseError&) {
    return true;
  }
  return false;
}

void test_a_cap_alone_leaves_the_build_local() {
  const Parsed parsed = parse({"--max-workers", "2"});
  // Fails if the --max-workers callback sets `distributed`.
  require(parsed.max_workers == 2 && !parsed.distributed && parsed.require_workers == 0,
          "--max-workers alone is stored and does not make the build distributed");
  const Parsed distributed = parse({"--distributed", "--max-workers", "3"});
  require(distributed.distributed && distributed.max_workers == 3, "--distributed --max-workers 3");
}

void test_the_flag_parses_strictly() {
  require(refused({"--max-workers", "abc"}) && refused({"--max-workers", "2.5"}),
          "a --max-workers that is not a whole number is refused");
}

void test_require_workers_above_the_cap_is_refused_in_either_order() {
  // Guards the worker_cap_problem check in the --max-workers callback.
  require(refused({"--require-workers", "3", "--max-workers", "2"}),
          "--require-workers 3 --max-workers 2 is refused");
  require(refused({"--max-workers", "2", "--require-workers", "3"}),
          "--max-workers 2 --require-workers 3 is refused");
  require(!refused({"--require-workers", "2", "--max-workers", "2"}), "equal is accepted");
}

void test_parsing_never_reads_the_environment() {
  require(::setenv("SVP_MAX_WORKERS", "abc", 1) == 0, "setenv");
  const bool parse_refused = refused({"--distributed"});
  const Parsed parsed = parse({});
  ::unsetenv("SVP_MAX_WORKERS");
  // Fails if --max-workers takes ->envname("SVP_MAX_WORKERS") again.
  require(!parse_refused && !parsed.max_workers,
          "a malformed SVP_MAX_WORKERS breaks no parse and sets no cap");
}

void test_the_environment_counts_only_for_a_distributed_build() {
  // Not distributed: ignored, whatever it holds.
  require(resolve_max_workers(false, 0, std::nullopt, "test", "abc") == 0,
          "a local build ignores a malformed SVP_MAX_WORKERS");
  require(resolve_max_workers(false, 0, std::nullopt, "test", "3") == 0,
          "a local build ignores SVP_MAX_WORKERS");
  // Distributed (by flag or by --require-workers): read, strictly.
  require(resolve_max_workers(true, 0, std::nullopt, "test", "3") == 3,
          "a distributed build takes SVP_MAX_WORKERS");
  require(resolve_max_workers(false, 1, std::nullopt, "test", "3") == 3,
          "--require-workers makes a build distributed for SVP_MAX_WORKERS too");
  for (const char* bad : {"abc", "-1", "2.5"}) {
    require(!resolve_max_workers(true, 0, std::nullopt, "test", bad),
            std::string("SVP_MAX_WORKERS=") + bad + " is a usage error for a distributed build");
  }
  require(!resolve_max_workers(true, 3, std::nullopt, "test", "2"),
          "SVP_MAX_WORKERS below --require-workers is a usage error");
  require(resolve_max_workers(true, 2, std::nullopt, "test", "2") == 2, "equal is accepted");
  require(resolve_max_workers(true, 0, std::nullopt, "test", nullptr) == 0 &&
              resolve_max_workers(true, 0, std::nullopt, "test", "") == 0,
          "unset or empty is no cap");
  require(resolve_max_workers(true, 0, 2, "test", "abc") == 2,
          "--max-workers wins over SVP_MAX_WORKERS, which is then not read");
}

}  // namespace

int main() {
  ::unsetenv("SVP_MAX_WORKERS");
  test_a_cap_alone_leaves_the_build_local();
  test_the_flag_parses_strictly();
  test_require_workers_above_the_cap_is_refused_in_either_order();
  test_parsing_never_reads_the_environment();
  test_the_environment_counts_only_for_a_distributed_build();
  std::cout << "distributed flags tests passed\n";
  return 0;
}
