#pragma once

// The draft verdict (svp::builder::DraftPublicationVerdict) for builds over synthetic
// media, whose package drafts can never be strictly valid: every draft is
// published, so a test can check where and in which format a build writes.
// The strict validator still runs on the draft and its report is stored.

namespace svp::builder::test {

// The verdict a strictly valid draft gets: the validator's "valid" exit code.
inline constexpr int kDraftPublishedVerdict = 0;

inline int accept_every_draft(int /*strict_validator_exit_code*/) {
  return kDraftPublishedVerdict;
}

}  // namespace svp::builder::test
