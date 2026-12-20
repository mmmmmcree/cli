#pragma once

#include <cli/ParseResult.h>
#include <cli/declarations/structs.h>
#include <cli/details/binding.h>

#include <expected>
#include <span>
#include <string_view>

namespace lcf::cli::details {

struct RegistryImpl;

std::expected<ParseResult, ParseError> parse_args(RegistryImpl & registry, std::span<const std::string_view> args);
std::expected<ParseResult, ParseError> parse_line(RegistryImpl & registry, std::string_view line);
std::expected<ParseResult, ParseError> parse_args_const(
    const RegistryImpl & registry, std::span<const std::string_view> args, ContextRef context = {});
std::expected<ParseResult, ParseError> parse_line_const(
    const RegistryImpl & registry, std::string_view line, ContextRef context = {});

} // namespace lcf::cli::details
