#pragma once

#include <cli/config/macros.h>

#include <cstdint>

LCF_CLI_EXPORT
namespace lcf::cli {

enum class ECompletionKind : std::uint8_t
{
    Unspecified = 0,
    Command,
    Option,
    Value,
    Positional,
};

enum class ECommandOptionKind : std::uint8_t
{
    Flag = 0,
    Value,
    Positional,
};

} // namespace lcf::cli
