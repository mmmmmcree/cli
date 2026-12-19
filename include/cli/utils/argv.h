#pragma once

#include <cli/CommandRegistry.h>
#include <cli/config/macros.h>
#include <cli/export.h>

#include <expected>

LCF_CLI_EXPORT
namespace lcf::cli::utils {

// Thin C++23 bridge for process main(int argc, char ** argv) entry points; skips argv[0].
LCF_CLI_API std::expected<ParseResult, ParseError> parse_argv(CommandRegistry & registry, int argc, const char * const * argv);

} // namespace lcf::cli::utils
