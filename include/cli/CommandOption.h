#pragma once

#include <cli/declarations/concepts.h>
#include <cli/declarations/enums.h>
#include <cli/declarations/structs.h>
#include <cli/details/nodes.h>
#include <cli/export.h>

#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <span>
#include <string_view>

namespace lcf::cli {

class CommandRegistry;
class Command;

class CommandOption
{
    friend class Command;
    friend class CommandRegistry;
public:
    using validator_fn_t = details::validator_fn_t;
    using completer_fn_t = details::completer_fn_t;
public:
    constexpr CommandOption() noexcept = default;
    constexpr explicit operator bool() const noexcept
    {
        return m_registry_p != nullptr and m_index != details::k_invalid_node_index;
    }
    constexpr bool operator==(const CommandOption &) const noexcept = default;
public:
    LCF_CLI_API CommandOption & setDescription(std::string_view description);
    LCF_CLI_API CommandOption & setValueName(std::string_view value_name);
    LCF_CLI_API CommandOption & setRequired(bool required) noexcept;
    LCF_CLI_API CommandOption & setDefaultText(std::string_view default_text);
    LCF_CLI_API CommandOption & setChoices(std::span<const ChoiceSpec> choices);
    CommandOption & setChoices(std::initializer_list<ChoiceSpec> choices)
    {
        return this->setChoices(std::span<const ChoiceSpec> {choices.begin(), choices.size()});
    }
    template <choice_spec_range_c R>
    CommandOption & setChoices(R && range)
    {
        if constexpr (std::ranges::contiguous_range<R>
            and std::same_as<std::remove_cvref_t<std::ranges::range_value_t<R>>, ChoiceSpec>) {
            return this->setChoices(std::span<const ChoiceSpec> {std::ranges::data(range), std::ranges::size(range)});
        } else {
            this->clearChoices();
            for (const ChoiceSpec spec : range) { this->appendChoice(spec); }
            return *this;
        }
    }
    template <choice_string_range_c R>
    CommandOption & setChoices(R && range)
    {
        this->clearChoices();
        for (const std::string_view value : range) { this->appendChoice(ChoiceSpec {value}); }
        return *this;
    }
    LCF_CLI_API CommandOption & setCompleter(completer_fn_t completer);
    LCF_CLI_API CommandOption & setValidator(validator_fn_t validator);
    LCF_CLI_API CommandOption & setRestOfLine(bool rest_of_line) noexcept;
public:
    LCF_CLI_API CommandOptionKind getKind() const noexcept;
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
    LCF_CLI_API std::size_t getCount() const noexcept;
private:
    constexpr CommandOption(CommandRegistry * registry_p, std::uint32_t index) noexcept :
        m_registry_p(registry_p), m_index(index) {}
    LCF_CLI_API void clearChoices() noexcept;
    LCF_CLI_API void appendChoice(ChoiceSpec spec);
private:
    CommandRegistry * m_registry_p = nullptr;
    std::uint32_t m_index = details::k_invalid_node_index;
};

} // namespace lcf::cli
