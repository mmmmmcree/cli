#include "internal/completer.h"

#include <cli/config/defaults.h>

#include "internal/RegistryImpl.h"
#include "internal/tokenizer.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <memory>
#include <memory_resource>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace lcf::cli::details {

namespace stdr = std::ranges;

namespace {

struct WalkState
{
    explicit WalkState(CommandIndex root_index, std::pmr::memory_resource & scratch) noexcept :
        m_cmd_index(root_index), m_used_options(std::addressof(scratch)) {}

    CommandIndex m_cmd_index = k_root_command_index;
    std::optional<OptionIndex> m_pending_opt_index {};
    std::size_t m_pos_index = 0;
    bool m_end_of_options = false;
    std::pmr::vector<OptionIndex> m_used_options;
};

void walk_completed_token(const RegistryImpl & registry, const PmrToken & tok, WalkState & state)
{
    if (state.m_pending_opt_index.has_value()) {
        state.m_pending_opt_index.reset();
        return;
    }

    const std::string_view text = tok.m_text;
    const CommandNode & cmd = registry.getCommandNode(state.m_cmd_index);

    if (not state.m_end_of_options and tok.m_raw_starts_with_dash) {
        if (text == "--" and not tok.m_quoted) {
            state.m_end_of_options = true;
            return;
        }
        if (text.starts_with("--") and text.size() > 2u) {
            const std::size_t eq_pos = text.find('=');
            std::string_view name = text;
            if (eq_pos != std::string_view::npos) { name = text.substr(0u, eq_pos); }
            const std::optional<OptionIndex> opt_idx = registry.findOptionIndex(state.m_cmd_index, name);
            if (opt_idx.has_value()) {
                state.m_used_options.push_back(*opt_idx);
                if (eq_pos == std::string_view::npos and registry.getOptionNode(*opt_idx).m_kind == CommandOptionKind::eValue) {
                    state.m_pending_opt_index = *opt_idx;
                }
            }
            return;
        }
        if (text.size() >= 2u) {
            const std::array<char, 2> first_buf {'-', text[1]};
            const std::string_view first_short {first_buf.data(), first_buf.size()};
            const bool known = registry.matchesHelpFlag(state.m_cmd_index, first_short)
                or registry.findOptionIndex(state.m_cmd_index, first_short).has_value();
            if (known or not is_negative_number(text) or state.m_pos_index >= cmd.m_positionals.size()) {
                for (std::size_t j = 1u; j < text.size(); ++j) {
                    const std::array<char, 2> short_buf {'-', text[j]};
                    const std::optional<OptionIndex> opt_idx =
                        registry.findOptionIndex(state.m_cmd_index, std::string_view {short_buf.data(), 2u});
                    if (not opt_idx.has_value()) { continue; }
                    state.m_used_options.push_back(*opt_idx);
                    if (registry.getOptionNode(*opt_idx).m_kind == CommandOptionKind::eValue) {
                        if (j + 1u == text.size()) { state.m_pending_opt_index = *opt_idx; }
                        return;
                    }
                }
                return;
            }
        }
    }

    if (not state.m_end_of_options and state.m_pos_index == 0u) {
        if (const std::optional<CommandIndex> sub_idx = registry.findSubcommandIndex(state.m_cmd_index, text); sub_idx.has_value()) {
            state.m_cmd_index = *sub_idx;
            state.m_pos_index = 0u;
            state.m_used_options.clear();
            return;
        }
    }

    if (state.m_pos_index < cmd.m_positionals.size()) {
        const OptionNode & pos = registry.getOptionNode(cmd.m_positionals[state.m_pos_index]);
        state.m_pos_index += static_cast<std::size_t>(not pos.m_multi_value and not pos.m_rest_of_line);
    }
}

void append_option_name_candidates(
    const RegistryImpl & registry,
    const WalkState & state,
    std::string_view active,
    std::size_t replace_begin,
    std::size_t replace_end,
    std::vector<CompletionCandidate> & out)
{
    const CommandNode & cmd = registry.getCommandNode(state.m_cmd_index);
    auto push_names = [&](const std::pmr::vector<std::pmr::string> & names, std::string_view desc) {
        for (const std::pmr::string & name : names) {
            if (not name.starts_with(active)) { continue; }
            out.push_back(CompletionCandidate {
                .m_replace_begin = replace_begin,
                .m_replace_end = replace_end,
                .m_insert_text = std::string {name},
                .m_label = std::string {name},
                .m_description = std::string {desc},
                .m_kind = CompletionKind::eOption,
            });
        }
    };

    for (const OptionIndex opt_idx : cmd.m_options) {
        const OptionNode & opt = registry.getOptionNode(opt_idx);
        const bool already_used = not opt.m_multi_value and opt.m_kind == CommandOptionKind::eValue
            and stdr::contains(state.m_used_options, opt_idx);
        if (already_used) { continue; }
        push_names(opt.m_names, opt.m_description);
    }
    if (not cmd.m_help_flag_names.empty()) { push_names(cmd.m_help_flag_names, cmd.m_help_flag_description); }
}

void append_subcommand_candidates(
    const RegistryImpl & registry,
    CommandIndex cmd_index,
    std::string_view active,
    std::size_t replace_begin,
    std::size_t replace_end,
    std::vector<CompletionCandidate> & out)
{
    const CommandNode & cmd = registry.getCommandNode(cmd_index);
    auto push_name = [&](CommandIndex sub_idx, std::string_view name, std::string_view desc) {
        if (not name.starts_with(active)) { return; }
        std::string insert_text {name};
        if (registry.acceptsCompletionArguments(sub_idx)) { insert_text.push_back(' '); }
        out.push_back(CompletionCandidate {
            .m_replace_begin = replace_begin,
            .m_replace_end = replace_end,
            .m_insert_text = std::move(insert_text),
            .m_label = std::string {name},
            .m_description = std::string {desc},
            .m_kind = CompletionKind::eCommand,
        });
    };

    for (const CommandIndex sub_idx : cmd.m_subcommands) {
        const CommandNode & sub = registry.getCommandNode(sub_idx);
        push_name(sub_idx, sub.m_name, sub.m_description);
    }
    for (const CommandIndex sub_idx : cmd.m_subcommands) {
        const CommandNode & sub = registry.getCommandNode(sub_idx);
        for (const std::pmr::string & alias : sub.m_aliases) { push_name(sub_idx, alias, sub.m_description); }
    }
}

void populate_inline_hint(std::string_view line, std::size_t cursor, CompletionResult & result)
{
    if (cursor != line.size() or result.m_candidates.empty()) { return; }
    const CompletionCandidate & top = result.m_candidates.front();
    if (top.m_replace_begin > top.m_replace_end or top.m_replace_end > line.size()) { return; }
    const std::string_view typed = line.substr(top.m_replace_begin, top.m_replace_end - top.m_replace_begin);
    if (top.m_insert_text.size() > typed.size() and top.m_insert_text.starts_with(typed)) {
        result.m_inline_hint.assign(top.m_insert_text.substr(typed.size()));
    }
}

} // namespace

CompletionResult complete_command(
    const RegistryImpl & registry, CommandIndex root_index, std::string_view line, std::size_t cursor_byte_offset)
{
    std::array<std::byte, config::k_default_scratch_bytes> stack_buf {};
    std::pmr::monotonic_buffer_resource scratch {stack_buf.data(), stack_buf.size(), std::addressof(registry.getMemoryResource())};

    const std::size_t cursor = std::min(cursor_byte_offset, line.size());
    const PrefixScan scan = scan_prefix_for_completion(line, cursor, scratch);

    WalkState state {root_index, scratch};
    for (const PmrToken & tok : scan.m_completed) { walk_completed_token(registry, tok, state); }

    CompletionResult result {};
    const std::string_view active = scan.m_active_text;
    const std::size_t begin = scan.m_active_begin;
    const std::size_t end = scan.m_active_end;

    if (state.m_pending_opt_index.has_value()) {
        registry.getOptionNode(*state.m_pending_opt_index).collectCompletions(active, begin, end, CompletionKind::eValue, result.m_candidates);
        populate_inline_hint(line, cursor, result);
        return result;
    }

    if (not state.m_end_of_options and active.starts_with("--")) {
        if (const std::size_t eq_pos = active.find('='); eq_pos != std::string_view::npos) {
            const std::optional<OptionIndex> opt_idx = registry.findOptionIndex(state.m_cmd_index, active.substr(0u, eq_pos));
            if (opt_idx.has_value() and registry.getOptionNode(*opt_idx).m_kind == CommandOptionKind::eValue) {
                const std::string_view raw_token = line.substr(begin, end - begin);
                const std::size_t raw_eq = raw_token.find('=');
                std::size_t val_begin = begin;
                if (raw_eq != std::string_view::npos) { val_begin = begin + raw_eq + 1u; }
                registry.getOptionNode(*opt_idx).collectCompletions(
                    active.substr(eq_pos + 1u), val_begin, end, CompletionKind::eValue, result.m_candidates);
            }
            populate_inline_hint(line, cursor, result);
            return result;
        }
    }

    if (not state.m_end_of_options and active.starts_with('-')) {
        append_option_name_candidates(registry, state, active, begin, end, result.m_candidates);
        populate_inline_hint(line, cursor, result);
        return result;
    }

    const CommandNode & cmd = registry.getCommandNode(state.m_cmd_index);
    if (not state.m_end_of_options and state.m_pos_index == 0u and not cmd.m_subcommands.empty()) {
        append_subcommand_candidates(registry, state.m_cmd_index, active, begin, end, result.m_candidates);
    }
    if (state.m_pos_index < cmd.m_positionals.size()) {
        registry.getOptionNode(cmd.m_positionals[state.m_pos_index]).collectCompletions(
            active, begin, end, CompletionKind::ePositional, result.m_candidates);
    }

    populate_inline_hint(line, cursor, result);
    return result;
}

} // namespace lcf::cli::details
