#include "capability_switch_options.hpp"

#include <string>

void add_capability_switch_options(CLI::App& command, svp::builder::CapabilitySwitches& switches) {
  for (const svp::builder::CapabilitySwitchField& field :
       svp::builder::capability_switch_fields()) {
    const bool enabled = switches.*field.member;
    command
        .add_option(std::string(field.flag), switches.*field.member, std::string(field.help))
        ->check(CLI::IsMember({std::string(svp::builder::kCapabilitySwitchOn),
                               std::string(svp::builder::kCapabilitySwitchOff)}))
        ->default_str(std::string(enabled ? svp::builder::kCapabilitySwitchOn
                                          : svp::builder::kCapabilitySwitchOff));
  }
}
