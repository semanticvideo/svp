#pragma once

// The --distributed / --require-workers / --max-workers flags every command
// that builds a package offers (distributed_cli.hpp). Apart from the rest of
// distributed_cli so a test can parse them with nothing but CLI11.

#include <CLI/CLI.hpp>

#include <cstddef>
#include <cstdlib>
#include <optional>
#include <string_view>

// --max-workers N only caps a build that is already distributed
// (--distributed or --require-workers); on its own it changes nothing. It is
// a parse error when --require-workers asks for more than N. `max_workers`
// stays unset unless the flag is given.
void add_distributed_flags(CLI::App& command, bool& distributed, std::size_t& require_workers,
                           std::optional<std::size_t>& max_workers);

// The cap a build uses: --max-workers when given, else SVP_MAX_WORKERS
// (`environment`), else 0 (no cap). The variable is read only for a
// distributed build (`distributed` or `require_workers` above 0): there, one
// that is not a whole number, or is below --require-workers, is a usage
// error, printed for `command_name`, and nullopt is returned (the command
// exits 2). Any other build ignores it.
[[nodiscard]] std::optional<std::size_t> resolve_max_workers(
    bool distributed, std::size_t require_workers, std::optional<std::size_t> flag,
    std::string_view command_name, const char* environment = std::getenv("SVP_MAX_WORKERS"));
