#pragma once

#include <cli/Command.h>
#include <cli/declarations/structs.h>

#include <expected>
#include <span>
#include <string_view>

namespace lcf::cli::details {

struct RegistryImpl;

std::expected<ParseResult, ParseError> parse_args(RegistryImpl & registry, std::span<const std::string_view> args);
std::expected<ParseResult, ParseError> parse_line(RegistryImpl & registry, std::string_view line);

} // namespace lcf::cli::details
