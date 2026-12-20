#include "internal/RegistryImpl.h"

#include <cli/error.h>

#include "internal/tokenizer.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <format>
#include <memory>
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
{ return stdr::any_of(text, details::is_ascii_space); }

bool is_valid_short_option(std::string_view part) noexcept
{ return part.size() == 2u and part[0] == '-' and part[1] != '-' and part[1] != '=' and not details::is_ascii_space(part[1]); }

bool is_valid_long_option(std::string_view part) noexcept
{ return part.starts_with("--") and part.size() >= 3u and not contains_ascii_space(part) and part.find('=') == std::string_view::npos; }

std::expected<std::pmr::vector<std::pmr::string>, ParseError> parse_name_spec(
    std::string_view spec, bool is_positional, std::pmr::memory_resource & resource)
{
    std::pmr::vector<std::pmr::string> parsed {std::addressof(resource)};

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
    auto values = choices | stdv::transform([](const details::ChoiceEntry & entry) noexcept -> std::string_view { return entry.m_value; });
    std::string joined;
    for (const char ch : values | stdv::join_with(std::string_view {", "})) { joined.push_back(ch); }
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

ParseError format_apply_error(const details::OptionNode & node, std::string_view raw_value, ParseError err)
{
    if (err.m_message.empty()) {
        if (node.m_value_name.empty()) {
            err.m_message = std::format("invalid value '{}' for '{}'", raw_value, node.getPrimaryName());
        } else {
            err.m_message = std::format("invalid {} value '{}' for '{}'", node.m_value_name, raw_value, node.getPrimaryName());
        }
    }
    return err;
}

} // namespace

namespace details {

std::string_view OptionNode::getShortName() const noexcept
{
    const auto it = stdr::find_if(m_names, [](const std::pmr::string & name) noexcept { return is_valid_short_option(name); });
    if (it != m_names.end()) { return *it; }
    return {};
}

std::string_view OptionNode::getLongName() const noexcept
{
    const auto it = stdr::find_if(m_names, [](const std::pmr::string & name) noexcept { return name.starts_with("--"); });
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
{ return stdr::contains(m_names, name); }

void OptionNode::reset()
{
    m_count = 0u;
    if (m_reset_slot_uh) { m_reset_slot_uh->restore(); }
}

void OptionNode::applyFlag() noexcept
{
    if (m_target_p != nullptr) { *static_cast<bool *>(m_target_p) = true; }
    ++m_count;
}

std::expected<void, ParseError> OptionNode::applyValue(std::string_view raw_value)
{
    if (m_apply_f == nullptr) {
        return std::unexpected(ParseError {
            .m_code = make_error_code(errc::invalid_spec),
            .m_message = "option has no value parser",
        });
    }

    auto result = m_apply_f(m_target_p, raw_value, m_count == 0u, this, &validate_option_node);
    if (not result) {
        return std::unexpected(format_apply_error(*this, raw_value, std::move(result.error())));
    }

    ++m_count;
    return {};
}

std::expected<void, ParseError> OptionNode::validateValue(std::string_view raw_value, bool first_match) const
{
    if (m_apply_f == nullptr) {
        return std::unexpected(ParseError {
            .m_code = make_error_code(errc::invalid_spec),
            .m_message = "option has no value parser",
        });
    }

    auto result = m_apply_f(nullptr, raw_value, first_match, this, &validate_option_node);
    if (not result) {
        return std::unexpected(format_apply_error(*this, raw_value, std::move(result.error())));
    }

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
            if (cand.m_kind == CompletionKind::eUnspecified) { cand.m_kind = kind; }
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

RegistryImpl::RegistryImpl(const RegistryOptions & options, std::pmr::memory_resource & resource) :
    m_resource_p(std::addressof(resource)),
    m_commands(m_resource_p),
    m_options(m_resource_p)
{
    CommandNode & root = m_commands.emplace_back(m_resource_p);
    root.m_name.assign(options.getName());
    root.m_description.assign(options.getDescription());
    this->setCommandHelpFlag(k_root_command_index, options.getHelpFlagNames(), options.getHelpFlagDescription());
}

CommandIndex RegistryImpl::addSubcommandNode(CommandIndex parent_index, std::string_view name, std::string_view description)
{
    CommandNode child {m_resource_p};
    child.m_name.assign(name);
    child.m_description.assign(description);
    child.m_parent_index = parent_index;

    const CommandNode & parent = this->getCommandNode(parent_index);
    child.m_help_flag_names = parent.m_help_flag_names;
    child.m_help_flag_description = parent.m_help_flag_description;

    auto & subcommands = this->getCommandNode(parent_index).m_subcommands;
    subcommands.reserve(subcommands.size() + 1u);
    const CommandIndex index {static_cast<std::uint32_t>(m_commands.size())};
    m_commands.push_back(std::move(child));
    subcommands.push_back(index);
    m_spec_dirty = true;
    return index;
}

void RegistryImpl::addCommandAlias(CommandIndex cmd_index, std::string_view alias)
{
    m_spec_dirty = true;
    if (cmd_index == k_root_command_index) {
        this->recordRegistrationError(cmd_index, ParseError {
            .m_code = make_error_code(errc::invalid_spec),
            .m_message = "cannot add alias to root command",
            .m_token = std::string {alias},
        });
        return;
    }
    if (alias.empty() or contains_ascii_space(alias)) {
        this->recordRegistrationError(cmd_index, ParseError {
            .m_code = make_error_code(errc::invalid_spec),
            .m_message = std::format("invalid command alias '{}'", alias),
            .m_token = std::string {alias},
        });
        return;
    }
    this->getCommandNode(cmd_index).m_aliases.emplace_back(alias);
}

OptionIndex RegistryImpl::addFlagNode(CommandIndex cmd_index, std::string_view names, bool * target_p, std::string_view description)
{
    auto parsed = parse_name_spec(names, false, *m_resource_p);
    std::optional<ParseError> pending_error {};
    if (not parsed and not m_registration_error.has_value()) {
        ParseError err = std::move(parsed.error());
        if (err.m_command_path.empty()) { err.m_command_path = this->buildCommandPath(cmd_index); }
        pending_error = std::move(err);
    }

    OptionNode opt {m_resource_p};
    opt.m_kind = CommandOptionKind::eFlag;
    opt.m_description.assign(description);
    opt.m_target_p = target_p;
    if (parsed) { opt.m_names = std::move(*parsed); }

    auto & options = this->getCommandNode(cmd_index).m_options;
    options.reserve(options.size() + 1u);
    if (target_p != nullptr) { opt.m_reset_slot_uh = allocate_reset_slot(*m_resource_p, *target_p); }

    const OptionIndex index {static_cast<std::uint32_t>(m_options.size())};
    m_options.push_back(std::move(opt));
    options.push_back(index);
    if (pending_error.has_value()) { m_registration_error = std::move(*pending_error); }
    m_spec_dirty = true;
    return index;
}

OptionIndex RegistryImpl::addBoundOptionNode(CommandIndex cmd_index, ValueBindingDesc && desc)
{
    const bool is_positional = (desc.m_kind == CommandOptionKind::ePositional);
    auto parsed = parse_name_spec(desc.m_names, is_positional, *m_resource_p);
    std::optional<ParseError> pending_error {};
    if (not parsed and not m_registration_error.has_value()) {
        ParseError err = std::move(parsed.error());
        if (err.m_command_path.empty()) { err.m_command_path = this->buildCommandPath(cmd_index); }
        pending_error = std::move(err);
    }

    OptionNode opt {m_resource_p};
    opt.m_kind = desc.m_kind;
    opt.m_description.assign(desc.m_description);
    opt.m_value_name.assign(desc.m_value_name);
    opt.m_default_text.assign(desc.m_default_text);
    opt.m_multi_value = desc.m_multi_value;
    if (parsed) { opt.m_names = std::move(*parsed); }

    CommandNode & cmd = this->getCommandNode(cmd_index);
    auto & target_list = cmd.m_options;
    auto * list_p = std::addressof(target_list);
    if (is_positional) { list_p = std::addressof(cmd.m_positionals); }
    list_p->reserve(list_p->size() + 1u);

    opt.m_target_p = desc.m_target_p;
    opt.m_apply_f = desc.m_apply_f;
    opt.m_reset_slot_uh = std::move(desc.m_reset_slot_uh);
    opt.m_default_slot_uh = std::move(desc.m_default_slot_uh);

    const OptionIndex index {static_cast<std::uint32_t>(m_options.size())};
    m_options.push_back(std::move(opt));
    list_p->push_back(index);
    if (pending_error.has_value()) { m_registration_error = std::move(*pending_error); }
    m_spec_dirty = true;
    return index;
}

void RegistryImpl::setCommandHelpFlag(CommandIndex cmd_index, std::string_view names, std::string_view description)
{
    m_spec_dirty = true;
    CommandNode & cmd = this->getCommandNode(cmd_index);
    if (trim_ascii_space(names).empty()) {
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

void RegistryImpl::disableCommandHelpFlag(CommandIndex cmd_index) noexcept
{
    m_spec_dirty = true;
    CommandNode & cmd = this->getCommandNode(cmd_index);
    cmd.m_help_flag_names.clear();
    cmd.m_help_flag_description.clear();
}

std::string RegistryImpl::buildCommandPath(CommandIndex cmd_index) const
{
    std::array<std::byte, 512> stack_buf {};
    std::pmr::monotonic_buffer_resource scratch {stack_buf.data(), stack_buf.size(), std::pmr::get_default_resource()};
    std::pmr::vector<std::string_view> segments {std::addressof(scratch)};

    for (std::optional<CommandIndex> idx = cmd_index; idx.has_value(); idx = this->getCommandNode(*idx).m_parent_index) {
        const std::pmr::string & name = this->getCommandNode(*idx).m_name;
        if (not name.empty()) { segments.push_back(name); }
    }

    std::string path;
    for (const char ch : segments | stdv::reverse | stdv::join_with(' ')) { path.push_back(ch); }
    return path;
}

std::optional<CommandIndex> RegistryImpl::findSubcommandIndex(CommandIndex cmd_index, std::string_view name) const noexcept
{
    for (const CommandIndex sub_idx : this->getCommandNode(cmd_index).m_subcommands) {
        const CommandNode & sub = this->getCommandNode(sub_idx);
        if (sub.m_name == name or stdr::contains(sub.m_aliases, name)) { return sub_idx; }
    }
    return std::nullopt;
}

std::optional<OptionIndex> RegistryImpl::findOptionIndex(CommandIndex cmd_index, std::string_view name) const noexcept
{
    for (const OptionIndex opt_idx : this->getCommandNode(cmd_index).m_options) {
        if (this->getOptionNode(opt_idx).matchesName(name)) { return opt_idx; }
    }
    return std::nullopt;
}

std::optional<OptionIndex> RegistryImpl::findPositionalIndex(CommandIndex cmd_index, std::string_view name) const noexcept
{
    for (const OptionIndex pos_idx : this->getCommandNode(cmd_index).m_positionals) {
        if (this->getOptionNode(pos_idx).matchesName(name)) { return pos_idx; }
    }
    return std::nullopt;
}

bool RegistryImpl::matchesHelpFlag(CommandIndex cmd_index, std::string_view name) const noexcept
{ return stdr::contains(this->getCommandNode(cmd_index).m_help_flag_names, name); }

bool RegistryImpl::acceptsCompletionArguments(CommandIndex cmd_index) const noexcept
{
    const CommandNode & cmd = this->getCommandNode(cmd_index);
    return not cmd.m_options.empty() or not cmd.m_positionals.empty() or not cmd.m_subcommands.empty();
}

void RegistryImpl::collectOptionNames(CommandIndex cmd_index, std::pmr::vector<std::string_view> & out) const
{
    const CommandNode & cmd = this->getCommandNode(cmd_index);
    for (const std::pmr::string & name : cmd.m_help_flag_names) { out.emplace_back(name); }
    for (const OptionIndex opt_idx : cmd.m_options) {
        for (const std::pmr::string & name : this->getOptionNode(opt_idx).m_names) { out.emplace_back(name); }
    }
}

void RegistryImpl::collectCommandNames(CommandIndex cmd_index, std::pmr::vector<std::string_view> & out) const
{
    for (const CommandIndex sub_idx : this->getCommandNode(cmd_index).m_subcommands) {
        const CommandNode & sub = this->getCommandNode(sub_idx);
        out.emplace_back(sub.m_name);
        for (const std::pmr::string & alias : sub.m_aliases) { out.emplace_back(alias); }
    }
}

void RegistryImpl::recordRegistrationError(CommandIndex cmd_index, ParseError error)
{
    if (m_registration_error.has_value()) { return; }
    if (error.m_command_path.empty()) { error.m_command_path = this->buildCommandPath(cmd_index); }
    m_registration_error = std::move(error);
}

const std::optional<ParseError> & RegistryImpl::ensureSpecValid()
{
    if (not m_spec_dirty) { return m_cached_spec_error; }

    if (m_registration_error.has_value()) {
        m_cached_spec_error = m_registration_error;
        m_spec_dirty = false;
        return m_cached_spec_error;
    }

    std::array<std::byte, 2048> stack_buf {};
    std::pmr::monotonic_buffer_resource scratch {stack_buf.data(), stack_buf.size(), m_resource_p};
    m_cached_spec_error = this->validateCommandRecursive(k_root_command_index, scratch);
    m_spec_dirty = false;
    return m_cached_spec_error;
}

std::optional<ParseError> RegistryImpl::validateSpecConst(std::pmr::memory_resource & scratch) const
{
    if (not m_spec_dirty) { return m_cached_spec_error; }
    if (m_registration_error.has_value()) { return m_registration_error; }
    return this->validateCommandRecursive(k_root_command_index, scratch);
}

std::optional<ParseError> RegistryImpl::validateCommandRecursive(CommandIndex cmd_index, std::pmr::memory_resource & scratch) const
{
    const CommandNode & cmd = this->getCommandNode(cmd_index);
    if (cmd.m_parent_index.has_value() and (cmd.m_name.empty() or contains_ascii_space(cmd.m_name))) {
        return ParseError {
            .m_code = make_error_code(errc::invalid_spec),
            .m_message = std::format("invalid subcommand name '{}'", cmd.m_name),
            .m_command_path = this->buildCommandPath(cmd_index),
            .m_token = std::string {cmd.m_name},
        };
    }

    std::pmr::vector<std::string_view> seen {std::addressof(scratch)};
    for (const std::pmr::string & help_name : cmd.m_help_flag_names) { seen.emplace_back(help_name); }

    for (const OptionIndex opt_idx : cmd.m_options) {
        const OptionNode & opt = this->getOptionNode(opt_idx);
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
        const OptionNode & pos = this->getOptionNode(cmd.m_positionals[i]);
        const bool is_last = (i + 1u == pos_count);
        if (pos.m_multi_value and pos.m_rest_of_line) {
            return ParseError {
                .m_code = make_error_code(errc::invalid_spec),
                .m_message = "setRestOfLine(true) cannot be combined with a variadic positional argument",
                .m_command_path = this->buildCommandPath(cmd_index),
                .m_token = std::string {pos.getPrimaryName()},
            };
        }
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
    for (const CommandIndex sub_idx : cmd.m_subcommands) {
        if (auto err = this->validateCommandRecursive(sub_idx, scratch)) { return err; }
        const CommandNode & sub = this->getCommandNode(sub_idx);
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

void RegistryImpl::resetAllState()
{
    for (CommandNode & cmd : m_commands) { cmd.m_matched = false; }
    for (OptionNode & opt : m_options) { opt.reset(); }
}

} // namespace details

namespace utils {

void unique_handle_traits<cli::details::RegistryImpl *>::destroy(cli::details::RegistryImpl * impl_p) noexcept
{
    std::pmr::memory_resource * resource_p = impl_p->m_resource_p;
    std::pmr::polymorphic_allocator<cli::details::RegistryImpl> alloc {resource_p};
    alloc.delete_object(impl_p);
}

} // namespace utils

} // namespace lcf::cli
