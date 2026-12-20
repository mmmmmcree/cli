#pragma once

#include <cli/Command.h>
#include <cli/declarations/enums.h>
#include <cli/declarations/structs.h>
#include <cli/details/binding.h>
#include <cli/options.h>
#include <cli/utils/handle/BorrowedHandle.h>

#include <cstddef>
#include <deque>
#include <expected>
#include <memory>
#include <memory_resource>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace lcf::cli::details {

struct ChoiceEntry
{
    ChoiceEntry(std::string_view value, std::string_view description, std::pmr::memory_resource * resource_p) :
        m_value(value, resource_p), m_description(description, resource_p) {}

    std::pmr::string m_value;
    std::pmr::string m_description;
};

struct OptionNode
{
    explicit OptionNode(std::pmr::memory_resource * resource_p) noexcept :
        m_names(resource_p),
        m_description(resource_p),
        m_value_name(resource_p),
        m_default_text(resource_p),
        m_choices(resource_p) {}

    ~OptionNode() noexcept = default;
    OptionNode(const OptionNode &) = delete;
    OptionNode & operator=(const OptionNode &) = delete;
    OptionNode(OptionNode &&) noexcept = default;
    OptionNode & operator=(OptionNode &&) = delete;

    std::string_view getShortName() const noexcept;
    std::string_view getLongName() const noexcept;
    std::string_view getPrimaryName() const noexcept;
    bool matchesName(std::string_view name) const noexcept;
    void reset();
    void applyFlag() noexcept;
    std::expected<void, ParseError> applyValue(std::string_view raw_value);
    std::expected<void, ParseError> validateValue(std::string_view raw_value) const;
    std::expected<void, ParseError> invokeApply(void * target_p, std::string_view raw_value, bool first_match) const;
    void collectCompletions(
        std::string_view prefix,
        std::size_t replace_begin,
        std::size_t replace_end,
        ECompletionKind kind,
        std::vector<CompletionCandidate> & out) const;

    std::pmr::vector<std::pmr::string> m_names;
    std::pmr::string m_description;
    std::pmr::string m_value_name;
    std::pmr::string m_default_text;
    std::pmr::vector<ChoiceEntry> m_choices;
    void * m_target_p = nullptr;
    value_apply_fn_t m_apply_f = nullptr;
    reset_slot_handle_t m_reset_slot_uh {};
    default_slot_handle_t m_default_slot_uh {};
    validator_fn_t m_validator_fn {};
    completer_fn_t m_completer_fn {};
    std::size_t m_count = 0;
    ECommandOptionKind m_kind = ECommandOptionKind::Value;
    bool m_required = false;
    bool m_rest_of_line = false;
    bool m_multi_value = false;
};

struct CommandNode
{
    explicit CommandNode(std::pmr::memory_resource * resource_p) noexcept :
        m_name(resource_p),
        m_description(resource_p),
        m_aliases(resource_p),
        m_subcommands(resource_p),
        m_options(resource_p),
        m_positionals(resource_p),
        m_help_flag_names(resource_p),
        m_help_flag_description(resource_p) {}

    ~CommandNode() noexcept = default;
    CommandNode(const CommandNode &) = delete;
    CommandNode & operator=(const CommandNode &) = delete;
    CommandNode(CommandNode &&) noexcept = default;
    CommandNode & operator=(CommandNode &&) = delete;

    std::pmr::string m_name;
    std::pmr::string m_description;
    std::pmr::vector<std::pmr::string> m_aliases;
    std::pmr::vector<CommandIndex> m_subcommands;
    std::pmr::vector<OptionIndex> m_options;
    std::pmr::vector<OptionIndex> m_positionals;
    std::pmr::vector<std::pmr::string> m_help_flag_names;
    std::pmr::string m_help_flag_description;
    parse_callback_t m_callback {};
    std::optional<CommandIndex> m_parent_index {};
    bool m_require_subcommand = false;
    bool m_matched = false;
};

struct RegistryImpl
{
    static Command make_command(RegistryImpl & registry, CommandIndex index) noexcept
    { return Command {utils::BorrowedHandle<RegistryImpl *> {std::addressof(registry)}, index}; }

    static CommandView make_command_view(const RegistryImpl & registry, CommandIndex index) noexcept
    { return CommandView {utils::BorrowedHandle<const RegistryImpl *> {std::addressof(registry)}, index}; }

    static OptionView make_option_view(const RegistryImpl & registry, OptionIndex index) noexcept
    { return OptionView {utils::BorrowedHandle<const RegistryImpl *> {std::addressof(registry)}, index}; }

    RegistryImpl(const RegistryOptions & options, std::pmr::memory_resource & resource);

    std::pmr::memory_resource & getMemoryResource() const noexcept { return *m_resource_p; }
    CommandNode & getCommandNode(CommandIndex index) noexcept { return m_commands[std::to_underlying(index)]; }
    const CommandNode & getCommandNode(CommandIndex index) const noexcept { return m_commands[std::to_underlying(index)]; }
    OptionNode & getOptionNode(OptionIndex index) noexcept { return m_options[std::to_underlying(index)]; }
    const OptionNode & getOptionNode(OptionIndex index) const noexcept { return m_options[std::to_underlying(index)]; }
    void markSpecDirty() noexcept { m_spec_dirty = true; }

    CommandIndex addSubcommandNode(CommandIndex parent_index, std::string_view name, std::string_view description);
    void addCommandAlias(CommandIndex cmd_index, std::string_view alias);
    OptionIndex addFlagNode(CommandIndex cmd_index, std::string_view names, bool * target_p, std::string_view description);
    OptionIndex addBoundOptionNode(CommandIndex cmd_index, ValueBindingDesc && desc);
    void setCommandHelpFlag(CommandIndex cmd_index, std::string_view names, std::string_view description);
    void disableCommandHelpFlag(CommandIndex cmd_index) noexcept;
    std::string buildCommandPath(CommandIndex cmd_index) const;
    std::optional<CommandIndex> findSubcommandIndex(CommandIndex cmd_index, std::string_view name) const noexcept;
    std::optional<OptionIndex> findOptionIndex(CommandIndex cmd_index, std::string_view name) const noexcept;
    std::optional<OptionIndex> findPositionalIndex(CommandIndex cmd_index, std::string_view name) const noexcept;
    bool matchesHelpFlag(CommandIndex cmd_index, std::string_view name) const noexcept;
    bool acceptsCompletionArguments(CommandIndex cmd_index) const noexcept;
    void collectOptionNames(CommandIndex cmd_index, std::pmr::vector<std::string_view> & out) const;
    void collectCommandNames(CommandIndex cmd_index, std::pmr::vector<std::string_view> & out) const;
    const std::optional<ParseError> & ensureSpecValid();
    std::optional<ParseError> validateSpecConst(std::pmr::memory_resource & scratch) const;
    void resetAllState();
    void recordRegistrationError(CommandIndex cmd_index, ParseError error);
    std::optional<ParseError> validateCommandRecursive(CommandIndex cmd_index, std::pmr::memory_resource & scratch) const;

    std::pmr::memory_resource * m_resource_p = nullptr;
    std::pmr::deque<CommandNode> m_commands;
    std::pmr::deque<OptionNode> m_options;
    std::optional<ParseError> m_registration_error {};
    std::optional<ParseError> m_cached_spec_error {};
    bool m_spec_dirty = true;
};

} // namespace lcf::cli::details
