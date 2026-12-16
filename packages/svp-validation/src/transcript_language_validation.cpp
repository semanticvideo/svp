#include "transcript_language_validation.hpp"

#include "json_record_fields.hpp"
#include "record_file_reader.hpp"
#include "svp/audio/transcript_language.hpp"
#include "svp/package/transcript_chunk_policy.hpp"
#include "svp/package/transcript_chunk_records.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace svp::validation {
namespace {

using svp::audio::kNoLinguisticContent;
using svp::audio::kUndeterminedLanguage;
using svp::audio::TranscriptLanguage;

constexpr std::string_view kSpeechRegionsEntry = "transcript/speech_regions.jsonl";

// What the transcript counts, and the file that holds the counted records.
struct CountedRecords {
  std::string_view count;
  std::string_view entry;
};
constexpr CountedRecords kWords{"word_count", svp::package::kTranscriptWordsPath};
constexpr CountedRecords kSpeakers{"speaker_count", "transcript/speakers.jsonl"};
constexpr std::string_view kLanguageField = "language";

// language.mode values (RC2 §11.2 rule 3).
constexpr std::array<std::string_view, 4> kLanguageModes{
    "single", "mixed", kUndeterminedLanguage.mode, kNoLinguisticContent.mode};

// The shortest and longest ISO 639 codes: alpha-2 and alpha-3 (RC2 §11.2
// rules 5 and 6). Only the form is checked: which codes are assigned changes
// every year, and a package must not turn invalid with the list.
constexpr std::size_t kShortestLanguageCode = 2;
constexpr std::size_t kLongestLanguageCode = 3;

bool is_language_code(const nlohmann::json& value) {
  if (!value.is_string()) return false;
  const auto& code = value.get_ref<const std::string&>();
  return code.size() >= kShortestLanguageCode && code.size() <= kLongestLanguageCode &&
         std::all_of(code.begin(), code.end(), [](char c) { return c >= 'a' && c <= 'z'; });
}

class LanguageCheck {
 public:
  LanguageCheck(ValidationReport& report, const ValidationCodeRegistry& registry)
      : report_(report), registry_(registry) {}

  void add(std::string_view field, const std::string& message) {
    std::string path = entry_report_path(svp::package::kTranscriptMetadataPath);
    if (!field.empty()) path += "/" + std::string{field};
    add_at(path, message);
  }

  void add_at(const std::string& path, const std::string& message) {
    add_finding(report_, make_finding(registry_, kCodeTranscriptLanguageInvalid, path, message));
  }

  // Rule 15. The stated language when the whole object is valid.
  std::optional<nlohmann::json> valid_language(const nlohmann::json& transcript) {
    if (!transcript.is_object() || !transcript.contains(std::string{kLanguageField}) ||
        !transcript.at(std::string{kLanguageField}).is_object()) {
      add(kLanguageField, "transcript.json has no language object");
      return std::nullopt;
    }
    const nlohmann::json& language = transcript.at(std::string{kLanguageField});
    bool valid = true;
    const auto expect = [&](std::string_view field, const std::string& rule, auto holds) {
      const auto found = language.find(std::string{field});
      if (found == language.end() || !holds(*found)) {
        add(std::string{kLanguageField} + "/" + std::string{field}, rule);
        valid = false;
      }
    };
    expect("primary", "language.primary must be an ISO 639 language code", is_language_code);
    expect("detected", "language.detected must be an array of ISO 639 language codes",
           [](const nlohmann::json& value) {
             return value.is_array() &&
                    std::all_of(value.begin(), value.end(), is_language_code);
           });
    expect("mode", "language.mode must be single, mixed, undetermined or none",
           [](const nlohmann::json& value) {
             return value.is_string() &&
                    std::find(kLanguageModes.begin(), kLanguageModes.end(),
                              value.get_ref<const std::string&>()) != kLanguageModes.end();
           });
    expect("confidence", "language.confidence must be a number from 0.0 to 1.0",
           [](const nlohmann::json& value) {
             return value.is_number() && value.get<double>() >= 0.0 && value.get<double>() <= 1.0;
           });
    return valid ? std::optional<nlohmann::json>{language} : std::nullopt;
  }

 private:
  ValidationReport& report_;
  const ValidationCodeRegistry& registry_;
};

// Whether a record file of the transcript has records; nullopt when the package
// does not carry it. One that cannot be read is reported, since nothing can be
// said about the language without it, and is nullopt too.
std::optional<bool> has_records(LanguageCheck& check, const std::filesystem::path& package_path,
                                const svp::package::PackageLayout& layout,
                                std::string_view entry) {
  if (!layout.has_entry(std::string{entry})) return std::nullopt;
  const auto file = read_json_lines_from_package(package_path, std::string{entry});
  if (!file.has_value()) {
    check.add_at(entry_report_path(entry),
                 "the transcript language cannot be checked: " + file.error_message);
    return std::nullopt;
  }
  return !file.records.empty();
}

std::string stated(const TranscriptLanguage& language) {
  return std::string{language.primary} + " / " + std::string{language.mode};
}

// What a transcript that says "no linguistic content" must also say (RC2
// §11.2), whatever else the package holds.
void check_no_linguistic_content(LanguageCheck& check, const nlohmann::json& transcript,
                                 const std::filesystem::path& package_path,
                                 const svp::package::PackageLayout& layout,
                                 const std::optional<std::string>& asr_status) {
  for (const CountedRecords& counted : {kWords, kSpeakers}) {
    if (json_integer_field(transcript, counted.count) != 0) {
      check.add(counted.count, "a transcript without linguistic content must have " +
                                   std::string{counted.count} + " 0");
    }
    if (has_records(check, package_path, layout, counted.entry).value_or(false)) {
      check.add_at(entry_report_path(counted.entry),
                   "a transcript without linguistic content must have no records here");
    }
  }
  if (asr_status.has_value() && asr_status != svp::package::kTranscriptCompletedAsrStatus) {
    check.add(kLanguageField, "the transcript did not complete (asr_status " + *asr_status +
                                  "), which says nothing about whether anyone spoke, so its "
                                  "language must be " +
                                  stated(kUndeterminedLanguage));
  }
}

// Whether a completed transcript has no words: what it counts, or the word
// records themselves when it states no count.
bool is_wordless(LanguageCheck& check, const nlohmann::json& transcript,
                 const std::filesystem::path& package_path,
                 const svp::package::PackageLayout& layout) {
  if (const auto count = json_integer_field(transcript, kWords.count)) return *count == 0;
  return has_records(check, package_path, layout, kWords.entry) == false;
}

// Rules 16 and 17 for a completed transcript without words.
void check_wordless_transcript(LanguageCheck& check, const TranscriptLanguage& language,
                               const std::filesystem::path& package_path,
                               const svp::package::PackageLayout& layout) {
  if (!layout.has_entry(std::string{kSpeechRegionsEntry})) {
    check.add_at(entry_report_path(kSpeechRegionsEntry),
                 "the transcript has no words, and the package does not say whether speech was "
                 "heard");
  }
  const std::optional<bool> speech_regions =
      has_records(check, package_path, layout, kSpeechRegionsEntry);
  if (!speech_regions.has_value()) {
    if (language != kUndeterminedLanguage && language != kNoLinguisticContent) {
      check.add(kLanguageField, "the transcript has no words, so its language must be " +
                                    stated(kUndeterminedLanguage) + " or " +
                                    stated(kNoLinguisticContent) + ", not " + stated(language));
    }
    return;
  }
  const TranscriptLanguage expected = svp::audio::wordless_transcript_language(*speech_regions);
  if (language != expected) {
    check.add(kLanguageField,
              std::string{"the transcript has no words and "} +
                  (*speech_regions ? "the package has speech regions"
                                   : "the package has no speech region") +
                  ", so its language must be " + stated(expected) + ", not " + stated(language));
  }
}

}  // namespace

void add_transcript_language_findings(ValidationReport& report,
                                      const ValidationCodeRegistry& registry,
                                      const std::filesystem::path& package_path,
                                      const svp::package::PackageLayout& layout) {
  const std::string entry{svp::package::kTranscriptMetadataPath};
  if (!layout.has_entry(entry)) return;

  LanguageCheck check(report, registry);
  const auto transcript = read_json_from_package(package_path, entry);
  if (!transcript.has_value()) {
    check.add("", transcript.error_message);
    return;
  }
  const auto stated_language = check.valid_language(transcript.value);
  if (!stated_language.has_value()) return;
  const TranscriptLanguage language{
      .primary = stated_language->at("primary").get_ref<const std::string&>(),
      .mode = stated_language->at("mode").get_ref<const std::string&>()};

  const auto asr_status = json_string_field(transcript.value, "asr_status");
  const bool no_linguistic_content = language.primary == kNoLinguisticContent.primary ||
                                     language.mode == kNoLinguisticContent.mode;
  if (asr_status == svp::package::kTranscriptCompletedAsrStatus &&
      is_wordless(check, transcript.value, package_path, layout)) {
    check_wordless_transcript(check, language, package_path, layout);
  } else if (no_linguistic_content && language != kNoLinguisticContent) {
    check.add(kLanguageField, "no linguistic content is " + stated(kNoLinguisticContent) +
                                  ", not " + stated(language));
  }
  if (no_linguistic_content) {
    check_no_linguistic_content(check, transcript.value, package_path, layout, asr_status);
  }
}

}  // namespace svp::validation
