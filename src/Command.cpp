#include <cli/Command.h>
#include <cli/CommandRegistry.h>

#include "internal/Completer.h"
#include "internal/HelpFormatter.h"

#include <memory_resource>
#include <utility>

namespace lcf::cli {

Command & Command::setDescription(std::string_view description)
{
    if (*this) { m_registry_p->getCommandNode(m_index).m_description.assign(description); }
    return *this;
}

Command & Command::addAlias(std::string_view alias)
{
    if (*this) { m_registry_p->addCommandAlias(m_index, alias); }
    return *this;
}

Command Command::addCommand(std::string_view name, std::string_view description)
{
    if (not *this) { return {}; }
    return m_registry_p->makeCommand(m_registry_p->addSubcommandNode(m_index, name, description));
}

CommandOption Command::addFlag(std::string_view names, bool & target, std::string_view description)
{
    if (not *this) { return {}; }
    return m_registry_p->makeCommandOption(m_registry_p->addFlagNode(m_index, names, &target, description));
}

CommandOption Command::addFlag(std::string_view names, std::string_view description)
{
    if (not *this) { return {}; }
    return m_registry_p->makeCommandOption(m_registry_p->addFlagNode(m_index, names, nullptr, description));
}

std::pmr::memory_resource & Command::getMemoryResource() const noexcept
{
    return m_registry_p->getMemoryResource();
}

CommandOption Command::addOptionNode(const details::ValueBindingDesc & desc)
{
    if (not *this) { return {}; }
    return m_registry_p->makeCommandOption(m_registry_p->addBoundOptionNode(m_index, desc));
}

Command & Command::setVoidCallback(void_callback_t callback)
{
    if (not *this) { return *this; }
    if (not callback) {
        m_registry_p->getCommandNode(m_index).m_callback = {};
        return *this;
    }
    m_registry_p->getCommandNode(m_index).m_callback = [fn = std::move(callback)]() -> std::expected<void, std::string> {
        fn();
        return {};
    };
    return *this;
}

Command & Command::setFallibleCallback(fallible_callback_t callback)
{
    if (*this) { m_registry_p->getCommandNode(m_index).m_callback = std::move(callback); }
    return *this;
}

Command & Command::clearCallback() noexcept
{
    if (*this) { m_registry_p->getCommandNode(m_index).m_callback = {}; }
    return *this;
}

Command & Command::setRequireSubcommand(bool require) noexcept
{
    if (*this) { m_registry_p->getCommandNode(m_index).m_require_subcommand = require; }
    return *this;
}

Command & Command::setHelpFlag(std::string_view names, std::string_view description)
{
    if (*this) { m_registry_p->setCommandHelpFlag(m_index, names, description); }
    return *this;
}

Command & Command::disableHelpFlag() noexcept
{
    if (*this) { m_registry_p->disableCommandHelpFlag(m_index); }
    return *this;
}

std::string_view Command::getName() const noexcept
{
    if (not *this) { return {}; }
    return m_registry_p->getCommandNode(m_index).m_name;
}

std::string_view Command::getDescription() const noexcept
{
    if (not *this) { return {}; }
    return m_registry_p->getCommandNode(m_index).m_description;
}

std::string Command::getCommandPath() const
{
    if (not *this) { return {}; }
    return m_registry_p->buildCommandPath(m_index);
}

Command Command::getParent() const noexcept
{
    if (not *this) { return {}; }
    const std::uint32_t parent_idx = m_registry_p->getCommandNode(m_index).m_parent_index;
    if (parent_idx == details::k_invalid_node_index) { return {}; }
    return Command {m_registry_p, parent_idx};
}

bool Command::isSubcommandRequired() const noexcept
{
    return *this and m_registry_p->getCommandNode(m_index).m_require_subcommand;
}

bool Command::isMatched() const noexcept
{
    return *this and m_registry_p->getCommandNode(m_index).m_matched;
}

Command Command::findCommand(std::string_view name) const noexcept
{
    if (not *this) { return {}; }
    const std::uint32_t sub_idx = m_registry_p->findSubcommandIndex(m_index, name);
    if (sub_idx == details::k_invalid_node_index) { return {}; }
    return Command {m_registry_p, sub_idx};
}

CommandOption Command::findOption(std::string_view name) const noexcept
{
    if (not *this) { return {}; }
    const std::uint32_t opt_idx = m_registry_p->findOptionIndex(m_index, name);
    if (opt_idx == details::k_invalid_node_index) { return {}; }
    return CommandOption {m_registry_p, opt_idx};
}

std::string Command::formatHelp() const
{
    if (not *this) { return {}; }
    return details::format_command_help(*m_registry_p, m_index);
}

CompletionResult Command::complete(std::string_view line, std::size_t cursor_byte_offset) const
{
    if (not *this) { return {}; }
    return details::complete_command(*m_registry_p, m_index, line, cursor_byte_offset);
}

} // namespace lcf::cli
