#pragma once

#include <cli/details/binding.h>

#include <string>

namespace lcf::cli::details {

struct RegistryImpl;

std::string format_command_help(const RegistryImpl & registry, CommandIndex cmd_index);

} // namespace lcf::cli::details
