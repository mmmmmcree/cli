#pragma once

#include <cli/CommandOption.h>
#include <cli/config/macros.h>
#include <cli/declarations/concepts.h>
#include <cli/declarations/enums.h>
#include <cli/declarations/structs.h>
#include <cli/details/binding.h>
#include <cli/details/callback_adapter.h>
#include <cli/export.h>
#include <cli/utils/handle/BorrowedHandle.h>
#include <cli/utils/value_traits.h>

#include <cstddef>
#include <memory>
#include <memory_resource>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>

LCF_CLI_EXPORT
namespace lcf::cli {

class Command;
struct ParseResult;

class CommandView
{
    friend class Command;
    friend struct ParseResult;
    friend struct details::RegistryImpl;
public:
    constexpr CommandView() noexcept = default;
    constexpr explicit operator bool() const noexcept { return static_cast<bool>(m_registry_bh); }
    friend constexpr bool operator==(CommandView, CommandView) noexcept = default;
public:
    LCF_CLI_API std::string_view getName() const noexcept;
    LCF_CLI_API std::string_view getDescription() const noexcept;
    LCF_CLI_API std::string buildCommandPath() const;
    LCF_CLI_API CommandView getParent() const noexcept;
    LCF_CLI_API bool isSubcommandRequired() const noexcept;
    LCF_CLI_API CommandView findCommand(std::string_view name) const noexcept;
    LCF_CLI_API OptionView findOption(std::string_view name) const noexcept;
    LCF_CLI_API OptionView findPositional(std::string_view name) const noexcept;
    LCF_CLI_API std::string formatHelp() const;
    LCF_CLI_API CompletionResult complete(std::string_view line, std::size_t cursor_byte_offset) const;
private:
    constexpr CommandView(utils::BorrowedHandle<const details::RegistryImpl *> registry_bh, details::CommandIndex index) noexcept :
        m_registry_bh(registry_bh), m_index(index) {}
private:
    utils::BorrowedHandle<const details::RegistryImpl *> m_registry_bh {};
    details::CommandIndex m_index {};
};

class Command
{
    friend struct details::RegistryImpl;
public:
    using void_callback_t = details::void_callback_t;
    using fallible_callback_t = details::fallible_callback_t;
    using parse_callback_t = details::parse_callback_t;
public:
    constexpr Command() noexcept = default;
    constexpr explicit operator bool() const noexcept { return static_cast<bool>(m_registry_bh); }
    constexpr bool operator==(const Command &) const noexcept = default;
    constexpr operator CommandView() const noexcept
    {
        return CommandView {
            utils::BorrowedHandle<const details::RegistryImpl *> {m_registry_bh.get()},
            m_index,
        };
    }
public:
    LCF_CLI_API Command & setDescription(std::string_view description);
    LCF_CLI_API Command & addAlias(std::string_view alias);
    LCF_CLI_API Command addCommand(std::string_view name, std::string_view description = {});
    LCF_CLI_API CommandOption addFlag(std::string_view names, bool & target, std::string_view description = {});
    LCF_CLI_API CommandOption addFlag(std::string_view names, std::string_view description = {});
    template <typename T>
    requires value_parsable_c<utils::unwrapped_value_t<T>>
    CommandOption addOption(std::string_view names, T & target, std::string_view description = {})
    { return this->addBoundOption(ECommandOptionKind::Value, names, target, description); }
    template <typename T>
    requires value_parsable_c<utils::unwrapped_value_t<T>>
    CommandOption addOption(std::string_view names, std::string_view description = {})
    { return this->addUnboundOption<T>(ECommandOptionKind::Value, names, description); }
    template <typename T>
    requires value_parsable_c<utils::unwrapped_value_t<T>>
    CommandOption addOption(std::string_view names, std::string_view description, std::type_identity_t<T> default_value)
    { return this->addUnboundOption<T>(ECommandOptionKind::Value, names, description, std::move(default_value)); }
    template <typename T>
    requires value_parsable_c<utils::unwrapped_value_t<T>>
    CommandOption addPositional(std::string_view name, T & target, std::string_view description = {})
    { return this->addBoundOption(ECommandOptionKind::Positional, name, target, description); }
    template <typename T>
    requires value_parsable_c<utils::unwrapped_value_t<T>>
    CommandOption addPositional(std::string_view name, std::string_view description = {})
    { return this->addUnboundOption<T>(ECommandOptionKind::Positional, name, description); }
    template <typename T>
    requires value_parsable_c<utils::unwrapped_value_t<T>>
    CommandOption addPositional(std::string_view name, std::string_view description, std::type_identity_t<T> default_value)
    { return this->addUnboundOption<T>(ECommandOptionKind::Positional, name, description, std::move(default_value)); }
    // Callbacks, validators, and completers invoked through a const CommandRegistry must be thread-safe and non-mutating.
    template <details::command_callback_c F>
    Command & setCallback(F && callback) { return this->setParseCallback(details::wrap_callback(std::forward<F>(callback))); }
    template <typename Ctx, typename F>
    requires details::context_callback_c<Ctx, F>
    Command & setCallback(F && callback) { return this->setParseCallback(details::wrap_context_callback<Ctx>(std::forward<F>(callback))); }
    LCF_CLI_API Command & clearCallback() noexcept;
    LCF_CLI_API Command & setRequireSubcommand(bool require) noexcept;
    LCF_CLI_API Command & setHelpFlag(std::string_view names, std::string_view description);
    LCF_CLI_API Command & disableHelpFlag() noexcept;
    LCF_CLI_API std::string_view getName() const noexcept;
    LCF_CLI_API std::string_view getDescription() const noexcept;
    LCF_CLI_API std::string buildCommandPath() const;
    LCF_CLI_API Command getParent() noexcept;
    LCF_CLI_API bool isSubcommandRequired() const noexcept;
    LCF_CLI_API bool isMatched() const noexcept;
    LCF_CLI_API Command findCommand(std::string_view name) noexcept;
    LCF_CLI_API CommandOption findOption(std::string_view name) noexcept;
    LCF_CLI_API CommandOption findPositional(std::string_view name) noexcept;
    LCF_CLI_API std::string formatHelp() const;
    LCF_CLI_API CompletionResult complete(std::string_view line, std::size_t cursor_byte_offset) const;
private:
    constexpr Command(utils::BorrowedHandle<details::RegistryImpl *> registry_bh, details::CommandIndex index) noexcept :
        m_registry_bh(registry_bh), m_index(index) {}
private:
    template <typename T>
    CommandOption addBoundOption(ECommandOptionKind kind, std::string_view names, T & target, std::string_view description)
    {
        if (not *this) { return {}; }
        const std::string default_text = utils::details::format_default_value(target);
        details::reset_slot_handle_t reset_slot_uh = details::allocate_reset_slot(this->getMemoryResource(), target);
        return this->addOptionNode(details::make_binding_desc<T>(kind, names, description, default_text, std::addressof(target), std::move(reset_slot_uh)));
    }
    template <typename T>
    CommandOption addUnboundOption(ECommandOptionKind kind, std::string_view names, std::string_view description)
    {
        if (not *this) { return {}; }
        return this->addOptionNode(details::make_binding_desc<T>(kind, names, description));
    }
    template <typename T>
    CommandOption addUnboundOption(ECommandOptionKind kind, std::string_view names, std::string_view description, T default_value)
    {
        if (not *this) { return {}; }
        const std::string default_text = utils::details::format_default_value(default_value);
        details::default_slot_handle_t default_slot_uh = details::allocate_default_slot(this->getMemoryResource(), std::move(default_value));
        return this->addOptionNode(details::make_binding_desc<T>(kind, names, description, default_text, nullptr, {}, std::move(default_slot_uh)));
    }
    LCF_CLI_API std::pmr::memory_resource & getMemoryResource() const noexcept;
    LCF_CLI_API CommandOption addOptionNode(details::ValueBindingDesc && desc);
    LCF_CLI_API Command & setParseCallback(parse_callback_t callback);
private:
    utils::BorrowedHandle<details::RegistryImpl *> m_registry_bh {};
    details::CommandIndex m_index {};
};

} // namespace lcf::cli
