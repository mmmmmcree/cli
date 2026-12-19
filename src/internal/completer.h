#pragma once

#include <cli/declarations/structs.h>
#include <cli/details/binding.h>

#include <cstddef>
#include <string_view>

namespace lcf::cli::details {

struct RegistryImpl;

CompletionResult complete_command(
    const RegistryImpl & registry, CommandIndex root_index, std::string_view line, std::size_t cursor_byte_offset);

} // namespace lcf::cli::details
