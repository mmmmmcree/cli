#pragma once

#include <cli/config/macros.h>
#include <cli/declarations/structs.h>
#include <cli/export.h>

#include <expected>
#include <string_view>
#include <vector>

LCF_CLI_EXPORT
namespace lcf::cli {

LCF_CLI_API std::expected<std::vector<TokenSpan>, ParseError> split_command_line(std::string_view line);

} // namespace lcf::cli
