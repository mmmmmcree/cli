#pragma once

#include <cli/config/macros.h>

#include <cstdint>

LCF_CLI_EXPORT
namespace lcf::cli {

enum class CompletionKind : std::uint8_t
{
    eUnspecified = 0,
    eCommand,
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
