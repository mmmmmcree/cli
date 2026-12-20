#include <cli/CommandRegistry.h>
#include <cli/error.h>
#include <cli/utils/argv.h>

#include "internal/RegistryImpl.h"
#include "internal/completer.h"
#include "internal/help_formatter.h"
#include "internal/parser.h"

#include <array>
#include <cstddef>
#include <expected>
#include <memory>
#include <memory_resource>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace lcf::cli {

namespace {

ParseError make_moved_from_registry_error()
{
    return ParseError {
        .m_code = make_error_code(errc::invalid_spec),
        .m_message = "command registry is empty",
    };
}

} // namespace

CommandRegistry::CommandRegistry(const RegistryOptions & options)
{
    std::pmr::memory_resource & resource = options.getMemoryResource();
    std::pmr::polymorphic_allocator<details::RegistryImpl> alloc {std::addressof(resource)};
    m_impl_uh = utils::UniqueHandle<details::RegistryImpl *>::adopt(alloc.new_object<details::RegistryImpl>(options, resource));
}

std::pmr::memory_resource & CommandRegistry::getMemoryResource() const noexcept
{
    if (not m_impl_uh) { return *std::pmr::get_default_resource(); }
    return m_impl_uh->getMemoryResource();
}

Command CommandRegistry::getRoot() noexcept
{
    if (not m_impl_uh) { return {}; }
    return details::RegistryImpl::make_command(*m_impl_uh, details::k_root_command_index);
}

CommandView CommandRegistry::getRoot() const noexcept
{
    if (not m_impl_uh) { return {}; }
    return details::RegistryImpl::make_command_view(*m_impl_uh, details::k_root_command_index);
}

std::expected<void, ParseError> CommandRegistry::validate()
{
    if (not m_impl_uh) { return std::unexpected(make_moved_from_registry_error()); }
    if (const auto & err = m_impl_uh->ensureSpecValid(); err.has_value()) {
        return std::unexpected(*err);
    }
    return {};
}

std::expected<void, ParseError> CommandRegistry::validate() const
{
    if (not m_impl_uh) { return std::unexpected(make_moved_from_registry_error()); }
    std::array<std::byte, 2048> stack_buf {};
    std::pmr::monotonic_buffer_resource scratch {stack_buf.data(), stack_buf.size(), std::pmr::get_default_resource()};
    if (const auto err = m_impl_uh->validateSpecConst(scratch); err.has_value()) {
        return std::unexpected(*err);
    }
    return {};
}

std::expected<ParseResult, ParseError> CommandRegistry::parse(std::span<const std::string_view> args)
{
    if (not m_impl_uh) { return std::unexpected(make_moved_from_registry_error()); }
    return details::parse_args(*m_impl_uh, args);
}

std::expected<ParseResult, ParseError> CommandRegistry::parseLine(std::string_view line)
{
    if (not m_impl_uh) { return std::unexpected(make_moved_from_registry_error()); }
    return details::parse_line(*m_impl_uh, line);
}

std::expected<ParseResult, ParseError> CommandRegistry::parse(std::span<const std::string_view> args) const
{
    if (not m_impl_uh) { return std::unexpected(make_moved_from_registry_error()); }
    return details::parse_args_const(*m_impl_uh, args);
}

std::expected<ParseResult, ParseError> CommandRegistry::parseLine(std::string_view line) const
{
    if (not m_impl_uh) { return std::unexpected(make_moved_from_registry_error()); }
    return details::parse_line_const(*m_impl_uh, line);
}

std::expected<ParseResult, ParseError> CommandRegistry::parseWithContext(
    std::span<const std::string_view> args, details::ContextRef context) const
{
    if (not m_impl_uh) { return std::unexpected(make_moved_from_registry_error()); }
    return details::parse_args_const(*m_impl_uh, args, context);
}

std::expected<ParseResult, ParseError> CommandRegistry::parseLineWithContext(
    std::string_view line, details::ContextRef context) const
{
    if (not m_impl_uh) { return std::unexpected(make_moved_from_registry_error()); }
    return details::parse_line_const(*m_impl_uh, line, context);
}

CompletionResult CommandRegistry::complete(std::string_view line, std::size_t cursor_byte_offset) const
{
    if (not m_impl_uh) { return {}; }
    return details::complete_command(*m_impl_uh, details::k_root_command_index, line, cursor_byte_offset);
}

std::string CommandRegistry::formatHelp() const
{
    if (not m_impl_uh) { return {}; }
    return details::format_command_help(*m_impl_uh, details::k_root_command_index);
}

namespace utils {

std::expected<ParseResult, ParseError> parse_argv(CommandRegistry & registry, int argc, const char * const * argv)
{
    if (argc <= 1 or argv == nullptr) { return registry.parse(std::span<const std::string_view> {}); }

    std::array<std::byte, 2048> stack_buf {};
    std::pmr::monotonic_buffer_resource scratch {stack_buf.data(), stack_buf.size(), std::addressof(registry.getMemoryResource())};
    std::pmr::vector<std::string_view> args {std::addressof(scratch)};
    const auto count = static_cast<std::size_t>(argc - 1);
    args.reserve(count);
    for (const char * arg : std::span<const char * const> {argv + 1, count}) {
        if (arg != nullptr) { args.emplace_back(arg); }
        else { args.emplace_back(); }
    }
    return registry.parse(args);
}

std::expected<ParseResult, ParseError> parse_argv(const CommandRegistry & registry, int argc, const char * const * argv)
{
    if (argc <= 1 or argv == nullptr) { return registry.parse(std::span<const std::string_view> {}); }

    std::array<std::byte, 2048> stack_buf {};
    std::pmr::monotonic_buffer_resource scratch {stack_buf.data(), stack_buf.size(), std::pmr::get_default_resource()};
    std::pmr::vector<std::string_view> args {std::addressof(scratch)};
    const auto count = static_cast<std::size_t>(argc - 1);
    args.reserve(count);
    for (const char * arg : std::span<const char * const> {argv + 1, count}) {
        if (arg != nullptr) { args.emplace_back(arg); }
        else { args.emplace_back(); }
    }
    return registry.parse(args);
}

} // namespace utils

} // namespace lcf::cli
