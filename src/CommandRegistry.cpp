#include <cli/CommandRegistry.h>

#include <cli/config/defaults.h>
#include <cli/error.h>

#include "internal/Tokenizer.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <format>
#include <memory_resource>
#include <optional>
#include <ranges>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace lcf::cli {

namespace stdr = std::ranges;
namespace stdv = std::views;

namespace {

bool contains_ascii_space(std::string_view text) noexcept
{
    return stdr::any_of(text, details::is_ascii_space);
}

bool is_valid_short_option(std::string_view part) noexcept
{
    return part.size() == 2u and part[0] == '-' and part[1] != '-'
        and part[1] != '=' and not details::is_ascii_space(part[1]);
}

bool is_valid_long_option(std::string_view part) noexcept
{
    return part.starts_with("--") and part.size() >= 3u
        and not contains_ascii_space(part)
        and part.find('=') == std::string_view::npos;
}

std::expected<std::pmr::vector<std::pmr::string>, ParseError> parse_name_spec(
    std::string_view spec, bool is_positional, std::pmr::memory_resource & resource)
{
    std::pmr::vector<std::pmr::string> parsed {&resource};

    if (is_positional) {
        const std::string_view trimmed = details::trim_ascii_space(spec);
        if (trimmed.empty() or trimmed.starts_with('-')
            or contains_ascii_space(trimmed) or trimmed.find(',') != std::string_view::npos) {
            return std::unexpected(ParseError {
                .m_code = make_error_code(errc::invalid_spec),
                .m_message = std::format("invalid positional argument name '{}'", spec),
                .m_token = std::string {spec},
            });
        }
        parsed.emplace_back(trimmed);
        return parsed;
    }

    if (details::trim_ascii_space(spec).empty()) {
        return std::unexpected(ParseError {
            .m_code = make_error_code(errc::invalid_spec),
            .m_message = "option name specification must not be empty",
            .m_token = std::string {spec},
        });
    }

    for (const auto range : spec | stdv::split(',')) {
        const std::string_view part = details::trim_ascii_space(std::string_view {range.begin(), range.end()});
        if (part.empty()) {
            return std::unexpected(ParseError {
                .m_code = make_error_code(errc::invalid_spec),
                .m_message = std::format("empty option name in specification '{}'", spec),
                .m_token = std::string {spec},
            });
        }
        if (not is_valid_long_option(part) and not is_valid_short_option(part)) {
            return std::unexpected(ParseError {
                .m_code = make_error_code(errc::invalid_spec),
                .m_message = std::format("invalid option name '{}'", part),
                .m_token = std::string {part},
            });
        }
        if (stdr::contains(parsed, part)) {
            return std::unexpected(ParseError {
                .m_code = make_error_code(errc::duplicate_name),
                .m_message = std::format("duplicate option name '{}' in specification", part),
                .m_token = std::string {part},
            });
        }
        parsed.emplace_back(part);
    }
    return parsed;
}

std::string join_choice_values(std::span<const details::ChoiceEntry> choices)
{
    auto values = choices | stdv::transform([](const details::ChoiceEntry & entry) noexcept -> std::string_view {
        return entry.m_value;
    });
    std::string joined;
    for (const char ch : values | stdv::join_with(std::string_view {", "})) {
        joined.push_back(ch);
    }
    return joined;
}

bool validate_option_node(const void * node_p, std::string_view value, ParseError & out_error)
{
    const auto & node = *static_cast<const details::OptionNode *>(node_p);
    if (not node.m_choices.empty()) {
        const bool matched = stdr::any_of(node.m_choices, [value](const details::ChoiceEntry & entry) noexcept {
            return entry.m_value == value;
        });
        if (not matched) {
            out_error = ParseError {
                .m_code = make_error_code(errc::validation_failed),
                .m_message = std::format(
                    "invalid value '{}' for '{}'; expected one of: {}",
                    value, node.getPrimaryName(), join_choice_values(node.m_choices)),
            };
            return false;
        }
    }
    if (node.m_validator_fn) {
        auto result = node.m_validator_fn(value);
        if (not result) {
            out_error = ParseError {
                .m_code = make_error_code(errc::validation_failed),
                .m_message = std::move(result.error()),
            };
            return false;
        }
    }
    return true;
}

} // namespace

namespace details {

std::string_view OptionNode::getShortName() const noexcept
{
    const auto it = stdr::find_if(m_names, [](const std::pmr::string & name) noexcept {
        return is_valid_short_option(name);
    });
    if (it != m_names.end()) { return *it; }
    return {};
}

std::string_view OptionNode::getLongName() const noexcept
{
    const auto it = stdr::find_if(m_names, [](const std::pmr::string & name) noexcept {
        return name.starts_with("--");
    });
    if (it != m_names.end()) { return *it; }
    return {};
}

std::string_view OptionNode::getPrimaryName() const noexcept
{
    if (const std::string_view long_name = this->getLongName(); not long_name.empty()) { return long_name; }
    if (const std::string_view short_name = this->getShortName(); not short_name.empty()) { return short_name; }
    if (not m_names.empty()) { return m_names.front(); }
    return {};
}

bool OptionNode::matchesName(std::string_view name) const noexcept
{
    return stdr::contains(m_names, name);
}

void OptionNode::reset()
{
    m_count = 0u;
    if (m_reset_slot_p != nullptr) { m_reset_slot_p->restore(); }
}

void OptionNode::applyFlag() noexcept
{
    if (m_target_p != nullptr) { *static_cast<bool *>(m_target_p) = true; }
    ++m_count;
}

std::expected<void, ParseError> OptionNode::applyValue(std::string_view raw_value)
{
    if (m_apply_fn_p == nullptr) {
        return std::unexpected(ParseError {
            .m_code = make_error_code(errc::invalid_spec),
            .m_message = "option has no value parser",
        });
    }

    auto result = m_apply_fn_p(m_target_p, raw_value, m_count == 0u, this, &validate_option_node);
    if (not result) {
        ParseError err = std::move(result.error());
        if (err.m_message.empty()) {
            if (m_value_name.empty()) {
                err.m_message = std::format("invalid value '{}' for '{}'", raw_value, this->getPrimaryName());
            } else {
                err.m_message = std::format("invalid {} value '{}' for '{}'", m_value_name, raw_value, this->getPrimaryName());
            }
        }
        return std::unexpected(std::move(err));
    }

    ++m_count;
    return {};
}

void OptionNode::collectCompletions(
    std::string_view prefix,
    std::size_t replace_begin,
    std::size_t replace_end,
    CompletionKind kind,
    std::vector<CompletionCandidate> & out) const
{
    if (m_completer_fn) {
        const std::size_t start_index = out.size();
        m_completer_fn(prefix, out);
        for (CompletionCandidate & cand : out | stdv::drop(start_index)) {
            if (cand.m_replace_begin == 0u and cand.m_replace_end == 0u) {
                cand.m_replace_begin = replace_begin;
                cand.m_replace_end = replace_end;
            }
            if (cand.m_kind == CompletionKind::eCommand) { cand.m_kind = kind; }
        }
        return;
    }

    for (const ChoiceEntry & choice : m_choices) {
        if (not choice.m_value.starts_with(prefix)) { continue; }
        out.push_back(CompletionCandidate {
            .m_replace_begin = replace_begin,
            .m_replace_end = replace_end,
            .m_insert_text = std::string {choice.m_value},
            .m_label = std::string {choice.m_value},
            .m_description = std::string {choice.m_description},
            .m_kind = kind,
        });
    }
}

} // namespace details

CommandRegistry::CommandRegistry(const RegistryOptions & options) :
    m_resource_p(&options.getMemoryResource()),
    m_commands(m_resource_p),
    m_options(m_resource_p)
{
    details::CommandNode & root = m_commands.emplace_back(m_resource_p);
    root.m_name.assign(options.getName());
    root.m_description.assign(options.getDescription());
    this->setCommandHelpFlag(0u, options.getHelpFlagNames(), options.getHelpFlagDescription());
}

std::uint32_t CommandRegistry::addSubcommandNode(std::uint32_t parent_index, std::string_view name, std::string_view description)
{
    const auto index = static_cast<std::uint32_t>(m_commands.size());
    details::CommandNode & child = m_commands.emplace_back(m_resource_p);
    child.m_name.assign(name);
    child.m_description.assign(description);
    child.m_parent_index = parent_index;

    const details::CommandNode & parent = m_commands[parent_index];
    child.m_help_flag_names = parent.m_help_flag_names;
    child.m_help_flag_description = parent.m_help_flag_description;

    m_commands[parent_index].m_subcommands.push_back(index);
    m_spec_dirty = true;
    return index;
}

void CommandRegistry::addCommandAlias(std::uint32_t cmd_index, std::string_view alias)
{
    m_spec_dirty = true;
    if (alias.empty() or contains_ascii_space(alias)) {
        this->recordRegistrationError(cmd_index, ParseError {
            .m_code = make_error_code(errc::invalid_spec),
            .m_message = std::format("invalid command alias '{}'", alias),
            .m_token = std::string {alias},
        });
        return;
    }
    m_commands[cmd_index].m_aliases.emplace_back(alias);
}

std::uint32_t CommandRegistry::addFlagNode(
    std::uint32_t cmd_index, std::string_view names, bool * target_p, std::string_view description)
{
    const auto index = static_cast<std::uint32_t>(m_options.size());
    details::OptionNode & opt = m_options.emplace_back(m_resource_p);
    opt.m_kind = CommandOptionKind::eFlag;
    opt.m_description.assign(description);
    opt.m_target_p = target_p;
    if (target_p != nullptr) {
        opt.m_reset_slot_p = details::allocate_reset_slot(*m_resource_p, *target_p);
    }

    auto parsed = parse_name_spec(names, false, *m_resource_p);
    if (not parsed) {
        this->recordRegistrationError(cmd_index, std::move(parsed.error()));
    } else {
        opt.m_names = std::move(*parsed);
    }

    m_commands[cmd_index].m_options.push_back(index);
    m_spec_dirty = true;
    return index;
}

std::uint32_t CommandRegistry::addBoundOptionNode(std::uint32_t cmd_index, const details::ValueBindingDesc & desc)
{
    const auto index = static_cast<std::uint32_t>(m_options.size());
    details::OptionNode & opt = m_options.emplace_back(m_resource_p);
    opt.m_kind = desc.m_kind;
    opt.m_description.assign(desc.m_description);
    opt.m_value_name.assign(desc.m_value_name);
    opt.m_default_text.assign(desc.m_default_text);
    opt.m_target_p = desc.m_target_p;
    opt.m_apply_fn_p = desc.m_apply_fn_p;
    opt.m_reset_slot_p = desc.m_reset_slot_p;
    opt.m_multi_value = desc.m_multi_value;

    const bool is_positional = (desc.m_kind == CommandOptionKind::ePositional);
    auto parsed = parse_name_spec(desc.m_names, is_positional, *m_resource_p);
    if (not parsed) {
        this->recordRegistrationError(cmd_index, std::move(parsed.error()));
    } else {
        opt.m_names = std::move(*parsed);
    }

    details::CommandNode & cmd = m_commands[cmd_index];
    if (is_positional) { cmd.m_positionals.push_back(index); }
    else { cmd.m_options.push_back(index); }
    m_spec_dirty = true;
    return index;
}

void CommandRegistry::setCommandHelpFlag(std::uint32_t cmd_index, std::string_view names, std::string_view description)
{
    m_spec_dirty = true;
    details::CommandNode & cmd = m_commands[cmd_index];
    if (details::trim_ascii_space(names).empty()) {
        cmd.m_help_flag_names.clear();
        cmd.m_help_flag_description.clear();
        return;
    }

    auto parsed = parse_name_spec(names, false, *m_resource_p);
    if (not parsed) {
        this->recordRegistrationError(cmd_index, std::move(parsed.error()));
        return;
    }
    cmd.m_help_flag_names = std::move(*parsed);
    cmd.m_help_flag_description.assign(description);
}

void CommandRegistry::disableCommandHelpFlag(std::uint32_t cmd_index) noexcept
{
    m_spec_dirty = true;
    details::CommandNode & cmd = m_commands[cmd_index];
    cmd.m_help_flag_names.clear();
    cmd.m_help_flag_description.clear();
}

std::string CommandRegistry::buildCommandPath(std::uint32_t cmd_index) const
{
    std::array<std::byte, 512> stack_buf {};
    std::pmr::monotonic_buffer_resource scratch {stack_buf.data(), stack_buf.size(), m_resource_p};
    std::pmr::vector<std::string_view> segments {&scratch};

    for (std::uint32_t idx = cmd_index; idx != details::k_invalid_node_index; idx = m_commands[idx].m_parent_index) {
        if (not m_commands[idx].m_name.empty()) { segments.push_back(m_commands[idx].m_name); }
    }

    std::string path;
    for (const char ch : segments | stdv::reverse | stdv::join_with(' ')) {
        path.push_back(ch);
    }
    return path;
}

std::uint32_t CommandRegistry::findSubcommandIndex(std::uint32_t cmd_index, std::string_view name) const noexcept
{
    for (const std::uint32_t sub_idx : m_commands[cmd_index].m_subcommands) {
        const details::CommandNode & sub = m_commands[sub_idx];
        if (sub.m_name == name or stdr::contains(sub.m_aliases, name)) { return sub_idx; }
    }
    return details::k_invalid_node_index;
}

std::uint32_t CommandRegistry::findOptionIndex(std::uint32_t cmd_index, std::string_view name) const noexcept
{
    for (const std::uint32_t opt_idx : m_commands[cmd_index].m_options) {
        if (m_options[opt_idx].matchesName(name)) { return opt_idx; }
    }
    return details::k_invalid_node_index;
}

bool CommandRegistry::matchesHelpFlag(std::uint32_t cmd_index, std::string_view name) const noexcept
{
    return stdr::contains(m_commands[cmd_index].m_help_flag_names, name);
}

bool CommandRegistry::acceptsCompletionArguments(std::uint32_t cmd_index) const noexcept
{
    const details::CommandNode & cmd = m_commands[cmd_index];
    return not cmd.m_options.empty() or not cmd.m_positionals.empty() or not cmd.m_subcommands.empty();
}

void CommandRegistry::collectOptionNames(std::uint32_t cmd_index, std::pmr::vector<std::string_view> & out) const
{
    const details::CommandNode & cmd = m_commands[cmd_index];
    for (const std::pmr::string & name : cmd.m_help_flag_names) { out.emplace_back(name); }
    for (const std::uint32_t opt_idx : cmd.m_options) {
        for (const std::pmr::string & name : m_options[opt_idx].m_names) { out.emplace_back(name); }
    }
}

void CommandRegistry::collectCommandNames(std::uint32_t cmd_index, std::pmr::vector<std::string_view> & out) const
{
    for (const std::uint32_t sub_idx : m_commands[cmd_index].m_subcommands) {
        const details::CommandNode & sub = m_commands[sub_idx];
        out.emplace_back(sub.m_name);
        for (const std::pmr::string & alias : sub.m_aliases) { out.emplace_back(alias); }
    }
}

void CommandRegistry::recordRegistrationError(std::uint32_t cmd_index, ParseError error)
{
    if (m_registration_error.has_value()) { return; }
    if (error.m_command_path.empty()) { error.m_command_path = this->buildCommandPath(cmd_index); }
    m_registration_error = std::move(error);
}

const std::optional<ParseError> & CommandRegistry::ensureSpecValid()
{
    if (not m_spec_dirty) { return m_cached_spec_error; }

    m_spec_dirty = false;
    if (m_registration_error.has_value()) {
        m_cached_spec_error = m_registration_error;
        return m_cached_spec_error;
    }

    std::array<std::byte, 2048> stack_buf {};
    std::pmr::monotonic_buffer_resource scratch {stack_buf.data(), stack_buf.size(), m_resource_p};
    m_cached_spec_error = this->validateCommandRecursive(0u, scratch);
    return m_cached_spec_error;
}

std::optional<ParseError> CommandRegistry::validateCommandRecursive(
    std::uint32_t cmd_index, std::pmr::memory_resource & scratch) const
{
    const details::CommandNode & cmd = m_commands[cmd_index];
    if (cmd.m_parent_index != details::k_invalid_node_index and (cmd.m_name.empty() or contains_ascii_space(cmd.m_name))) {
        return ParseError {
            .m_code = make_error_code(errc::invalid_spec),
            .m_message = std::format("invalid subcommand name '{}'", cmd.m_name),
            .m_command_path = this->buildCommandPath(cmd_index),
            .m_token = std::string {cmd.m_name},
        };
    }

    std::pmr::vector<std::string_view> seen {&scratch};
    for (const std::pmr::string & help_name : cmd.m_help_flag_names) { seen.emplace_back(help_name); }

    for (const std::uint32_t opt_idx : cmd.m_options) {
        const details::OptionNode & opt = m_options[opt_idx];
        if (opt.m_rest_of_line) {
            return ParseError {
                .m_code = make_error_code(errc::invalid_spec),
                .m_message = "setRestOfLine(true) is only valid for the last positional argument",
                .m_command_path = this->buildCommandPath(cmd_index),
                .m_token = std::string {opt.getPrimaryName()},
            };
        }
        for (const std::pmr::string & name : opt.m_names) {
            if (stdr::contains(seen, std::string_view {name})) {
                return ParseError {
                    .m_code = make_error_code(errc::duplicate_name),
                    .m_message = std::format("duplicate option name '{}'", name),
                    .m_command_path = this->buildCommandPath(cmd_index),
                    .m_token = std::string {name},
                };
            }
            seen.emplace_back(name);
        }
    }

    seen.clear();
    const std::size_t pos_count = cmd.m_positionals.size();
    for (std::size_t i = 0u; i < pos_count; ++i) {
        const details::OptionNode & pos = m_options[cmd.m_positionals[i]];
        const bool is_last = (i + 1u == pos_count);
        if (pos.m_rest_of_line and not is_last) {
            return ParseError {
                .m_code = make_error_code(errc::invalid_spec),
                .m_message = "setRestOfLine(true) is only valid for the last positional argument",
                .m_command_path = this->buildCommandPath(cmd_index),
                .m_token = std::string {pos.getPrimaryName()},
            };
        }
        if (pos.m_multi_value and not is_last) {
            return ParseError {
                .m_code = make_error_code(errc::invalid_spec),
                .m_message = "variadic positional argument must be the last positional argument",
                .m_command_path = this->buildCommandPath(cmd_index),
                .m_token = std::string {pos.getPrimaryName()},
            };
        }
        const std::string_view primary = pos.getPrimaryName();
        if (not primary.empty() and stdr::contains(seen, primary)) {
            return ParseError {
                .m_code = make_error_code(errc::duplicate_name),
                .m_message = std::format("duplicate positional name '{}'", primary),
                .m_command_path = this->buildCommandPath(cmd_index),
                .m_token = std::string {primary},
            };
        }
        if (not primary.empty()) { seen.push_back(primary); }
    }

    seen.clear();
    for (const std::uint32_t sub_idx : cmd.m_subcommands) {
        if (auto err = this->validateCommandRecursive(sub_idx, scratch)) { return err; }
        const details::CommandNode & sub = m_commands[sub_idx];
        if (stdr::contains(seen, std::string_view {sub.m_name})) {
            return ParseError {
                .m_code = make_error_code(errc::duplicate_name),
                .m_message = std::format("duplicate subcommand name '{}'", sub.m_name),
                .m_command_path = this->buildCommandPath(cmd_index),
                .m_token = std::string {sub.m_name},
            };
        }
        seen.emplace_back(sub.m_name);
        for (const std::pmr::string & alias : sub.m_aliases) {
            if (stdr::contains(seen, std::string_view {alias})) {
                return ParseError {
                    .m_code = make_error_code(errc::duplicate_name),
                    .m_message = std::format("duplicate subcommand alias '{}'", alias),
                    .m_command_path = this->buildCommandPath(cmd_index),
                    .m_token = std::string {alias},
                };
            }
            seen.emplace_back(alias);
        }
    }

    return std::nullopt;
}

void CommandRegistry::resetAllState()
{
    for (details::CommandNode & cmd : m_commands) { cmd.m_matched = false; }
    for (details::OptionNode & opt : m_options) { opt.reset(); }
}

} // namespace lcf::cli
