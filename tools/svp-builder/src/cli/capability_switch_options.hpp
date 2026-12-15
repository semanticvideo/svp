#pragma once

// The CLI options of the embedding capability switches
// (svp/builder/capability_switches.hpp): one on|off option per switch, bound
// to `switches` and showing its current value as the default in --help.

#include "svp/builder/capability_switches.hpp"

#include <CLI/CLI.hpp>

void add_capability_switch_options(CLI::App& command, svp::builder::CapabilitySwitches& switches);
