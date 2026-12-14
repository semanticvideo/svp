// svp-builder with deterministic embedding inference, for the tests that run
// the command line over synthetic media without model bundles. Everything
// else is svp-builder's own command line (cli_main.hpp).
//
// Built twice: svp-builder-test-host publishes every draft
// (accepting_draft_verdict.hpp) for tests of where and in which format
// outputs go; svp-builder-strict-test-host keeps the strict validator's
// verdict for tests of the publication gate.

#include "accepting_draft_verdict.hpp"
#include "cli/cli_main.hpp"
#include "fake_embedding_generator.hpp"

int main(int argc, char** argv) {
  CliContext context;
  context.build_opts.embedding_generator = svp::builder::test::generate_fake_embeddings;
  context.interlace_opts.embedding_generator = svp::builder::test::generate_fake_embeddings;
#if SVP_BUILDER_TEST_HOST_ACCEPTS_EVERY_DRAFT
  context.build_opts.draft_verdict = svp::builder::test::accept_every_draft;
  context.interlace_opts.draft_verdict = svp::builder::test::accept_every_draft;
#endif
  return run_svp_builder_cli(argc, argv, context);
}
