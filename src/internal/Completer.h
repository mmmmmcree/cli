#pragma once

#include <cli/CommandRegistry.h>

#include <cstddef>
#include <cstdint>
#include <string_view>

namespace lcf::cli::details {

CompletionResult complete_command(
    const CommandRegistry & registry, std::uint32_t root_index, std::string_view line, std::size_t cursor_byte_offset);

} // namespace lcf::cli::details
