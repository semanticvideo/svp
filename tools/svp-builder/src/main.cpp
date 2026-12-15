#include "cli/cli_main.hpp"

int main(int argc, char** argv) {
  CliContext context;
  return run_svp_builder_cli(argc, argv, context);
}
