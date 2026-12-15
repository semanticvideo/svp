// Every capability switch reaches the build of every command: from its CLI
// flag, through each adapter that hands build settings on, to the pipeline or
// interlace options the build runs with.

#include "batch/video_build_run_options.hpp"
#include "cli/capability_switch_options.hpp"
#include "cli/cli_build_options.hpp"
#include "interlace/interlace_batch_item_options.hpp"
#include "interlace/interlace_pipeline_options.hpp"

#include "svp/builder/capability_switches.hpp"

#include <CLI/CLI.hpp>

#include <functional>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

using svp::builder::CapabilitySwitches;

void require(bool condition, const std::string& message) {
  if (!condition) {
    throw std::runtime_error(message);
  }
}

std::string setting_name(bool enabled) {
  return std::string(enabled ? svp::builder::kCapabilitySwitchOn
                             : svp::builder::kCapabilitySwitchOff);
}

// The CLI arguments that set one switch against its default, and the switches
// they give.
struct SwitchCase {
  std::string flag;
  std::string setting;
  CapabilitySwitches expected;
};

// No argument (every switch at its default), then each switch changed alone.
std::vector<SwitchCase> switch_cases() {
  std::vector<SwitchCase> cases{{"", "", CapabilitySwitches{}}};
  for (const svp::builder::CapabilitySwitchField& field :
       svp::builder::capability_switch_fields()) {
    CapabilitySwitches expected;
    expected.*field.member = !(expected.*field.member);
    cases.push_back({std::string(field.flag), setting_name(expected.*field.member), expected});
  }
  return cases;
}

// Parses the case's arguments into `switches` through the CLI options.
void parse_case(const SwitchCase& switch_case, CapabilitySwitches& switches) {
  CLI::App app;
  add_capability_switch_options(app, switches);
  std::vector<std::string> arguments;  // CLI11 parses a reversed argument list
  if (!switch_case.flag.empty()) {
    arguments = {switch_case.setting, switch_case.flag};
  }
  app.parse(arguments);
}

std::string describe(const SwitchCase& switch_case) {
  return switch_case.flag.empty() ? std::string("the defaults") : switch_case.flag + " " + switch_case.setting;
}

// Runs every case through `route`, which parses into the command's CLI
// options and returns the switches the build receives.
void check_route(const std::string& route_name,
                 const std::function<CapabilitySwitches(const SwitchCase&)>& route) {
  for (const SwitchCase& switch_case : switch_cases()) {
    require(route(switch_case) == switch_case.expected,
            route_name + " carries " + describe(switch_case) + " to the build");
  }
  std::cout << route_name << ": PASS\n";
}

void test_cli_options() {
  for (const svp::builder::CapabilitySwitchField& field :
       svp::builder::capability_switch_fields()) {
    CapabilitySwitches switches;
    CLI::App app;
    add_capability_switch_options(app, switches);
    const CLI::Option* option = app.get_option(std::string(field.flag));
    require(option->get_default_str() == setting_name(switches.*field.member),
            std::string(field.flag) + " shows its default");
    bool rejected = false;
    try {
      app.parse(std::vector<std::string>{"maybe", std::string(field.flag)});
    } catch (const CLI::ValidationError&) {
      rejected = true;
    }
    require(rejected, std::string(field.flag) + " accepts only on or off");
  }
  std::cout << "CLI options: PASS\n";
}

svp::builder::batch::VideoBuildRunOptions run_of(
    const svp::builder::batch::VideoBuildParameters& parameters) {
  svp::builder::batch::VideoBuildRunOptions run;
  run.parameters = parameters;
  run.source_path = "source.mov";
  run.output_path = "out.svp";
  return run;
}

void test_build_routes() {
  check_route("build .svp", [](const SwitchCase& switch_case) {
    BuildCliOptions options;
    parse_case(switch_case, options.capability_switches);
    return build_pipeline_options(options, "source.mov",
                                  svp::builder::BuildStage::package_skeleton)
        .capability_switches;
  });
  check_route("build SVPI and embedded SVPI", [](const SwitchCase& switch_case) {
    BuildCliOptions options;
    parse_case(switch_case, options.capability_switches);
    const svp::builder::InterlaceCreateOptions create =
        build_interlace_options(options, "source.mov", "out.svpi");
    return svp::builder::interlace_pipeline_options(create, "staging", "staging/temp.svp")
        .capability_switches;
  });
  check_route("build --coordinators", [](const SwitchCase& switch_case) {
    BuildCliOptions options;
    parse_case(switch_case, options.capability_switches);
    svp::builder::batch::VideoBuildParameters parameters;
    apply_build_parameters(options, parameters);
    const auto run = run_of(parameters);
    const CapabilitySwitches svp_build =
        svp::builder::batch::video_build_pipeline_options(run).capability_switches;
    const CapabilitySwitches svpi_build =
        svp::builder::batch::video_build_interlace_options(run, "out.svpi").capability_switches;
    require(svp_build == svpi_build, "both video.build outputs receive the same switches");
    return svp_build;
  });
  check_route("build-batch", [](const SwitchCase& switch_case) {
    BuildBatchCliOptions options;
    parse_case(switch_case, options.capability_switches);
    svp::builder::batch::VideoBuildParameters parameters;
    apply_build_batch_parameters(options, parameters);
    const auto run = run_of(parameters);
    const CapabilitySwitches svp_build =
        svp::builder::batch::video_build_pipeline_options(run).capability_switches;
    const CapabilitySwitches svpi_build =
        svp::builder::batch::video_build_interlace_options(run, "out.svpi").capability_switches;
    require(svp_build == svpi_build, "both video.build outputs receive the same switches");
    return svp_build;
  });
}

void test_interlace_routes() {
  check_route("interlace create", [](const SwitchCase& switch_case) {
    InterlaceCliOptions options;
    parse_case(switch_case, options.ic_capability_switches);
    const svp::builder::InterlaceCreateOptions create =
        interlace_create_options(options, "source.mov", "");
    return svp::builder::interlace_pipeline_options(create, "staging", "staging/temp.svp")
        .capability_switches;
  });
  for (const svp::builder::BatchOutputFormat format :
       {svp::builder::BatchOutputFormat::svpi, svp::builder::BatchOutputFormat::embedded_svpi}) {
    const bool svpi = format == svp::builder::BatchOutputFormat::svpi;
    const std::string format_name = svpi ? "SVPI" : "embedded SVPI";
    check_route("interlace create-batch " + format_name, [format, svpi](const SwitchCase& switch_case) {
      InterlaceCliOptions options;
      parse_case(switch_case, options.cb_capability_switches);
      const svp::builder::BatchCreateOptions batch = interlace_create_batch_options(
          options, format, svp::builder::SidecarVisibility::visible);
      const svp::builder::InterlaceCreateOptions item =
          svpi ? svp::builder::svpi_batch_item_options(batch, "source.mov", "out.svpi", "")
               : svp::builder::embedded_batch_item_options(batch, "source.mov", "");
      return svp::builder::interlace_pipeline_options(item, "staging", "staging/temp.svp")
          .capability_switches;
    });
    check_route("interlace create-batch --coordinators " + format_name,
                [format](const SwitchCase& switch_case) {
                  InterlaceCliOptions options;
                  parse_case(switch_case, options.cb_capability_switches);
                  svp::builder::batch::VideoBuildParameters parameters;
                  apply_create_batch_parameters(options, format, parameters);
                  return svp::builder::batch::video_build_interlace_options(run_of(parameters),
                                                                            "out.svpi")
                      .capability_switches;
                });
  }
}

}  // namespace

int main() {
  try {
    test_cli_options();
    test_build_routes();
    test_interlace_routes();
  } catch (const std::exception& error) {
    std::cerr << "FAIL: " << error.what() << "\n";
    return 1;
  }
  return 0;
}
