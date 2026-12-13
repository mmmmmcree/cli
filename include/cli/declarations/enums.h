#pragma once

#include <cstdint>

namespace lcf::cli {

enum class CompletionKind : std::uint8_t
{
    eCommand = 0,
    eOption,
    eValue,
    ePositional,
};

enum class CommandOptionKind : std::uint8_t
{
    eFlag = 0,
    eValue,
    ePositional,
};

} // namespace lcf::cli
