// svp-builder with deterministic embedding inference, for the tests that run
// the command line over synthetic media without model bundles. Everything
// else is svp-builder's own command line (cli_main.hpp).

#include "cli/cli_main.hpp"
#include "fake_embedding_generator.hpp"

int main(int argc, char** argv) {
  CliContext context;
  context.build_opts.embedding_generator = svp::builder::test::generate_fake_embeddings;
  context.interlace_opts.embedding_generator = svp::builder::test::generate_fake_embeddings;
  return run_svp_builder_cli(argc, argv, context);
}
