#include "internal/parser.h"

#include <cli/config/defaults.h>
#include <cli/error.h>

#include "internal/RegistryImpl.h"
#include "internal/edit_distance.h"
#include "internal/help_formatter.h"
#include "internal/tokenizer.h"

#include <array>
#include <cstddef>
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
#include <variant>
#include <vector>

namespace lcf::cli::details {

namespace stdv = std::views;

namespace {

struct SourceToken
{
    std::string_view m_text {};
    std::size_t m_offset = 0;
    bool m_quoted = false;
    bool m_raw_starts_with_dash = false;
};

struct ContinueStep {};
using StepOutcome = std::variant<ContinueStep, ParseResult, ParseError>;

class ArgvSource
{
public:
    ArgvSource(std::span<const std::string_view> args, std::pmr::memory_resource & scratch) noexcept :
        m_args(args), m_joined_buffer(std::addressof(scratch)) {}

    static constexpr bool k_tracks_byte_offsets = false;

    std::size_t endOffset() const noexcept { return m_args.size(); }

    std::optional<std::pair<std::string_view, std::size_t>> tryConsumeRestEarly(bool) { return std::nullopt; }

    std::expected<std::optional<SourceToken>, ParseError> nextToken()
    {
        if (m_index >= m_args.size()) { return std::nullopt; }
        const std::size_t arg_index = m_index++;
        const std::string_view text = m_args[arg_index];
        return SourceToken {
            .m_text = text,
            .m_offset = arg_index,
            .m_quoted = false,
            .m_raw_starts_with_dash = text.starts_with('-'),
        };
    }

    std::string_view consumeRestIncludingCurrent(const SourceToken & current)
    {
        m_joined_buffer.clear();
        for (const char ch : m_args.subspan(current.m_offset) | stdv::join_with(' ')) { m_joined_buffer.push_back(ch); }
        m_index = m_args.size();
        return m_joined_buffer;
    }
private:
    std::span<const std::string_view> m_args {};
    std::pmr::string m_joined_buffer;
    std::size_t m_index = 0;
};

class LineSource
{
public:
    LineSource(std::string_view line, std::pmr::memory_resource & scratch) noexcept :
        m_scanner(line, scratch), m_last_token(std::addressof(scratch)) {}

    static constexpr bool k_tracks_byte_offsets = true;

    std::size_t endOffset() const noexcept { return m_scanner.getLine().size(); }

    std::optional<std::pair<std::string_view, std::size_t>> tryConsumeRestEarly(bool end_of_options) noexcept
    {
        const std::size_t start_offset = m_scanner.skipWhitespace();
        const std::string_view line = m_scanner.getLine();
        if (start_offset >= line.size()) { return std::nullopt; }
        if (not end_of_options and line[start_offset] == '-') { return std::nullopt; }
        return std::pair {line.substr(start_offset), start_offset};
    }

    std::expected<std::optional<SourceToken>, ParseError> nextToken()
    {
        auto next = m_scanner.nextStrictToken();
        if (not next) { return std::unexpected(std::move(next.error())); }
        if (not next->has_value()) { return std::nullopt; }
        m_last_token = std::move(**next);
        return SourceToken {
            .m_text = m_last_token.m_text,
            .m_offset = m_last_token.m_begin,
            .m_quoted = m_last_token.m_quoted,
            .m_raw_starts_with_dash = m_last_token.m_raw_starts_with_dash,
        };
    }

    std::string_view consumeRestIncludingCurrent(const SourceToken & current) const noexcept
    {
        return m_scanner.getLine().substr(current.m_offset);
    }
private:
    LineScanner m_scanner;
    PmrToken m_last_token;
};

template <typename TokenSource>
class ParserEngine
{
public:
    ParserEngine(
        const RegistryImpl & registry,
        RegistryImpl * mutating_registry_p,
        TokenSource & source,
        std::pmr::memory_resource & scratch,
        ContextRef context = {}) :
        m_registry(registry),
        m_mutating_registry_p(mutating_registry_p),
        m_source(source),
        m_scratch(scratch),
        m_context(context),
        m_chain(std::addressof(scratch)) {}

    std::expected<ParseResult, ParseError> run()
    {
        if (m_mutating_registry_p != nullptr) {
            if (const auto & spec_err = m_mutating_registry_p->ensureSpecValid(); spec_err.has_value()) {
                return std::unexpected(*spec_err);
            }
            m_mutating_registry_p->resetAllState();
            m_mutating_registry_p->getCommandNode(k_root_command_index).m_matched = true;
        } else {
            if (const auto spec_err = m_registry.validateSpecConst(m_scratch); spec_err.has_value()) {
                return std::unexpected(*spec_err);
            }
        }
        m_chain.push_back(k_root_command_index);

        while (true) {
            const auto early = this->tryCaptureRestEarly();
            if (not early) { return std::unexpected(early.error()); }
            if (*early) { break; }

            auto next = m_source.nextToken();
            if (not next) { return std::unexpected(this->attachPath(std::move(next.error()))); }
            if (not next->has_value()) { break; }

            auto outcome = this->processToken(**next);
            if (auto * help_p = std::get_if<ParseResult>(&outcome)) { return std::move(*help_p); }
            if (auto * err_p = std::get_if<ParseError>(&outcome)) { return std::unexpected(std::move(*err_p)); }
            if (m_finished) { break; }
        }

        return this->finalize();
    }
private:
    ParseError attachPath(ParseError err) const
    {
        err.m_command_path = m_registry.buildCommandPath(m_current_command);
        return err;
    }

    ParseError makeUnknownError(errc code, std::string_view kind, std::string_view token, std::size_t offset) const
    {
        std::pmr::vector<std::string_view> candidates {std::addressof(m_scratch)};
        if (code == errc::unknown_option) { m_registry.collectOptionNames(m_current_command, candidates); }
        else { m_registry.collectCommandNames(m_current_command, candidates); }

        std::string message = std::format("unknown {} '{}'", kind, token);
        if (const auto suggestion = find_closest_match(token, candidates, m_scratch)) {
            message += std::format(" (did you mean '{}'?)", *suggestion);
        }
        return ParseError {
            .m_code = make_error_code(code),
            .m_message = std::move(message),
            .m_command_path = m_registry.buildCommandPath(m_current_command),
            .m_token = std::string {token},
            .m_token_offset = offset,
        };
    }

    ParseResult makeHelpResult()
    {
        return ParseResult {
            .m_matched_command = RegistryImpl::make_command_view(m_registry, m_current_command),
            .m_help_requested = true,
            .m_help_text = format_command_help(m_registry, m_current_command),
            .m_matched_chain = std::vector<CommandIndex> {m_chain.begin(), m_chain.end()},
            .m_matched_options = std::move(m_matched_options),
        };
    }

    ParsedOptionEntry & getOrCreateEntry(OptionIndex opt_idx)
    {
        for (ParsedOptionEntry & entry : m_matched_options) {
            if (entry.m_index == opt_idx) { return entry; }
        }
        m_matched_options.push_back(ParsedOptionEntry {.m_index = opt_idx});
        return m_matched_options.back();
    }

    std::size_t getEntryCount(OptionIndex opt_idx) const noexcept
    {
        for (const ParsedOptionEntry & entry : m_matched_options) {
            if (entry.m_index == opt_idx) { return entry.m_count; }
        }
        return 0u;
    }

    std::optional<OptionIndex> activePositionalIndex() const noexcept
    {
        const auto & positionals = m_registry.getCommandNode(m_current_command).m_positionals;
        if (m_positional_index >= positionals.size()) { return std::nullopt; }
        return positionals[m_positional_index];
    }

    void applyFlag(OptionIndex opt_idx)
    {
        if (m_mutating_registry_p != nullptr) {
            m_mutating_registry_p->getOptionNode(opt_idx).applyFlag();
        }
        ParsedOptionEntry & entry = this->getOrCreateEntry(opt_idx);
        ++entry.m_count;
    }

    std::optional<ParseError> applyOptionValue(OptionIndex opt_idx, std::string_view value, std::size_t offset)
    {
        std::expected<void, ParseError> apply_result {};
        if (m_mutating_registry_p != nullptr) {
            apply_result = m_mutating_registry_p->getOptionNode(opt_idx).applyValue(value);
        } else {
            apply_result = m_registry.getOptionNode(opt_idx).validateValue(value);
        }
        if (not apply_result) {
            ParseError err = std::move(apply_result.error());
            err.m_command_path = m_registry.buildCommandPath(m_current_command);
            err.m_token.assign(value);
            err.m_token_offset = offset;
            return err;
        }
        ParsedOptionEntry & entry = this->getOrCreateEntry(opt_idx);
        ++entry.m_count;
        entry.m_raw_values.emplace_back(value);
        return std::nullopt;
    }

    std::expected<bool, ParseError> tryCaptureRestEarly()
    {
        const std::optional<OptionIndex> pos_idx = this->activePositionalIndex();
        if (not pos_idx.has_value() or not m_registry.getOptionNode(*pos_idx).m_rest_of_line) { return false; }
        const CommandNode & cmd = m_registry.getCommandNode(m_current_command);
        const bool subcmd_slot_open = not m_end_of_options and m_positional_index == 0u and not cmd.m_subcommands.empty();
        if (subcmd_slot_open) { return false; }

        const auto rest = m_source.tryConsumeRestEarly(m_end_of_options);
        if (not rest) { return false; }
        if (auto err = this->applyOptionValue(*pos_idx, rest->first, rest->second)) {
            return std::unexpected(std::move(*err));
        }
        return true;
    }

    StepOutcome processToken(const SourceToken & token)
    {
        if (not m_end_of_options and token.m_raw_starts_with_dash) {
            if (token.m_text == "--" and not token.m_quoted) {
                m_end_of_options = true;
                return ContinueStep {};
            }
            if (token.m_text.starts_with("--") and token.m_text.size() > 2u) { return this->processLongOption(token); }
            if (token.m_text.size() >= 2u and not this->shouldTreatAsNegativePositional(token.m_text)) {
                return this->processShortOption(token);
            }
        }

        if (this->tryEnterSubcommand(token)) { return ContinueStep {}; }
        if (this->isUnknownSubcommandPosition()) { return this->makeUnknownError(errc::unknown_command, "command", token.m_text, token.m_offset); }
        return this->processPositional(token);
    }

    bool shouldTreatAsNegativePositional(std::string_view text) const noexcept
    {
        if (not this->activePositionalIndex().has_value() or not is_negative_number(text)) { return false; }
        const std::array<char, 2> short_buf {'-', text[1]};
        const std::string_view short_name {short_buf.data(), short_buf.size()};
        return not m_registry.matchesHelpFlag(m_current_command, short_name)
            and not m_registry.findOptionIndex(m_current_command, short_name).has_value();
    }

    bool tryEnterSubcommand(const SourceToken & token) noexcept
    {
        if (m_end_of_options or m_positional_index != 0u) { return false; }
        const std::optional<CommandIndex> sub_idx = m_registry.findSubcommandIndex(m_current_command, token.m_text);
        if (not sub_idx.has_value()) { return false; }
        if (m_mutating_registry_p != nullptr) {
            m_mutating_registry_p->getCommandNode(*sub_idx).m_matched = true;
        }
        m_current_command = *sub_idx;
        m_chain.push_back(*sub_idx);
        return true;
    }

    bool isUnknownSubcommandPosition() const noexcept
    {
        const CommandNode & cmd = m_registry.getCommandNode(m_current_command);
        return not m_end_of_options and m_positional_index == 0u and not cmd.m_subcommands.empty() and cmd.m_positionals.empty();
    }

    StepOutcome processLongOption(const SourceToken & token)
    {
        const std::size_t equals_offset = token.m_text.find('=');
        const bool has_inline = (equals_offset != std::string_view::npos);
        const std::string_view opt_name = token.m_text.substr(0u, equals_offset);

        if (m_registry.matchesHelpFlag(m_current_command, opt_name)) {
            if (has_inline) { return this->makeUnexpectedValueError("option", opt_name, token.m_text, token.m_offset); }
            return this->makeHelpResult();
        }

        const std::optional<OptionIndex> opt_idx = m_registry.findOptionIndex(m_current_command, opt_name);
        if (not opt_idx.has_value()) { return this->makeUnknownError(errc::unknown_option, "option", opt_name, token.m_offset); }

        const OptionNode & opt = m_registry.getOptionNode(*opt_idx);
        if (opt.m_kind == ECommandOptionKind::Flag) {
            if (has_inline) { return this->makeUnexpectedValueError("flag", opt_name, token.m_text, token.m_offset); }
            this->applyFlag(*opt_idx);
            return ContinueStep {};
        }

        if (has_inline) {
            std::size_t value_offset = token.m_offset;
            if constexpr (TokenSource::k_tracks_byte_offsets) { value_offset += equals_offset + 1u; }
            if (auto err = this->applyOptionValue(*opt_idx, token.m_text.substr(equals_offset + 1u), value_offset)) {
                return std::move(*err);
            }
            return ContinueStep {};
        }
        return this->consumeNextValueForOption(*opt_idx, opt_name, token.m_offset);
    }

    StepOutcome processShortOption(const SourceToken & token)
    {
        for (std::size_t char_index = 1u; char_index < token.m_text.size(); ++char_index) {
            const std::array<char, 2> short_buf {'-', token.m_text[char_index]};
            const std::string_view short_name {short_buf.data(), short_buf.size()};
            const bool next_is_eq = (char_index + 1u < token.m_text.size() and token.m_text[char_index + 1u] == '=');

            if (m_registry.matchesHelpFlag(m_current_command, short_name)) {
                if (next_is_eq) { return this->makeUnexpectedValueError("option", short_name, token.m_text, token.m_offset); }
                return this->makeHelpResult();
            }

            const std::optional<OptionIndex> opt_idx = m_registry.findOptionIndex(m_current_command, short_name);
            if (not opt_idx.has_value()) { return this->makeUnknownError(errc::unknown_option, "option", short_name, token.m_offset); }

            const OptionNode & opt = m_registry.getOptionNode(*opt_idx);
            if (opt.m_kind == ECommandOptionKind::Flag) {
                if (next_is_eq) { return this->makeUnexpectedValueError("flag", short_name, token.m_text, token.m_offset); }
                this->applyFlag(*opt_idx);
                continue;
            }

            if (char_index + 1u < token.m_text.size()) {
                std::size_t value_start = char_index + 1u;
                if (next_is_eq) { ++value_start; }
                const std::string_view attached = token.m_text.substr(value_start);
                std::size_t value_offset = token.m_offset;
                if constexpr (TokenSource::k_tracks_byte_offsets) { value_offset += value_start; }
                if (auto err = this->applyOptionValue(*opt_idx, attached, value_offset)) { return std::move(*err); }
                return ContinueStep {};
            }
            return this->consumeNextValueForOption(*opt_idx, short_name, token.m_offset);
        }
        return ContinueStep {};
    }

    StepOutcome consumeNextValueForOption(OptionIndex opt_idx, std::string_view opt_name, std::size_t opt_offset)
    {
        auto next = m_source.nextToken();
        if (not next) { return this->attachPath(std::move(next.error())); }
        if (not next->has_value()) {
            return ParseError {
                .m_code = make_error_code(errc::missing_option_value),
                .m_message = std::format("option '{}' requires a value", opt_name),
                .m_command_path = m_registry.buildCommandPath(m_current_command),
                .m_token = std::string {opt_name},
                .m_token_offset = opt_offset,
            };
        }
        if (auto err = this->applyOptionValue(opt_idx, (*next)->m_text, (*next)->m_offset)) { return std::move(*err); }
        return ContinueStep {};
    }

    StepOutcome processPositional(const SourceToken & token)
    {
        const std::optional<OptionIndex> pos_idx = this->activePositionalIndex();
        if (not pos_idx.has_value()) {
            return ParseError {
                .m_code = make_error_code(errc::unexpected_positional),
                .m_message = std::format("unexpected positional argument '{}'", token.m_text),
                .m_command_path = m_registry.buildCommandPath(m_current_command),
                .m_token = std::string {token.m_text},
                .m_token_offset = token.m_offset,
            };
        }

        const OptionNode & positional = m_registry.getOptionNode(*pos_idx);
        std::string_view value = token.m_text;
        if (positional.m_rest_of_line) { value = m_source.consumeRestIncludingCurrent(token); }
        if (auto err = this->applyOptionValue(*pos_idx, value, token.m_offset)) { return std::move(*err); }
        if (not positional.m_multi_value) { ++m_positional_index; }
        m_finished = positional.m_rest_of_line;
        return ContinueStep {};
    }

    ParseError makeUnexpectedValueError(
        std::string_view kind, std::string_view opt_name, std::string_view full_token, std::size_t offset) const
    {
        return ParseError {
            .m_code = make_error_code(errc::unexpected_option_value),
            .m_message = std::format("{} '{}' does not accept a value", kind, opt_name),
            .m_command_path = m_registry.buildCommandPath(m_current_command),
            .m_token = std::string {full_token},
            .m_token_offset = offset,
        };
    }

    std::expected<ParseResult, ParseError> finalize()
    {
        const std::size_t end_offset = m_source.endOffset();

        for (const CommandIndex cmd_idx : m_chain) {
            for (const OptionIndex opt_idx : m_registry.getCommandNode(cmd_idx).m_options) {
                const OptionNode & opt = m_registry.getOptionNode(opt_idx);
                if (opt.m_required and this->getEntryCount(opt_idx) == 0u) {
                    return std::unexpected(ParseError {
                        .m_code = make_error_code(errc::missing_required),
                        .m_message = std::format("missing required option '{}'", opt.getPrimaryName()),
                        .m_command_path = m_registry.buildCommandPath(cmd_idx),
                        .m_token = std::string {opt.getPrimaryName()},
                        .m_token_offset = end_offset,
                    });
                }
            }
        }

        const CommandNode & leaf = m_registry.getCommandNode(m_current_command);
        if (leaf.m_require_subcommand) {
            return std::unexpected(ParseError {
                .m_code = make_error_code(errc::missing_required),
                .m_message = "a subcommand is required",
                .m_command_path = m_registry.buildCommandPath(m_current_command),
                .m_token_offset = end_offset,
            });
        }

        for (const OptionIndex pos_idx : leaf.m_positionals) {
            const OptionNode & positional = m_registry.getOptionNode(pos_idx);
            if (positional.m_required and this->getEntryCount(pos_idx) == 0u) {
                return std::unexpected(ParseError {
                    .m_code = make_error_code(errc::missing_required),
                    .m_message = std::format("missing required positional argument '{}'", positional.getPrimaryName()),
                    .m_command_path = m_registry.buildCommandPath(m_current_command),
                    .m_token = std::string {positional.getPrimaryName()},
                    .m_token_offset = end_offset,
                });
            }
        }

        ParseResult result {
            .m_matched_command = RegistryImpl::make_command_view(m_registry, m_current_command),
            .m_help_requested = false,
            .m_help_text = {},
            .m_matched_chain = std::vector<CommandIndex> {m_chain.begin(), m_chain.end()},
            .m_matched_options = std::move(m_matched_options),
        };

        for (const CommandIndex cmd_idx : result.m_matched_chain) {
            const CommandNode & cmd = m_registry.getCommandNode(cmd_idx);
            if (not cmd.m_callback) { continue; }
            auto callback_result = cmd.m_callback(result, m_context);
            if (not callback_result) {
                return std::unexpected(ParseError {
                    .m_code = make_error_code(errc::validation_failed),
                    .m_message = std::move(callback_result.error()),
                    .m_command_path = m_registry.buildCommandPath(cmd_idx),
                    .m_token_offset = end_offset,
                });
            }
        }

        return result;
    }
private:
    const RegistryImpl & m_registry;
    RegistryImpl * m_mutating_registry_p = nullptr;
    TokenSource & m_source;
    std::pmr::memory_resource & m_scratch;
    ContextRef m_context {};
    std::pmr::vector<CommandIndex> m_chain;
    std::vector<ParsedOptionEntry> m_matched_options {};
    CommandIndex m_current_command = k_root_command_index;
    std::size_t m_positional_index = 0;
    bool m_end_of_options = false;
    bool m_finished = false;
};

template <typename Source, typename Input>
std::expected<ParseResult, ParseError> run_parser(
    const RegistryImpl & registry,
    RegistryImpl * mutating_registry_p,
    std::pmr::memory_resource & upstream,
    Input input,
    ContextRef context = {})
{
    std::array<std::byte, config::k_default_scratch_bytes> stack_buffer {};
    std::pmr::monotonic_buffer_resource scratch {stack_buffer.data(), stack_buffer.size(), std::addressof(upstream)};
    Source source {input, scratch};
    ParserEngine engine {registry, mutating_registry_p, source, scratch, context};
    return engine.run();
}

} // namespace

std::expected<ParseResult, ParseError> parse_args(RegistryImpl & registry, std::span<const std::string_view> args)
{ return run_parser<ArgvSource>(registry, std::addressof(registry), registry.getMemoryResource(), args); }

std::expected<ParseResult, ParseError> parse_line(RegistryImpl & registry, std::string_view line)
{ return run_parser<LineSource>(registry, std::addressof(registry), registry.getMemoryResource(), line); }

std::expected<ParseResult, ParseError> parse_args_const(
    const RegistryImpl & registry, std::span<const std::string_view> args, ContextRef context)
{ return run_parser<ArgvSource>(registry, nullptr, *std::pmr::get_default_resource(), args, context); }

std::expected<ParseResult, ParseError> parse_line_const(
    const RegistryImpl & registry, std::string_view line, ContextRef context)
{ return run_parser<LineSource>(registry, nullptr, *std::pmr::get_default_resource(), line, context); }

} // namespace lcf::cli::details
