#include "embedding_source_layers.hpp"

#include <utility>

namespace svp::validation {

const JsonLineRecord* SourceLayer::find(const std::string& id) const {
  const auto found = position_by_id.find(id);
  return found == position_by_id.end() ? nullptr : &records[found->second];
}

EmbeddingSourceLayers::EmbeddingSourceLayers(std::filesystem::path package_path,
                                             const svp::package::PackageLayout& layout)
    : package_path_(std::move(package_path)), layout_(layout) {}

bool EmbeddingSourceLayers::has_entry(std::string_view entry) const {
  return layout_.has_entry(std::string{entry});
}

const SourceLayer& EmbeddingSourceLayers::layer(std::string_view entry,
                                                std::string_view id_field) {
  const std::string key = std::string{entry} + "#" + std::string{id_field};
  if (const auto found = layers_.find(key); found != layers_.end()) {
    return found->second;
  }

  SourceLayer layer;
  layer.present = has_entry(entry);
  if (layer.present) {
    auto result = read_json_lines_from_package(package_path_, std::string{entry});
    if (!result.has_value()) {
      layer.error = std::move(result.error_message);
    } else {
      layer.records = std::move(result.records);
      for (std::size_t position = 0; position < layer.records.size(); ++position) {
        const auto& value = layer.records[position].value;
        const auto id = value.is_object() ? value.find(std::string{id_field}) : value.end();
        if (value.is_object() && id != value.end() && id->is_string()) {
          layer.position_by_id.emplace(id->get<std::string>(), position);
        }
      }
    }
  }
  return layers_.emplace(key, std::move(layer)).first->second;
}

}  // namespace svp::validation
