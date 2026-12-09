#pragma once

// Whether an embedded SVPI build stops before its embedding.
//
// Ctrl-C or SIGTERM cancels a build (build_interrupt.hpp). One that lands
// while the SVPI is being built, even during its last task, or after it was
// built, stops the build before the embedding starts: the build's journal is
// kept, marked interrupted, for --resume, and the build ends cancelled with
// exit status 128 + signal, as every build format does.

#include "embed_step_journal.hpp"

#include "svp/builder/embedded_svpi_transport.hpp"
#include "svp/exec/cancellation_token.hpp"

namespace svp::builder::detail {

// When `cancellation` was requested: keeps `journal` as interrupted, makes
// `result` a cancelled build and returns true. Otherwise changes nothing and
// returns false.
[[nodiscard]] bool stop_before_embedding(const svp::exec::CancellationToken& cancellation,
                                         EmbedStepJournal& journal,
                                         EmbeddedTransportBuildResult& result);

}  // namespace svp::builder::detail
