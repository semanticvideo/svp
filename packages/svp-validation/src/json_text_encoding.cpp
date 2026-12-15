#include "json_text_encoding.hpp"

#include <string>

namespace svp::validation {

void make_text_valid_utf8(nlohmann::json& json) {
  constexpr int kCompact = -1;
  json = nlohmann::json::parse(
      json.dump(kCompact, ' ', false, nlohmann::json::error_handler_t::replace));
}

}  // namespace svp::validation
