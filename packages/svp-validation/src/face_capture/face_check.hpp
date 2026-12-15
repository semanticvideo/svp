#pragma once

// What every check of the face appearance layer shares (RC2 §13.5, §18.4,
// §23.7): the package's layers and where findings go.

#include "embedding_finding_aggregator.hpp"
#include "embedding_source_layers.hpp"
#include "json_record_fields.hpp"
#include "svp/package/package_layout.hpp"
#include "svp/validation/code_registry.hpp"

#include <cstddef>
#include <string>
#include <string_view>
#include <utility>

namespace svp::validation::face_capture {

inline constexpr std::string_view kEntityTracksEntry = "entities/entity_tracks.jsonl";
inline constexpr std::string_view kShotsEntry = "timeline/shots.jsonl";

struct FaceCheck {
  EmbeddingSourceLayers& layers;
  const svp::package::PackageLayout& layout;
  EmbeddingFindingAggregator& findings;

  // `cause` names no record, so equal defects become one finding; `subject`
  // names the record.
  void whole_entry(std::string_view code, std::string_view entry, std::string cause,
                   std::string subject = {}) const {
    findings.add(code, entry_report_path(entry), std::move(cause), std::move(subject));
  }
  void record(std::string_view code, std::string_view entry, std::size_t line, std::string cause,
              std::string subject) const {
    findings.add(code, record_report_path(entry, line), std::move(cause), std::move(subject));
  }
};

}  // namespace svp::validation::face_capture
