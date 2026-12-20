#pragma once

#include <cli/Command.h>
#include <cli/CommandOption.h>
#include <cli/config/macros.h>
#include <cli/declarations/enums.h>
#include <cli/details/binding.h>
#include <cli/details/value_extract.h>
#include <cli/export.h>

#include <concepts>
#include <cstddef>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

LCF_CLI_EXPORT
namespace lcf::cli {

struct ParseResult
{
    CommandView getMatchedCommand() const noexcept { return m_matched_command; }
    bool isHelpRequested() const noexcept { return m_help_requested; }
    std::string_view getHelpText() const noexcept { return m_help_text; }
    LCF_CLI_API std::string getMatchedCommandPath() const;
    LCF_CLI_API bool isMatched(CommandView command) const noexcept;
    LCF_CLI_API bool isMatched(OptionView option) const noexcept;
    LCF_CLI_API bool isMatched(std::string_view name) const noexcept;
    LCF_CLI_API std::size_t getMatchCount(OptionView option) const noexcept;
    LCF_CLI_API std::size_t getMatchCount(std::string_view name) const noexcept;
    LCF_CLI_API std::optional<std::string_view> getRawValue(OptionView option) const noexcept;
    LCF_CLI_API std::optional<std::string_view> getRawValue(std::string_view name) const noexcept;
    LCF_CLI_API std::span<const std::string> getRawValues(OptionView option) const noexcept;
    LCF_CLI_API std::span<const std::string> getRawValues(std::string_view name) const noexcept;

    template <typename T>
    std::optional<T> getValue(OptionView option) const
    {
        if (not this->isSameRegistry(option)) { return std::nullopt; }
        if (option.getKind() == ECommandOptionKind::Flag) {
            if constexpr (std::same_as<T, bool>) {
                const details::ParsedOptionEntry * entry_p = this->findEntry(option.m_index);
                return entry_p != nullptr and entry_p->m_count > 0u;
            } else {
                return std::nullopt;
            }
        }
        if (const details::ParsedOptionEntry * entry_p = this->findEntry(option.m_index);
            entry_p != nullptr and not entry_p->m_raw_values.empty()) {
            return details::ValueParser<T>::parse(entry_p->m_raw_values);
        }
        return details::read_default_value<T>(this->findDefaultSlot(option));
    }
    template <typename T>
    std::optional<T> getValue(std::string_view name) const
    { return this->getValue<T>(this->resolveOptionByName(name)); }

    template <typename T>
    T getValueOr(OptionView option, T fallback) const
    {
        return this->getValue<T>(option).value_or(std::move(fallback));
    }
    template <typename T>
    T getValueOr(std::string_view name, T fallback) const
    { return this->getValueOr<T>(this->resolveOptionByName(name), std::move(fallback)); }

    template <typename T>
    std::vector<T> getValues(OptionView option) const
    {
        if (not this->isSameRegistry(option)) { return {}; }
        if (const details::ParsedOptionEntry * entry_p = this->findEntry(option.m_index);
            entry_p != nullptr and not entry_p->m_raw_values.empty()) {
            return details::ValueParser<std::vector<T>>::parse(entry_p->m_raw_values).value_or(std::vector<T> {});
        }
        return details::read_default_values<T>(this->findDefaultSlot(option));
    }
    template <typename T>
    std::vector<T> getValues(std::string_view name) const
    { return this->getValues<T>(this->resolveOptionByName(name)); }

    bool operator==(const ParseResult &) const noexcept = default;

    CommandView m_matched_command {};
    bool m_help_requested = false;
    std::string m_help_text {};
    std::vector<details::CommandIndex> m_matched_chain {};
    std::vector<details::ParsedOptionEntry> m_matched_options {};
private:
    LCF_CLI_API bool isSameRegistry(OptionView option) const noexcept;
    LCF_CLI_API OptionView resolveOptionByName(std::string_view name) const noexcept;
    LCF_CLI_API const details::DefaultSlotBase * findDefaultSlot(OptionView option) const noexcept;
    const details::ParsedOptionEntry * findEntry(OptionView option) const noexcept;
    const details::ParsedOptionEntry * findEntry(details::OptionIndex index) const noexcept
    {
        for (const details::ParsedOptionEntry & entry : m_matched_options) {
            if (entry.m_index == index) { return &entry; }
        }
        return nullptr;
    }
};

} // namespace lcf::cli
