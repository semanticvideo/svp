// The strict check of a frame record's source_identity (RC2 §12.1): a valid
// one passes, a package without any makes no claim, and each kind of damage
// is reported at its record.

#include "embedding_test_package.hpp"
#include "svp/validation/code_registry.hpp"

#include <cstddef>
#include <functional>
#include <iostream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace {

namespace fs = std::filesystem;
using namespace svp::validation::test;
using nlohmann::json;

void expect(bool condition, const std::string& what) {
  if (!condition) throw std::runtime_error(what);
}

json source_frame(std::int64_t pts, std::int64_t pts_us) {
  return {{"pts", pts}, {"timebase", "1/30000"}, {"pts_us", pts_us}, {"sampled_by", {"ocr"}}};
}

json identity(std::vector<json> frames) {
  return {{"version", "frame_source_identity_v1"},
          {"pts_us_basis", "requested_sample_time"},
          {"source_frames", std::move(frames)}};
}

// The fixture's frame and two more. The stream starts at 1000 ticks, and no
// time is a whole number of microseconds.
std::vector<json> valid_frames() {
  return {{{"id", kFrameId},
           {"pts_us", kFramePtsUs},
           {"source_identity", identity({source_frame(8501, 250'033), source_frame(9502, 283'400)})}},
          {{"id", "frame_000007"},
           {"pts_us", 500'000},
           {"source_identity", identity({source_frame(16010, 500'333)})}},
          {{"id", "frame_000008"},
           {"pts_us", 600'000},
           {"source_identity", identity({source_frame(19010, 600'333)})}}};
}

std::vector<svp::validation::ValidationFinding> findings_of(const std::vector<json>& frames) {
  const auto report =
      BuiltPackage("frame-source-identity",
                   {.rows = complete_rows(),
                    .coverage = coverage_record(),
                    .edit_staging =
                        [&frames](const fs::path& staging) {
                          write_jsonl(staging / "timeline" / "frames.jsonl", frames);
                        }})
          .validate();
  std::vector<svp::validation::ValidationFinding> found;
  for (const auto& finding : report.errors) {
    if (finding.code == svp::validation::kCodeFrameSourceIdentity) found.push_back(finding);
  }
  return found;
}

struct Damage {
  std::string name;
  std::function<void(std::vector<json>&)> edit;
  std::size_t line;
};

json& identity_of(std::vector<json>& frames, std::size_t index = 0) {
  return frames.at(index).at("source_identity");
}
json& first_source(std::vector<json>& frames) { return identity_of(frames).at("source_frames")[0]; }

std::vector<Damage> damages() {
  return {
      {"missing from one record", [](auto& frames) { frames[1].erase("source_identity"); }, 2},
      {"not an object", [](auto& frames) { identity_of(frames) = 5; }, 1},
      {"another version", [](auto& frames) { identity_of(frames)["version"] = "v0"; }, 1},
      {"another basis", [](auto& frames) { identity_of(frames)["pts_us_basis"] = "exact"; }, 1},
      {"an extra field", [](auto& frames) { identity_of(frames)["note"] = ""; }, 1},
      {"frames that are no list", [](auto& frames) { identity_of(frames)["source_frames"] = {{"a", 1}}; }, 1},
      {"an extra frame field", [](auto& frames) { first_source(frames)["shot"] = 1; }, 1},
      {"a fractional pts", [](auto& frames) { first_source(frames)["pts"] = 8501.5; }, 1},
      {"a negative time", [](auto& frames) { first_source(frames)["pts_us"] = -1; }, 1},
      {"an unreduced timebase", [](auto& frames) { first_source(frames)["timebase"] = "2/60000"; }, 1},
      {"a timebase of zero", [](auto& frames) { first_source(frames)["timebase"] = "0/1"; }, 1},
      {"a timebase beyond a stream's", [](auto& frames) { first_source(frames)["timebase"] = "9223372036854775807/2"; }, 1},
      {"no stage", [](auto& frames) { first_source(frames)["sampled_by"] = json::array(); }, 1},
      {"an unknown stage", [](auto& frames) { first_source(frames)["sampled_by"] = {"audio"}; }, 1},
      {"stages out of order", [](auto& frames) { first_source(frames)["sampled_by"] = {"ocr", "color"}; }, 1},
      {"a repeated stage", [](auto& frames) { first_source(frames)["sampled_by"] = {"ocr", "ocr"}; }, 1},
      {"frames out of order",
       [](auto& frames) {
         auto& list = identity_of(frames)["source_frames"];
         std::swap(list[0], list[1]);
       },
       1},
      {"a repeated frame",
       [](auto& frames) {
         auto& list = identity_of(frames)["source_frames"];
         list[1] = list[0];
       },
       1},
      {"a first time that is not its pts",
       [](auto& frames) { first_source(frames)["pts_us"] = 250'133; }, 1},
      {"a time that is not its pts",
       [](auto& frames) { identity_of(frames, 1)["source_frames"][0]["pts_us"] = 500'000; }, 2},
      {"a time one microsecond late",
       [](auto& frames) { first_source(frames)["pts_us"] = 250'034; }, 1},
      {"a timebase whose sign cannot be reversed",
       [](auto& frames) { first_source(frames)["timebase"] = "1/-9223372036854775808"; }, 1},
      {"another timebase in one record",
       [](auto& frames) { identity_of(frames, 1)["source_frames"][0]["timebase"] = "1/90000"; }, 2},
  };
}

}  // namespace

int main() {
  try {
    expect(findings_of(valid_frames()).empty(), "a valid source_identity passes");
    auto unknown = valid_frames();
    identity_of(unknown).at("source_frames") = json::array();
    expect(findings_of(unknown).empty(), "a frame whose time is unknown passes");
    auto without = valid_frames();
    for (auto& frame : without) frame.erase("source_identity");
    expect(findings_of(without).empty(), "a package without it makes no claim");

    auto two_streams = valid_frames();
    for (std::size_t index = 0; index < two_streams.size(); ++index) {
      two_streams[index]["source_stream_id"] = index == 0 ? "vstream_0001" : "vstream_0002";
    }
    for (const std::size_t index : {std::size_t{1}, std::size_t{2}}) {
      json& frame = identity_of(two_streams, index)["source_frames"][0];
      frame["timebase"] = "1/90000";
      frame["pts"] = frame["pts"].get<std::int64_t>() * 3;
    }
    expect(findings_of(two_streams).empty(), "every stream has its own clock");

    for (const Damage& damage : damages()) {
      auto frames = valid_frames();
      damage.edit(frames);
      const auto found = findings_of(frames);
      expect(!found.empty(), "reported: " + damage.name);
      const std::string place = "/timeline/frames.jsonl:" + std::to_string(damage.line);
      for (const auto& finding : found) {
        expect(finding.path == place,
               damage.name + " is reported at " + finding.path + ", not only at " + place);
      }
    }
  } catch (const std::exception& error) {
    std::cerr << "FAILED: " << error.what() << '\n';
    return 1;
  }
  std::cout << "All frame source identity validation tests passed.\n";
  return 0;
}
