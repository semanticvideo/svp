#pragma once

// The svp-builder command line: parses argv into `context`, then runs the
// selected command. svp-builder's main starts it with a default context; the
// builder test host sets the context's non-option seams first.

#include "cli_context.hpp"

int run_svp_builder_cli(int argc, char** argv, CliContext& context);
