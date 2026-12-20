#pragma once

#include <cli/config/macros.h>
#include <cli/declarations/concepts.h>
#include <cli/declarations/enums.h>
#include <cli/declarations/structs.h>
#include <cli/details/binding.h>
#include <cli/export.h>
#include <cli/utils/handle/BorrowedHandle.h>

#include <cstddef>
#include <initializer_list>
#include <ranges>
#include <span>
#include <string_view>
#include <vector>

LCF_CLI_EXPORT
namespace lcf::cli {

class Command;
class CommandOption;
struct ParseResult;

class OptionView
{
    friend class CommandOption;
    friend struct ParseResult;
    friend struct details::RegistryImpl;
public:
    constexpr OptionView() noexcept = default;
    constexpr explicit operator bool() const noexcept { return static_cast<bool>(m_registry_bh); }
    friend constexpr bool operator==(OptionView, OptionView) noexcept = default;
public:
    LCF_CLI_API ECommandOptionKind getKind() const noexcept;
    LCF_CLI_API std::string_view getShortName() const noexcept;
    LCF_CLI_API std::string_view getLongName() const noexcept;
    LCF_CLI_API std::string_view getPrimaryName() const noexcept;
    LCF_CLI_API std::string_view getDescription() const noexcept;
    LCF_CLI_API std::string_view getValueName() const noexcept;
    LCF_CLI_API std::string_view getDefaultText() const noexcept;
    LCF_CLI_API bool isRequired() const noexcept;
    LCF_CLI_API bool isRestOfLine() const noexcept;
    LCF_CLI_API bool isMultiValue() const noexcept;
private:
    constexpr OptionView(utils::BorrowedHandle<const details::RegistryImpl *> registry_bh, details::OptionIndex index) noexcept :
        m_registry_bh(registry_bh), m_index(index) {}
private:
    utils::BorrowedHandle<const details::RegistryImpl *> m_registry_bh {};
    details::OptionIndex m_index {};
};

class CommandOption
{
    friend class Command;
public:
    using validator_fn_t = details::validator_fn_t;
    using completer_fn_t = details::completer_fn_t;
public:
    constexpr CommandOption() noexcept = default;
    constexpr explicit operator bool() const noexcept { return static_cast<bool>(m_registry_bh); }
    constexpr bool operator==(const CommandOption &) const noexcept = default;
    constexpr operator OptionView() const noexcept
    {
        return OptionView {
            utils::BorrowedHandle<const details::RegistryImpl *> {m_registry_bh.get()},
            m_index,
        };
    }
public:
    LCF_CLI_API CommandOption & setDescription(std::string_view description);
    LCF_CLI_API CommandOption & setValueName(std::string_view value_name);
    LCF_CLI_API CommandOption & setRequired(bool required) noexcept;
    LCF_CLI_API CommandOption & setDefaultText(std::string_view default_text);
    LCF_CLI_API CommandOption & setChoices(std::span<const ChoiceSpec> choices);
    CommandOption & setChoices(std::initializer_list<ChoiceSpec> choices)
    { return this->setChoices(std::span<const ChoiceSpec> {choices.begin(), choices.size()}); }
    template <choice_spec_range_c R>
    CommandOption & setChoices(R && range)
    {
        if constexpr (std::ranges::contiguous_range<R> and std::ranges::sized_range<R>
            and std::same_as<std::remove_cvref_t<std::ranges::range_value_t<R>>, ChoiceSpec>) {
            return this->setChoices(std::span<const ChoiceSpec> {std::ranges::data(range), std::ranges::size(range)});
        } else {
            if (not *this) { return *this; }
            std::vector<ChoiceSpec> specs;
            if constexpr (std::ranges::sized_range<R>) { specs.reserve(std::ranges::size(range)); }
            for (const ChoiceSpec spec : range) { specs.push_back(spec); }
            return this->setChoices(std::span<const ChoiceSpec> {specs});
        }
    }
    template <choice_string_range_c R>
    CommandOption & setChoices(R && range)
    {
        if (not *this) { return *this; }
        std::vector<ChoiceSpec> specs;
        if constexpr (std::ranges::sized_range<R>) { specs.reserve(std::ranges::size(range)); }
        for (const std::string_view value : range) { specs.emplace_back(value); }
        return this->setChoices(std::span<const ChoiceSpec> {specs});
    }
    LCF_CLI_API CommandOption & setCompleter(completer_fn_t completer);
    LCF_CLI_API CommandOption & setValidator(validator_fn_t validator);
    LCF_CLI_API CommandOption & setRestOfLine(bool rest_of_line) noexcept;
public:
    LCF_CLI_API ECommandOptionKind getKind() const noexcept;
    LCF_CLI_API std::string_view getShortName() const noexcept;
    LCF_CLI_API std::string_view getLongName() const noexcept;
    LCF_CLI_API std::string_view getPrimaryName() const noexcept;
    LCF_CLI_API std::string_view getDescription() const noexcept;
    LCF_CLI_API std::string_view getValueName() const noexcept;
    LCF_CLI_API std::string_view getDefaultText() const noexcept;
    LCF_CLI_API bool isRequired() const noexcept;
    LCF_CLI_API bool isRestOfLine() const noexcept;
    LCF_CLI_API bool isMultiValue() const noexcept;
    LCF_CLI_API bool isMatched() const noexcept;
    LCF_CLI_API std::size_t getMatchCount() const noexcept;
private:
    constexpr CommandOption(utils::BorrowedHandle<details::RegistryImpl *> registry_bh, details::OptionIndex index) noexcept :
        m_registry_bh(registry_bh), m_index(index) {}
private:
    utils::BorrowedHandle<details::RegistryImpl *> m_registry_bh {};
    details::OptionIndex m_index {};
};

} // namespace lcf::cli
