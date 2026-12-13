#pragma once

#include <cli/Command.h>
#include <cli/declarations/structs.h>
#include <cli/details/nodes.h>
#include <cli/error.h>
#include <cli/export.h>
#include <cli/options.h>

#include <cstddef>
#include <cstdint>
#include <deque>
#include <expected>
#include <memory_resource>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace lcf::cli {

namespace details { struct RegistryAccess; }

// Direct PMR-backed command tree registry with zero Pimpl indirection.
// Configure command-specific attributes (including on the root command) through Command handles.
class CommandRegistry
{
    friend class Command;
    friend class CommandOption;
    friend struct details::RegistryAccess;
public:
    LCF_CLI_API explicit CommandRegistry(const RegistryOptions & options = {});
    ~CommandRegistry() noexcept = default;
    CommandRegistry(const CommandRegistry &) = delete;
    CommandRegistry & operator=(const CommandRegistry &) = delete;
    CommandRegistry(CommandRegistry &&) noexcept = default;
    CommandRegistry & operator=(CommandRegistry &&) = delete;
public:
    std::pmr::memory_resource & getMemoryResource() const noexcept { return *m_resource_p; }
    Command root() noexcept { return Command {this, 0u}; }
    Command addCommand(std::string_view name, std::string_view description = {}) { return this->root().addCommand(name, description); }
    Command findCommand(std::string_view name) noexcept { return this->root().findCommand(name); }
    LCF_CLI_API std::expected<ParseResult, ParseError> parse(std::span<const std::string_view> args);
    LCF_CLI_API std::expected<ParseResult, ParseError> parseLine(std::string_view line);
    LCF_CLI_API CompletionResult complete(std::string_view line, std::size_t cursor_byte_offset) const;
    LCF_CLI_API std::string formatHelp() const;
private:
    details::CommandNode & getCommandNode(std::uint32_t index) noexcept { return m_commands[index]; }
    const details::CommandNode & getCommandNode(std::uint32_t index) const noexcept { return m_commands[index]; }
    details::OptionNode & getOptionNode(std::uint32_t index) noexcept { return m_options[index]; }
    const details::OptionNode & getOptionNode(std::uint32_t index) const noexcept { return m_options[index]; }
    Command makeCommand(std::uint32_t index) noexcept { return Command {this, index}; }
    CommandOption makeCommandOption(std::uint32_t index) noexcept { return CommandOption {this, index}; }
    void markSpecDirty() noexcept { m_spec_dirty = true; }
    std::uint32_t addSubcommandNode(std::uint32_t parent_index, std::string_view name, std::string_view description);
    void addCommandAlias(std::uint32_t cmd_index, std::string_view alias);
    std::uint32_t addFlagNode(std::uint32_t cmd_index, std::string_view names, bool * target_p, std::string_view description);
    std::uint32_t addBoundOptionNode(std::uint32_t cmd_index, const details::ValueBindingDesc & desc);
    void setCommandHelpFlag(std::uint32_t cmd_index, std::string_view names, std::string_view description);
    void disableCommandHelpFlag(std::uint32_t cmd_index) noexcept;
    std::string buildCommandPath(std::uint32_t cmd_index) const;
    std::uint32_t findSubcommandIndex(std::uint32_t cmd_index, std::string_view name) const noexcept;
    std::uint32_t findOptionIndex(std::uint32_t cmd_index, std::string_view name) const noexcept;
    bool matchesHelpFlag(std::uint32_t cmd_index, std::string_view name) const noexcept;
    bool acceptsCompletionArguments(std::uint32_t cmd_index) const noexcept;
    void collectOptionNames(std::uint32_t cmd_index, std::pmr::vector<std::string_view> & out) const;
    void collectCommandNames(std::uint32_t cmd_index, std::pmr::vector<std::string_view> & out) const;
    const std::optional<ParseError> & ensureSpecValid();
    void resetAllState();
    void recordRegistrationError(std::uint32_t cmd_index, ParseError error);
    std::optional<ParseError> validateCommandRecursive(std::uint32_t cmd_index, std::pmr::memory_resource & scratch) const;
private:
    std::pmr::memory_resource * m_resource_p = nullptr;
    std::pmr::deque<details::CommandNode> m_commands;
    std::pmr::deque<details::OptionNode> m_options;
    std::optional<ParseError> m_registration_error {};
    std::optional<ParseError> m_cached_spec_error {};
    bool m_spec_dirty = true;
};

} // namespace lcf::cli
