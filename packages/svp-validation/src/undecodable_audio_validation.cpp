#include "undecodable_audio_validation.hpp"

#include "json_schema_subset.hpp"
#include "record_file_reader.hpp"

#include <nlohmann/json.hpp>

#include <cstddef>
#include <cstdint>
#include <fstream>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>

namespace svp::validation {
namespace {

constexpr std::string_view kAudioAbsenceEntry = "media/audio/audio_absence.json";
constexpr std::string_view kStreamSchema = "undecodable-audio-stream.schema.json";
constexpr std::string_view kField = "undecodable_audio_streams";

nlohmann::json load_stream_schema(const std::filesystem::path& schema_root) {
  const auto path = schema_root / kStreamSchema;
  std::ifstream input(path);
  if (!input) {
    throw std::runtime_error("could not open JSON asset: " + path.string());
  }
  return nlohmann::json::parse(input);
}

// Adds findings about the list to the report.
class ListFindings {
 public:
  ListFindings(ValidationReport& report, const ValidationCodeRegistry& registry)
      : report_(report), registry_(registry) {}

  void add(const std::string& message) const {
    add_finding(report_, make_finding(registry_, kCodeMediaInvalidUndecodableAudio,
                                      "/" + std::string{kAudioAbsenceEntry},
                                      std::string{kField} + ": " + message));
  }

 private:
  ValidationReport& report_;
  const ValidationCodeRegistry& registry_;
};

// Streams the package extracted are not streams it could not decode, and the
// two lists together are every audio stream of the source.
void check_against_extracted_streams(const ListFindings& findings, const nlohmann::json& schema,
                                     const nlohmann::json& audio,
                                     const std::set<std::string>& undecodable_ids,
                                     std::size_t undecodable_count) {
  if (const auto present = audio.find("source_audio_present");
      present == audio.end() || *present != true) {
    findings.add("source_audio_present is not true.");
  }
  const auto extracted = audio.find("original_audio_stream_ids");
  if (extracted == audio.end() || !extracted->is_array() || extracted->empty()) {
    findings.add("original_audio_stream_ids names no extracted audio stream.");
    return;
  }
  // Both lists name streams by the same canonical ID.
  const nlohmann::json& id_schema = schema.at("properties").at("source_audio_stream_id");
  std::set<std::string> extracted_ids;
  for (const nlohmann::json& id : *extracted) {
    if (!validate_json_schema_subset(id, id_schema).empty()) {
      findings.add("original_audio_stream_ids has an entry that is no audio stream ID.");
    } else if (undecodable_ids.contains(id.get<std::string>())) {
      findings.add(id.get<std::string>() + " is also in original_audio_stream_ids.");
    } else if (!extracted_ids.insert(id.get<std::string>()).second) {
      findings.add(id.get<std::string>() + " is repeated in original_audio_stream_ids.");
    }
  }
  const auto count = audio.find("source_audio_stream_count");
  if (count == audio.end() || *count != extracted->size() + undecodable_count) {
    findings.add("source_audio_stream_count is not the number of extracted and undecodable "
                 "audio streams.");
  }
}

}  // namespace

void add_undecodable_audio_findings(ValidationReport& report,
                                    const ValidationCodeRegistry& registry,
                                    const std::filesystem::path& package_path,
                                    const svp::package::PackageLayout& layout,
                                    const std::filesystem::path& schema_root) {
  if (!layout.has_entry(std::string{kAudioAbsenceEntry})) {
    return;
  }
  const auto audio = read_json_from_package(package_path, std::string{kAudioAbsenceEntry});
  if (!audio.has_value() || !audio.value.is_object()) {
    return;
  }
  const auto streams = audio.value.find(std::string{kField});
  if (streams == audio.value.end()) {
    return;
  }
  const ListFindings findings(report, registry);
  if (!streams->is_array() || streams->empty()) {
    findings.add("must be a non-empty array; it is absent when every stream was decoded.");
    return;
  }

  const nlohmann::json schema = load_stream_schema(schema_root);
  std::set<std::string> ids;
  std::set<std::int64_t> indexes;
  for (std::size_t position = 0; position < streams->size(); ++position) {
    const nlohmann::json& stream = (*streams)[position];
    const std::string where = "[" + std::to_string(position) + "] ";
    const auto issues = validate_json_schema_subset(stream, schema);
    for (const auto& issue : issues) {
      findings.add(where + issue.path + ": " + issue.message);
    }
    if (!issues.empty()) {
      continue;
    }
    const bool new_id = ids.insert(stream.at("source_audio_stream_id").get<std::string>()).second;
    const bool new_index = indexes.insert(stream.at("source_stream_index").get<std::int64_t>()).second;
    if (!new_id || !new_index) {
      findings.add(where + "repeats the ID or index of an earlier stream.");
    }
  }
  check_against_extracted_streams(findings, schema, audio.value, ids, streams->size());
}

}  // namespace svp::validation
