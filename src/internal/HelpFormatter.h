#pragma once

#include <cli/CommandRegistry.h>

#include <cstdint>
#include <string>

namespace lcf::cli::details {

std::string format_command_help(const CommandRegistry & registry, std::uint32_t cmd_index);

} // namespace lcf::cli::details
