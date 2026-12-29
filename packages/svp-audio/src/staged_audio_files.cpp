#include "staged_audio_files.hpp"

#include <nlohmann/json.hpp>

#include <fstream>
#include <stdexcept>

namespace svp::audio {

bool is_safe_output_ref(const std::string& output_ref) {
  if (output_ref.empty()) {
    return false;
  }

  const std::filesystem::path path(output_ref);
  if (path.is_absolute()) {
    return false;
  }

  for (const auto& component : path) {
    if (component == "..") {
      return false;
    }
  }

  return true;
}

std::filesystem::path staged_path_for_ref(const std::filesystem::path& staging_root,
                                          const std::string& output_ref) {
  return staging_root / std::filesystem::path(output_ref);
}

void write_json_file(const std::filesystem::path& path, const nlohmann::json& value) {
  std::filesystem::create_directories(path.parent_path());
  std::ofstream output(path);
  if (!output) {
    throw std::runtime_error("unable to open staged audio JSON artifact: " + path.string());
  }
  output << value.dump(2) << "\n";
}

void write_jsonl_file(const std::filesystem::path& path,
                      const std::vector<nlohmann::json>& records) {
  std::filesystem::create_directories(path.parent_path());
  std::ofstream output(path);
  if (!output) {
    throw std::runtime_error("unable to open staged audio JSONL artifact: " + path.string());
  }
  for (const nlohmann::json& record : records) {
    output << record.dump() << "\n";
  }
}

}  // namespace svp::audio
