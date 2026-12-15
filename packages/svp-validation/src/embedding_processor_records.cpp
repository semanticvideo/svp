#include "embedding_processor_records.hpp"

#include "json_record_fields.hpp"

#include <algorithm>
#include <array>
#include <iterator>
#include <optional>
#include <set>
#include <string>

namespace svp::validation {
namespace {

// What a processor record MUST identify (RC2 §18.1): its version and
// environment, its files and tasks, and its canonical models and bundles. The
// parameter set is an object.
constexpr std::array<std::string_view, 3> kNamedFields{"version", "runtime",
                                                       "execution_provider"};
constexpr std::array<std::string_view, 3> kListedFields{"input_refs", "output_refs", "task_ids"};
constexpr std::string_view kParametersField = "parameters";
constexpr std::string_view kModelRefsField = "model_refs";
constexpr std::string_view kModelBundleIdsField = "model_bundle_ids";

// A name of nothing but white space identifies nothing.
bool blank(const std::string& name) {
  return name.find_first_not_of(" \t\r\n") == std::string::npos;
}

// The names the record lists in `field`; nullopt when it is not a list of
// names or one of them is blank.
std::optional<std::set<std::string>> listed_names(const nlohmann::json& record,
                                                  std::string_view field) {
  const auto found = record.find(std::string{field});
  auto names = found == record.end() ? std::nullopt : json_string_set(*found);
  if (names.has_value() && std::any_of(names->begin(), names->end(), blank)) {
    return std::nullopt;
  }
  return names;
}

// The first required field the record does not identify; empty when none. A
// processor that produced no rows ran no model, so its model lists may be
// empty but not absent.
std::string_view missing_identity(const nlohmann::json& record) {
  for (const std::string_view field : kNamedFields) {
    if (blank(json_string_field(record, field).value_or(""))) return field;
  }
  for (const std::string_view field : kListedFields) {
    if (listed_names(record, field).value_or(std::set<std::string>{}).empty()) return field;
  }
  for (const std::string_view field : {kModelRefsField, kModelBundleIdsField}) {
    if (!listed_names(record, field).has_value()) return field;
  }
  const auto parameters = record.find(std::string{kParametersField});
  if (parameters == record.end() || !parameters->is_object()) return kParametersField;
  return {};
}

// The second record with the ID, which the layer's index by ID leaves out;
// nullptr when the ID is not repeated.
const JsonLineRecord* repeated_record(const SourceLayer& processors, const JsonLineRecord& first,
                                      const std::string& id) {
  const auto found = std::find_if(
      processors.records.begin(), processors.records.end(), [&](const JsonLineRecord& record) {
        return &record != &first && json_string_field(record.value, "id") == id;
      });
  return found == processors.records.end() ? nullptr : &*found;
}

}  // namespace

void add_unreadable_processor_records_finding(ValidationReport& report,
                                              const ValidationCodeRegistry& registry,
                                              EmbeddingSourceLayers& layers) {
  const auto& processors = layers.layer(kProcessorRecordsEntry, "id");
  if (processors.present && !processors.readable()) {
    add_finding(report, make_finding(registry, kCodeEmbeddingRecordInvalid,
                                     entry_report_path(kProcessorRecordsEntry),
                                     "the processor records cannot be read: " + processors.error));
  }
}

void check_embedding_processor_record(const EmbeddingCategoryCheck& check,
                                      std::string_view processor_id,
                                      std::span<const svp::package::EmbeddingInputKind> kinds) {
  const std::string id{processor_id};
  const auto& processors = check.layers.layer(kProcessorRecordsEntry, "id");
  const auto* record = processors.readable() ? processors.find(id) : nullptr;
  if (record == nullptr) {
    return;
  }
  const auto path = record_report_path(kProcessorRecordsEntry, record->line);
  EmbeddingFindingAggregator findings;
  if (const auto* repeated = repeated_record(processors, *record, id); repeated != nullptr) {
    findings.add(kCodeEmbeddingRecordInvalid,
                 record_report_path(kProcessorRecordsEntry, repeated->line),
                 "more than one processor record has the embedding processor's ID", id);
  }
  if (const std::string_view field = missing_identity(record->value); !field.empty()) {
    findings.add(kCodeEmbeddingRecordInvalid, path,
                 "the embedding processor record does not identify its " + std::string{field}, id);
  } else if (check.records.sets_readable && check.records.rows_readable) {
    std::set<std::string> models;
    std::set<std::string> bundles;
    bool sets_known = true;
    for (const auto& row : check.records.rows) {
      if (!row.kind.has_value() || std::find(kinds.begin(), kinds.end(), *row.kind) == kinds.end()) {
        continue;
      }
      const auto* set = check.records.find_set(row.set_id);
      if (set == nullptr) {
        sets_known = false;  // Record validation reports the unknown set.
        break;
      }
      models.insert(set->model_id);
      bundles.insert(set->model_bundle_id);
    }
    if (sets_known && (listed_names(record->value, kModelRefsField) != models ||
                       listed_names(record->value, kModelBundleIdsField) != bundles)) {
      findings.add(kCodeEmbeddingRecordInvalid, path,
                   "the embedding processor record's models differ from the embedding sets of the "
                   "rows it produced",
                   id);
    }
  }
  findings.flush(check.report, check.registry);
}

}  // namespace svp::validation
