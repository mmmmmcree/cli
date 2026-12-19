#pragma once

#include <cli/CommandOption.h>
#include <cli/config/macros.h>
#include <cli/declarations/concepts.h>
#include <cli/declarations/structs.h>
#include <cli/details/binding.h>
#include <cli/export.h>
#include <cli/utils/handle/BorrowedHandle.h>
#include <cli/utils/value_traits.h>

#include <concepts>
#include <cstddef>
#include <expected>
#include <memory>
#include <memory_resource>
#include <string>
#include <string_view>
#include <utility>

LCF_CLI_EXPORT
namespace lcf::cli {

class Command
{
    friend struct details::RegistryImpl;
public:
    using void_callback_t = details::void_callback_t;
    using fallible_callback_t = details::fallible_callback_t;
public:
    constexpr Command() noexcept = default;
    constexpr explicit operator bool() const noexcept { return static_cast<bool>(m_registry_bh); }
    constexpr bool operator==(const Command &) const noexcept = default;
public:
    LCF_CLI_API Command & setDescription(std::string_view description);
    LCF_CLI_API Command & addAlias(std::string_view alias);
    LCF_CLI_API Command addCommand(std::string_view name, std::string_view description = {});
    LCF_CLI_API CommandOption addFlag(std::string_view names, bool & target, std::string_view description = {});
    LCF_CLI_API CommandOption addFlag(std::string_view names, std::string_view description = {});
    template <typename T>
    requires value_parsable_c<utils::unwrapped_value_t<T>>
    CommandOption addOption(std::string_view names, T & target, std::string_view description = {})
    { return this->addBoundOption(CommandOptionKind::eValue, names, target, description); }
    template <typename T>
    requires value_parsable_c<utils::unwrapped_value_t<T>>
    CommandOption addPositional(std::string_view name, T & target, std::string_view description = {})
    { return this->addBoundOption(CommandOptionKind::ePositional, name, target, description); }
    template <typename F>
    requires std::invocable<F &> and std::same_as<std::invoke_result_t<F &>, void>
    Command & setCallback(F && callback)
    { return this->setVoidCallback(void_callback_t {std::forward<F>(callback)}); }
    template <typename F>
    requires std::invocable<F &>
        and (not std::same_as<std::invoke_result_t<F &>, void>)
        and std::convertible_to<std::invoke_result_t<F &>, std::expected<void, std::string>>
    Command & setCallback(F && callback)
    { return this->setFallibleCallback(fallible_callback_t {std::forward<F>(callback)}); }
    LCF_CLI_API Command & clearCallback() noexcept;
    LCF_CLI_API Command & setRequireSubcommand(bool require) noexcept;
    LCF_CLI_API Command & setHelpFlag(std::string_view names, std::string_view description);
    LCF_CLI_API Command & disableHelpFlag() noexcept;
public:
    LCF_CLI_API std::string_view getName() const noexcept;
    LCF_CLI_API std::string_view getDescription() const noexcept;
    LCF_CLI_API std::string buildCommandPath() const;
    LCF_CLI_API Command getParent() noexcept;
    LCF_CLI_API bool isSubcommandRequired() const noexcept;
    LCF_CLI_API bool isMatched() const noexcept;
    LCF_CLI_API Command findCommand(std::string_view name) noexcept;
    LCF_CLI_API CommandOption findOption(std::string_view name) noexcept;
    LCF_CLI_API std::string formatHelp() const;
    LCF_CLI_API CompletionResult complete(std::string_view line, std::size_t cursor_byte_offset) const;
private:
    constexpr Command(utils::BorrowedHandle<details::RegistryImpl *> registry_bh, details::CommandIndex index) noexcept :
        m_registry_bh(registry_bh), m_index(index) {}
    template <typename T>
    CommandOption addBoundOption(CommandOptionKind kind, std::string_view names, T & target, std::string_view description)
    {
        if (not *this) { return {}; }
        using ValueType = utils::unwrapped_value_t<T>;
        const std::string default_text = utils::details::format_default_value(target);
        details::reset_slot_handle_t reset_slot_uh = details::allocate_reset_slot(this->getMemoryResource(), target);
        return this->addOptionNode(details::ValueBindingDesc {
            .m_names = names,
            .m_description = description,
            .m_value_name = utils::value_traits<ValueType>::type_name(),
            .m_default_text = default_text,
            .m_target_p = std::addressof(target),
            .m_apply_f = &details::apply_bound_value<T>,
            .m_reset_slot_uh = std::move(reset_slot_uh),
            .m_kind = kind,
            .m_multi_value = utils::is_vector_v<T>,
        });
    }
    LCF_CLI_API std::pmr::memory_resource & getMemoryResource() const noexcept;
    LCF_CLI_API CommandOption addOptionNode(details::ValueBindingDesc && desc);
    LCF_CLI_API Command & setVoidCallback(void_callback_t callback);
    LCF_CLI_API Command & setFallibleCallback(fallible_callback_t callback);
private:
    utils::BorrowedHandle<details::RegistryImpl *> m_registry_bh {};
    details::CommandIndex m_index {};
};

struct ParseResult
{
    Command getMatchedCommand() const noexcept { return m_matched_command; }
    bool isHelpRequested() const noexcept { return m_help_requested; }
    std::string_view getHelpText() const noexcept { return m_help_text; }
    bool operator==(const ParseResult &) const noexcept = default;

    Command m_matched_command {};
    bool m_help_requested = false;
    std::string m_help_text {};
};

} // namespace lcf::cli
