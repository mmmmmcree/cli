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

namespace details {

template <typename Fn>
std::expected<ParseResult, ParseError> with_argv_views(
    int argc, const char * const * argv, std::pmr::memory_resource & upstream, Fn && parse_fn)
{
    if (argc <= 1 or argv == nullptr) { return parse_fn(std::span<const std::string_view> {}); }

    std::array<std::byte, 2048> stack_buffer {};
    std::pmr::monotonic_buffer_resource scratch {stack_buffer.data(), stack_buffer.size(), std::addressof(upstream)};
    std::pmr::vector<std::string_view> args {std::addressof(scratch)};
    const auto count = static_cast<std::size_t>(argc - 1);
    args.reserve(count);
    for (const char * arg : std::span<const char * const> {argv + 1, count}) {
        if (arg != nullptr) { args.emplace_back(arg); }
        else { args.emplace_back(); }
    }
    return parse_fn(args);
}

} // namespace details

// Thin C++23 bridge for process main(int argc, char ** argv) entry points; skips argv[0].
LCF_CLI_API std::expected<ParseResult, ParseError> parse_argv(CommandRegistry & registry, int argc, const char * const * argv);
LCF_CLI_API std::expected<ParseResult, ParseError> parse_argv(const CommandRegistry & registry, int argc, const char * const * argv);

// Context-taking overload always performs stateless parsing (never mutating bound targets or match state).
template <typename Ctx>
std::expected<ParseResult, ParseError> parse_argv(const CommandRegistry & registry, int argc, const char * const * argv, Ctx & context)
{
    return details::with_argv_views(argc, argv, *std::pmr::get_default_resource(), [&](std::span<const std::string_view> args) {
        return registry.parse(args, context);
    });
}

} // namespace lcf::cli::utils
