#include <cli/ParseResult.h>

#include "internal/RegistryImpl.h"

#include <algorithm>
#include <memory>
#include <optional>

namespace lcf::cli {

std::string ParseResult::getMatchedCommandPath() const
{ return m_matched_command.buildCommandPath(); }

bool ParseResult::isMatched(CommandView command) const noexcept
{
    if (not command or not m_matched_command) { return false; }
    if (command.m_registry_bh != m_matched_command.m_registry_bh) { return false; }
    return std::ranges::contains(m_matched_chain, command.m_index);
}

bool ParseResult::isMatched(OptionView option) const noexcept
{
    const details::ParsedOptionEntry * entry_p = this->findEntry(option);
    return entry_p != nullptr and entry_p->m_count > 0u;
}

bool ParseResult::isMatched(std::string_view name) const noexcept
{ return this->isMatched(this->resolveOptionByName(name)); }

std::size_t ParseResult::getMatchCount(OptionView option) const noexcept
{
    const details::ParsedOptionEntry * entry_p = this->findEntry(option);
    if (entry_p == nullptr) { return 0u; }
    return entry_p->m_count;
}

std::size_t ParseResult::getMatchCount(std::string_view name) const noexcept
{ return this->getMatchCount(this->resolveOptionByName(name)); }

std::optional<std::string_view> ParseResult::getRawValue(OptionView option) const noexcept
{
    const details::ParsedOptionEntry * entry_p = this->findEntry(option);
    if (entry_p == nullptr or entry_p->m_raw_values.empty()) { return std::nullopt; }
    return std::string_view {entry_p->m_raw_values.back()};
}

std::optional<std::string_view> ParseResult::getRawValue(std::string_view name) const noexcept
{ return this->getRawValue(this->resolveOptionByName(name)); }

std::span<const std::string> ParseResult::getRawValues(OptionView option) const noexcept
{
    const details::ParsedOptionEntry * entry_p = this->findEntry(option);
    if (entry_p == nullptr) { return {}; }
    return std::span<const std::string> {entry_p->m_raw_values};
}

std::span<const std::string> ParseResult::getRawValues(std::string_view name) const noexcept
{ return this->getRawValues(this->resolveOptionByName(name)); }

bool ParseResult::isSameRegistry(OptionView option) const noexcept
{
    return static_cast<bool>(option)
        and static_cast<bool>(m_matched_command)
        and option.m_registry_bh == m_matched_command.m_registry_bh;
}

OptionView ParseResult::resolveOptionByName(std::string_view name) const noexcept
{
    if (not m_matched_command) { return {}; }
    const details::RegistryImpl & registry = *m_matched_command.m_registry_bh;
    for (std::size_t i = m_matched_chain.size(); i > 0u; --i) {
        const details::CommandIndex cmd_idx = m_matched_chain[i - 1u];
        if (const std::optional<details::OptionIndex> opt_idx = registry.findOptionIndex(cmd_idx, name); opt_idx.has_value()) {
            return details::RegistryImpl::make_option_view(registry, *opt_idx);
        }
        if (const std::optional<details::OptionIndex> pos_idx = registry.findPositionalIndex(cmd_idx, name); pos_idx.has_value()) {
            return details::RegistryImpl::make_option_view(registry, *pos_idx);
        }
    }
    return {};
}

const details::DefaultSlotBase * ParseResult::findDefaultSlot(OptionView option) const noexcept
{
    if (not this->isSameRegistry(option)) { return nullptr; }
    return option.m_registry_bh->getOptionNode(option.m_index).m_default_slot_uh.get();
}

const details::ParsedOptionEntry * ParseResult::findEntry(OptionView option) const noexcept
{
    if (not this->isSameRegistry(option)) { return nullptr; }
    for (const details::ParsedOptionEntry & entry : m_matched_options) {
        if (entry.m_index == option.m_index) { return std::addressof(entry); }
    }
    return nullptr;
}

} // namespace lcf::cli
