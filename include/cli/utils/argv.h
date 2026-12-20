#pragma once

#include <cli/CommandRegistry.h>
#include <cli/config/macros.h>
#include <cli/export.h>

#include <array>
#include <cstddef>
#include <expected>
#include <memory>
#include <memory_resource>
#include <span>
#include <string_view>
#include <vector>

LCF_CLI_EXPORT
namespace lcf::cli::utils {

// Thin C++23 bridge for process main(int argc, char ** argv) entry points; skips argv[0].
LCF_CLI_API std::expected<ParseResult, ParseError> parse_argv(CommandRegistry & registry, int argc, const char * const * argv);
LCF_CLI_API std::expected<ParseResult, ParseError> parse_argv(const CommandRegistry & registry, int argc, const char * const * argv);

// Context-taking overload always performs stateless parsing (never mutating bound targets or match state).
template <typename Ctx>
std::expected<ParseResult, ParseError> parse_argv(const CommandRegistry & registry, int argc, const char * const * argv, Ctx & context)
{
    if (argc <= 1 or argv == nullptr) { return registry.parse(std::span<const std::string_view> {}, context); }

    std::array<std::byte, 2048> stack_buf {};
    std::pmr::monotonic_buffer_resource scratch {stack_buf.data(), stack_buf.size(), std::pmr::get_default_resource()};
    std::pmr::vector<std::string_view> args {std::addressof(scratch)};
    const auto count = static_cast<std::size_t>(argc - 1);
    args.reserve(count);
    for (const char * arg : std::span<const char * const> {argv + 1, count}) {
        if (arg != nullptr) { args.emplace_back(arg); }
        else { args.emplace_back(); }
    }
    return registry.parse(args, context);
}

} // namespace lcf::cli::utils
