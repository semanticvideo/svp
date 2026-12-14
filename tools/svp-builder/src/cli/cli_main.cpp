#include "cli_main.hpp"

#include "build_interrupt.hpp"
#include "svp/core/version.hpp"
#include "svp/progress/original_stderr.hpp"

#include <CLI/CLI.hpp>

#include <exception>
#include <iostream>

int run_svp_builder_cli(int argc, char** argv, CliContext& context) {
  // Capture the progress destination before any worker thread can briefly
  // redirect fd 2 (see svp/progress/original_stderr.hpp).
  svp::progress::original_stderr();

  CLI::App app{"SVP builder"};
  app.set_version_flag("--version", svp::core::tool_version_label("svp-builder"));
  app.require_subcommand(0, 1);

  register_cli(app, context);

  CLI11_PARSE(app, argc, argv);

  // Parsing starts no thread. A serving worker agent waits for its own stop
  // signals (worker_agent.hpp), so it is the process's only signal waiter.
  bool agent_owns_signals = false;
#if defined(__APPLE__)
  agent_owns_signals = context.worker_opts.serve && *context.worker_opts.serve;
#endif
  if (!agent_owns_signals) {
    svp::builder::install_build_interrupt_handling();
  }

  try {
    apply_cli_runtime_tools(context);
    return run_selected_command(context);
  } catch (const std::exception& error) {
    std::cerr << "svp-builder: " << error.what() << "\n";
    return 1;
  }
}
