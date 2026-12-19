#pragma once

#include <cli/Command.h>
#include <cli/config/macros.h>
#include <cli/declarations/structs.h>
#include <cli/details/binding.h>
#include <cli/export.h>
#include <cli/options.h>
#include <cli/utils/handle/UniqueHandle.h>

#include <cstddef>
#include <expected>
#include <memory_resource>
#include <span>
#include <string>
#include <string_view>

LCF_CLI_EXPORT
namespace lcf::cli {

// Pimpl PMR-backed command tree registry. Moving or move-assigning keeps existing Command/CommandOption/ParseResult handles valid.
// Configure command-specific attributes (including on the root command) through Command handles.
class CommandRegistry
{
public:
    LCF_CLI_API explicit CommandRegistry(const RegistryOptions & options = {});
    ~CommandRegistry() noexcept = default;
    CommandRegistry(const CommandRegistry &) = delete;
    CommandRegistry & operator=(const CommandRegistry &) = delete;
    CommandRegistry(CommandRegistry &&) noexcept = default;
    CommandRegistry & operator=(CommandRegistry &&) noexcept = default;
    explicit operator bool() const noexcept { return static_cast<bool>(m_impl_uh); }
public:
    LCF_CLI_API std::pmr::memory_resource & getMemoryResource() const noexcept;
    LCF_CLI_API Command getRoot() noexcept;
    Command addCommand(std::string_view name, std::string_view description = {}) { return this->getRoot().addCommand(name, description); }
    Command findCommand(std::string_view name) noexcept { return this->getRoot().findCommand(name); }
    LCF_CLI_API std::expected<ParseResult, ParseError> parse(std::span<const std::string_view> args);
    LCF_CLI_API std::expected<ParseResult, ParseError> parseLine(std::string_view line);
    LCF_CLI_API CompletionResult complete(std::string_view line, std::size_t cursor_byte_offset) const;
    LCF_CLI_API std::string formatHelp() const;
private:
    utils::UniqueHandle<details::RegistryImpl *> m_impl_uh {};
};

} // namespace lcf::cli
