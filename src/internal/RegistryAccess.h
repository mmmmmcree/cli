#pragma once

#include <cli/CommandRegistry.h>

#include <cstddef>
#include <cstdint>
#include <memory_resource>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace lcf::cli::details {

struct RegistryAccess
{
    static CommandNode & getCommand(CommandRegistry & r, std::uint32_t i) noexcept { return r.getCommandNode(i); }
    static const CommandNode & getCommand(const CommandRegistry & r, std::uint32_t i) noexcept { return r.getCommandNode(i); }
    static OptionNode & getOption(CommandRegistry & r, std::uint32_t i) noexcept { return r.getOptionNode(i); }
    static const OptionNode & getOption(const CommandRegistry & r, std::uint32_t i) noexcept { return r.getOptionNode(i); }
    static Command makeCommand(CommandRegistry & r, std::uint32_t i) noexcept { return r.makeCommand(i); }
    static std::string buildCommandPath(const CommandRegistry & r, std::uint32_t i) { return r.buildCommandPath(i); }
    static std::uint32_t findSubcommand(const CommandRegistry & r, std::uint32_t i, std::string_view name) noexcept { return r.findSubcommandIndex(i, name); }
    static std::uint32_t findOption(const CommandRegistry & r, std::uint32_t i, std::string_view name) noexcept { return r.findOptionIndex(i, name); }
    static bool matchesHelpFlag(const CommandRegistry & r, std::uint32_t i, std::string_view name) noexcept { return r.matchesHelpFlag(i, name); }
    static bool acceptsCompletionArguments(const CommandRegistry & r, std::uint32_t i) noexcept { return r.acceptsCompletionArguments(i); }
    static void collectOptionNames(const CommandRegistry & r, std::uint32_t i, std::pmr::vector<std::string_view> & out) { r.collectOptionNames(i, out); }
    static void collectCommandNames(const CommandRegistry & r, std::uint32_t i, std::pmr::vector<std::string_view> & out) { r.collectCommandNames(i, out); }
    static const std::optional<ParseError> & ensureSpecValid(CommandRegistry & r) { return r.ensureSpecValid(); }
    static void resetAllState(CommandRegistry & r) { r.resetAllState(); }
};

} // namespace lcf::cli::details
