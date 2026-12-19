#include "internal/help_formatter.h"

#include <cli/config/defaults.h>

#include "internal/RegistryImpl.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <format>
#include <iterator>
#include <memory>
#include <memory_resource>
#include <ranges>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace lcf::cli::details {

namespace stdv = std::views;

namespace {

constexpr std::size_t k_min_help_column_width = 20u;
constexpr std::size_t k_max_help_column_width = 36u;

struct HelpRow
{
    std::pmr::string m_left;
    std::pmr::string m_right;
};

std::pmr::string join_strings(std::span<const std::pmr::string> items, std::pmr::memory_resource & scratch)
{
    std::pmr::string out {std::addressof(scratch)};
    for (const char ch : items | stdv::join_with(std::string_view {", "})) { out.push_back(ch); }
    return out;
}

std::pmr::string format_option_label(
    std::span<const std::pmr::string> names,
    CommandOptionKind kind,
    std::string_view value_name,
    std::pmr::memory_resource & scratch)
{
    std::pmr::string label = join_strings(names, scratch);
    if (kind != CommandOptionKind::eFlag and not value_name.empty()) { std::format_to(std::back_inserter(label), " <{}>", value_name); }
    return label;
}

std::pmr::string format_option_details(const OptionNode & opt, std::pmr::memory_resource & scratch)
{
    std::pmr::string out {opt.m_description, std::addressof(scratch)};
    auto append_tag = [&](std::string_view tag) {
        if (tag.empty()) { return; }
        if (not out.empty()) { out.push_back(' '); }
        out.append(tag);
    };

    if (opt.m_required) { append_tag("[required]"); }

    if (not opt.m_choices.empty()) {
        std::pmr::string choices_str {"(choices: ", std::addressof(scratch)};
        bool first = true;
        for (const ChoiceEntry & entry : opt.m_choices) {
            if (not first) { choices_str.append(", "); }
            first = false;
            choices_str.append(entry.m_value);
            if (not entry.m_description.empty()) {
                choices_str.append(": ");
                choices_str.append(entry.m_description);
            }
        }
        choices_str.push_back(')');
        append_tag(choices_str);
    }

    if (not opt.m_default_text.empty()) {
        if (not out.empty()) { out.push_back(' '); }
        std::format_to(std::back_inserter(out), "[default: {}]", opt.m_default_text);
    }
    return out;
}

void append_section(std::string & out, std::string_view heading, std::span<const HelpRow> rows)
{
    if (rows.empty()) { return; }

    std::size_t max_left = 0u;
    for (const HelpRow & row : rows) { max_left = std::max(max_left, row.m_left.size()); }
    const std::size_t col_width = std::clamp(max_left + 2u, k_min_help_column_width, k_max_help_column_width);

    std::format_to(std::back_inserter(out), "\n{}:\n", heading);
    for (const HelpRow & row : rows) {
        out.append("  ");
        out.append(row.m_left);
        if (not row.m_right.empty()) {
            if (row.m_left.size() + 2u <= col_width) {
                out.append(col_width - row.m_left.size(), ' ');
            } else {
                out.push_back('\n');
                out.append(col_width + 2u, ' ');
            }
            out.append(row.m_right);
        }
        out.push_back('\n');
    }
}

} // namespace

std::string format_command_help(const RegistryImpl & registry, CommandIndex cmd_index)
{
    std::array<std::byte, config::k_default_scratch_bytes> stack_buf {};
    std::pmr::monotonic_buffer_resource scratch {stack_buf.data(), stack_buf.size(), std::addressof(registry.getMemoryResource())};

    const CommandNode & cmd = registry.getCommandNode(cmd_index);
    std::string out = "Usage:";
    if (const std::string path = registry.buildCommandPath(cmd_index); not path.empty()) { std::format_to(std::back_inserter(out), " {}", path); }
    if (not cmd.m_options.empty() or not cmd.m_help_flag_names.empty()) { out.append(" [OPTIONS]"); }
    for (const OptionIndex pos_idx : cmd.m_positionals) {
        const OptionNode & pos = registry.getOptionNode(pos_idx);
        std::string_view ellipsis {};
        if (pos.m_multi_value or pos.m_rest_of_line) { ellipsis = "..."; }
        if (pos.m_required) { std::format_to(std::back_inserter(out), " <{}{}>", pos.getPrimaryName(), ellipsis); }
        else { std::format_to(std::back_inserter(out), " [{}{}]", pos.getPrimaryName(), ellipsis); }
    }
    if (not cmd.m_subcommands.empty()) {
        if (cmd.m_require_subcommand) { out.append(" <COMMAND>"); }
        else { out.append(" [COMMAND]"); }
    }
    out.push_back('\n');

    if (not cmd.m_description.empty()) { std::format_to(std::back_inserter(out), "\n{}\n", cmd.m_description); }

    std::pmr::vector<HelpRow> rows {std::addressof(scratch)};
    rows.reserve(cmd.m_subcommands.size());
    for (const CommandIndex sub_idx : cmd.m_subcommands) {
        const CommandNode & sub = registry.getCommandNode(sub_idx);
        std::pmr::string names {sub.m_name, std::addressof(scratch)};
        for (const std::pmr::string & alias : sub.m_aliases) {
            names.append(", ");
            names.append(alias);
        }
        rows.push_back(HelpRow {.m_left = std::move(names), .m_right = std::pmr::string {sub.m_description, std::addressof(scratch)}});
    }
    append_section(out, "Commands", rows);

    rows.clear();
    for (const OptionIndex pos_idx : cmd.m_positionals) {
        const OptionNode & pos = registry.getOptionNode(pos_idx);
        std::pmr::string left {pos.getPrimaryName(), std::addressof(scratch)};
        if (not pos.m_value_name.empty()) { std::format_to(std::back_inserter(left), " <{}>", pos.m_value_name); }
        rows.push_back(HelpRow {.m_left = std::move(left), .m_right = format_option_details(pos, scratch)});
    }
    append_section(out, "Arguments", rows);

    rows.clear();
    if (not cmd.m_help_flag_names.empty()) {
        rows.push_back(HelpRow {
            .m_left = format_option_label(cmd.m_help_flag_names, CommandOptionKind::eFlag, {}, scratch),
            .m_right = std::pmr::string {cmd.m_help_flag_description, std::addressof(scratch)},
        });
    }
    for (const OptionIndex opt_idx : cmd.m_options) {
        const OptionNode & opt = registry.getOptionNode(opt_idx);
        rows.push_back(HelpRow {
            .m_left = format_option_label(opt.m_names, opt.m_kind, opt.m_value_name, scratch),
            .m_right = format_option_details(opt, scratch),
        });
    }
    append_section(out, "Options", rows);
    return out;
}

} // namespace lcf::cli::details
