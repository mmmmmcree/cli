#include <cli/Command.h>

#include "internal/RegistryImpl.h"
#include "internal/completer.h"
#include "internal/help_formatter.h"

#include <cstddef>
#include <memory_resource>
#include <optional>
#include <utility>

namespace lcf::cli {

std::string_view CommandView::getName() const noexcept
{
    if (not *this) { return {}; }
    return m_registry_bh->getCommandNode(m_index).m_name;
}

std::string_view CommandView::getDescription() const noexcept
{
    if (not *this) { return {}; }
    return m_registry_bh->getCommandNode(m_index).m_description;
}

std::string CommandView::buildCommandPath() const
{
    if (not *this) { return {}; }
    return m_registry_bh->buildCommandPath(m_index);
}

CommandView CommandView::getParent() const noexcept
{
    if (not *this) { return {}; }
    const std::optional<details::CommandIndex> parent_idx = m_registry_bh->getCommandNode(m_index).m_parent_index;
    if (not parent_idx.has_value()) { return {}; }
    return details::RegistryImpl::make_command_view(*m_registry_bh, *parent_idx);
}

bool CommandView::isSubcommandRequired() const noexcept
{ return *this and m_registry_bh->getCommandNode(m_index).m_require_subcommand; }

CommandView CommandView::findCommand(std::string_view name) const noexcept
{
    if (not *this) { return {}; }
    const std::optional<details::CommandIndex> sub_idx = m_registry_bh->findSubcommandIndex(m_index, name);
    if (not sub_idx.has_value()) { return {}; }
    return details::RegistryImpl::make_command_view(*m_registry_bh, *sub_idx);
}

OptionView CommandView::findOption(std::string_view name) const noexcept
{
    if (not *this) { return {}; }
    const std::optional<details::OptionIndex> opt_idx = m_registry_bh->findOptionIndex(m_index, name);
    if (not opt_idx.has_value()) { return {}; }
    return details::RegistryImpl::make_option_view(*m_registry_bh, *opt_idx);
}

OptionView CommandView::findPositional(std::string_view name) const noexcept
{
    if (not *this) { return {}; }
    const std::optional<details::OptionIndex> pos_idx = m_registry_bh->findPositionalIndex(m_index, name);
    if (not pos_idx.has_value()) { return {}; }
    return details::RegistryImpl::make_option_view(*m_registry_bh, *pos_idx);
}

std::string CommandView::formatHelp() const
{
    if (not *this) { return {}; }
    return details::format_command_help(*m_registry_bh, m_index);
}

CompletionResult CommandView::complete(std::string_view line, std::size_t cursor_byte_offset) const
{
    if (not *this) { return {}; }
    return details::complete_command(*m_registry_bh, m_index, line, cursor_byte_offset);
}

Command & Command::setDescription(std::string_view description)
{
    if (*this) { m_registry_bh->getCommandNode(m_index).m_description.assign(description); }
    return *this;
}

Command & Command::addAlias(std::string_view alias)
{
    if (*this) { m_registry_bh->addCommandAlias(m_index, alias); }
    return *this;
}

Command Command::addCommand(std::string_view name, std::string_view description)
{
    if (not *this) { return {}; }
    return Command {m_registry_bh, m_registry_bh->addSubcommandNode(m_index, name, description)};
}

CommandOption Command::addFlag(std::string_view names, bool & target, std::string_view description)
{
    if (not *this) { return {}; }
    return CommandOption {m_registry_bh, m_registry_bh->addFlagNode(m_index, names, &target, description)};
}

CommandOption Command::addFlag(std::string_view names, std::string_view description)
{
    if (not *this) { return {}; }
    return CommandOption {m_registry_bh, m_registry_bh->addFlagNode(m_index, names, nullptr, description)};
}

std::pmr::memory_resource & Command::getMemoryResource() const noexcept
{ return m_registry_bh->getMemoryResource(); }

CommandOption Command::addOptionNode(details::ValueBindingDesc && desc)
{
    if (not *this) { return {}; }
    return CommandOption {m_registry_bh, m_registry_bh->addBoundOptionNode(m_index, std::move(desc))};
}

Command & Command::setParseCallback(parse_callback_t callback)
{
    if (*this) { m_registry_bh->getCommandNode(m_index).m_callback = std::move(callback); }
    return *this;
}

Command & Command::clearCallback() noexcept
{
    if (*this) { m_registry_bh->getCommandNode(m_index).m_callback = {}; }
    return *this;
}

Command & Command::setRequireSubcommand(bool require) noexcept
{
    if (*this) { m_registry_bh->getCommandNode(m_index).m_require_subcommand = require; }
    return *this;
}

Command & Command::setHelpFlag(std::string_view names, std::string_view description)
{
    if (*this) { m_registry_bh->setCommandHelpFlag(m_index, names, description); }
    return *this;
}

Command & Command::disableHelpFlag() noexcept
{
    if (*this) { m_registry_bh->disableCommandHelpFlag(m_index); }
    return *this;
}

std::string_view Command::getName() const noexcept
{
    if (not *this) { return {}; }
    return m_registry_bh->getCommandNode(m_index).m_name;
}

std::string_view Command::getDescription() const noexcept
{
    if (not *this) { return {}; }
    return m_registry_bh->getCommandNode(m_index).m_description;
}

std::string Command::buildCommandPath() const
{
    if (not *this) { return {}; }
    return m_registry_bh->buildCommandPath(m_index);
}

Command Command::getParent() noexcept
{
    if (not *this) { return {}; }
    const std::optional<details::CommandIndex> parent_idx = m_registry_bh->getCommandNode(m_index).m_parent_index;
    if (not parent_idx.has_value()) { return {}; }
    return Command {m_registry_bh, *parent_idx};
}

bool Command::isSubcommandRequired() const noexcept
{ return *this and m_registry_bh->getCommandNode(m_index).m_require_subcommand; }

bool Command::isMatched() const noexcept
{ return *this and m_registry_bh->getCommandNode(m_index).m_matched; }

Command Command::findCommand(std::string_view name) noexcept
{
    if (not *this) { return {}; }
    const std::optional<details::CommandIndex> sub_idx = m_registry_bh->findSubcommandIndex(m_index, name);
    if (not sub_idx.has_value()) { return {}; }
    return Command {m_registry_bh, *sub_idx};
}

CommandOption Command::findOption(std::string_view name) noexcept
{
    if (not *this) { return {}; }
    const std::optional<details::OptionIndex> opt_idx = m_registry_bh->findOptionIndex(m_index, name);
    if (not opt_idx.has_value()) { return {}; }
    return CommandOption {m_registry_bh, *opt_idx};
}

CommandOption Command::findPositional(std::string_view name) noexcept
{
    if (not *this) { return {}; }
    const std::optional<details::OptionIndex> pos_idx = m_registry_bh->findPositionalIndex(m_index, name);
    if (not pos_idx.has_value()) { return {}; }
    return CommandOption {m_registry_bh, *pos_idx};
}

std::string Command::formatHelp() const
{ return CommandView {*this}.formatHelp(); }

CompletionResult Command::complete(std::string_view line, std::size_t cursor_byte_offset) const
{ return CommandView {*this}.complete(line, cursor_byte_offset); }

} // namespace lcf::cli
