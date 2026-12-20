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
        m_args(args), m_joined_buf(std::addressof(scratch)) {}

    static constexpr bool k_tracks_byte_offsets = false;

    bool atEnd() const noexcept { return m_index >= m_args.size(); }
    std::size_t endOffset() const noexcept { return m_args.size(); }

    std::optional<std::pair<std::string_view, std::size_t>> tryConsumeRestEarly(bool) { return std::nullopt; }

    std::expected<std::optional<SourceToken>, ParseError> nextToken()
    {
        if (m_index >= m_args.size()) { return std::nullopt; }
        const std::size_t idx = m_index++;
        const std::string_view text = m_args[idx];
        return SourceToken {
            .m_text = text,
            .m_offset = idx,
            .m_quoted = false,
            .m_raw_starts_with_dash = text.starts_with('-'),
        };
    }

    std::string_view consumeRestIncludingCurrent(const SourceToken & current)
    {
        m_joined_buf.clear();
        for (const char ch : m_args.subspan(current.m_offset) | stdv::join_with(' ')) { m_joined_buf.push_back(ch); }
        m_index = m_args.size();
        return m_joined_buf;
    }
private:
    std::span<const std::string_view> m_args {};
    std::pmr::string m_joined_buf;
    std::size_t m_index = 0;
};

class LineSource
{
public:
    LineSource(std::string_view line, std::pmr::memory_resource & scratch) noexcept :
        m_scanner(line, scratch), m_last_token(std::addressof(scratch)) {}

    static constexpr bool k_tracks_byte_offsets = true;

    bool atEnd() noexcept { return m_scanner.skipWhitespace() >= m_scanner.getLine().size(); }
    std::size_t endOffset() const noexcept { return m_scanner.getLine().size(); }

    std::optional<std::pair<std::string_view, std::size_t>> tryConsumeRestEarly(bool end_of_options) noexcept
    {
        const std::size_t pos = m_scanner.skipWhitespace();
        const std::string_view line = m_scanner.getLine();
        if (pos >= line.size()) { return std::nullopt; }
        if (not end_of_options and line[pos] == '-') { return std::nullopt; }
        const std::string_view rest = line.substr(pos);
        m_exhausted = true;
        return std::pair {rest, pos};
    }

    std::expected<std::optional<SourceToken>, ParseError> nextToken()
    {
        if (m_exhausted) { return std::nullopt; }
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

    std::string_view consumeRestIncludingCurrent(const SourceToken & current) noexcept
    {
        m_exhausted = true;
        return m_scanner.getLine().substr(current.m_offset);
    }
private:
    LineScanner m_scanner;
    PmrToken m_last_token;
    bool m_exhausted = false;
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

        while (not m_source.atEnd()) {
            if (auto early = this->tryCaptureRestEarly()) {
                if (auto * err_p = std::get_if<ParseError>(&*early)) { return std::unexpected(std::move(*err_p)); }
                break;
            }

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
        if (err.m_command_path.empty()) { err.m_command_path = m_registry.buildCommandPath(m_current_cmd); }
        return err;
    }

    ParseError makeUnknownError(errc code, std::string_view kind, std::string_view token, std::size_t offset) const
    {
        std::pmr::vector<std::string_view> candidates {std::addressof(m_scratch)};
        if (code == errc::unknown_option) { m_registry.collectOptionNames(m_current_cmd, candidates); }
        else { m_registry.collectCommandNames(m_current_cmd, candidates); }

        std::string message = std::format("unknown {} '{}'", kind, token);
        if (const auto suggestion = find_closest_match(token, candidates, m_scratch)) {
            message += std::format(" (did you mean '{}'?)", *suggestion);
        }
        return ParseError {
            .m_code = make_error_code(code),
            .m_message = std::move(message),
            .m_command_path = m_registry.buildCommandPath(m_current_cmd),
            .m_token = std::string {token},
            .m_token_offset = offset,
        };
    }

    ParseResult makeHelpResult()
    {
        return ParseResult {
            .m_matched_command = RegistryImpl::make_command_view(m_registry, m_current_cmd),
            .m_help_requested = true,
            .m_help_text = format_command_help(m_registry, m_current_cmd),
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
        const auto & positionals = m_registry.getCommandNode(m_current_cmd).m_positionals;
        if (m_pos_index >= positionals.size()) { return std::nullopt; }
        return positionals[m_pos_index];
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
        std::expected<void, ParseError> res {};
        if (m_mutating_registry_p != nullptr) {
            res = m_mutating_registry_p->getOptionNode(opt_idx).applyValue(value);
        } else {
            const std::size_t prior_count = this->getEntryCount(opt_idx);
            res = m_registry.getOptionNode(opt_idx).validateValue(value, prior_count == 0u);
        }
        if (res) {
            ParsedOptionEntry & entry = this->getOrCreateEntry(opt_idx);
            ++entry.m_count;
            entry.m_raw_values.emplace_back(value);
            return std::nullopt;
        }
        ParseError err = std::move(res.error());
        err.m_command_path = m_registry.buildCommandPath(m_current_cmd);
        err.m_token.assign(value);
        err.m_token_offset = offset;
        return err;
    }

    std::optional<StepOutcome> tryCaptureRestEarly()
    {
        const std::optional<OptionIndex> pos_idx = this->activePositionalIndex();
        if (not pos_idx.has_value() or not m_registry.getOptionNode(*pos_idx).m_rest_of_line) { return std::nullopt; }
        const CommandNode & cmd = m_registry.getCommandNode(m_current_cmd);
        const bool subcmd_slot_open = not m_end_of_options and m_pos_index == 0u and not cmd.m_subcommands.empty();
        if (subcmd_slot_open) { return std::nullopt; }

        auto rest = m_source.tryConsumeRestEarly(m_end_of_options);
        if (not rest) { return std::nullopt; }
        if (auto err = this->applyOptionValue(*pos_idx, rest->first, rest->second)) { return StepOutcome {std::move(*err)}; }
        return StepOutcome {ContinueStep {}};
    }

    StepOutcome processToken(const SourceToken & tok)
    {
        if (not m_end_of_options and tok.m_raw_starts_with_dash) {
            if (tok.m_text == "--" and not tok.m_quoted) {
                m_end_of_options = true;
                return ContinueStep {};
            }
            if (tok.m_text.starts_with("--") and tok.m_text.size() > 2u) { return this->processLongOption(tok); }
            if (tok.m_text.size() >= 2u and not this->shouldTreatAsNegativePositional(tok.m_text)) {
                return this->processShortOption(tok);
            }
        }

        if (this->tryEnterSubcommand(tok)) { return ContinueStep {}; }
        if (this->isUnknownSubcommandPosition()) { return this->makeUnknownError(errc::unknown_command, "command", tok.m_text, tok.m_offset); }
        return this->processPositional(tok);
    }

    bool shouldTreatAsNegativePositional(std::string_view text) const noexcept
    {
        if (not this->activePositionalIndex().has_value() or not is_negative_number(text)) { return false; }
        const std::array<char, 2> short_buf {'-', text[1]};
        const std::string_view short_name {short_buf.data(), short_buf.size()};
        return not m_registry.matchesHelpFlag(m_current_cmd, short_name)
            and not m_registry.findOptionIndex(m_current_cmd, short_name).has_value();
    }

    bool tryEnterSubcommand(const SourceToken & tok) noexcept
    {
        if (m_end_of_options or m_pos_index != 0u) { return false; }
        const std::optional<CommandIndex> sub_idx = m_registry.findSubcommandIndex(m_current_cmd, tok.m_text);
        if (not sub_idx.has_value()) { return false; }
        if (m_mutating_registry_p != nullptr) {
            m_mutating_registry_p->getCommandNode(*sub_idx).m_matched = true;
        }
        m_current_cmd = *sub_idx;
        m_chain.push_back(*sub_idx);
        m_pos_index = 0u;
        return true;
    }

    bool isUnknownSubcommandPosition() const noexcept
    {
        const CommandNode & cmd = m_registry.getCommandNode(m_current_cmd);
        return not m_end_of_options and m_pos_index == 0u and not cmd.m_subcommands.empty() and cmd.m_positionals.empty();
    }

    StepOutcome processLongOption(const SourceToken & tok)
    {
        const std::size_t eq_pos = tok.m_text.find('=');
        const bool has_inline = (eq_pos != std::string_view::npos);
        std::string_view opt_name = tok.m_text;
        if (has_inline) { opt_name = tok.m_text.substr(0u, eq_pos); }

        if (m_registry.matchesHelpFlag(m_current_cmd, opt_name)) {
            if (has_inline) { return this->makeUnexpectedValueError("option", opt_name, tok.m_text, tok.m_offset); }
            return this->makeHelpResult();
        }

        const std::optional<OptionIndex> opt_idx = m_registry.findOptionIndex(m_current_cmd, opt_name);
        if (not opt_idx.has_value()) { return this->makeUnknownError(errc::unknown_option, "option", opt_name, tok.m_offset); }

        const OptionNode & opt = m_registry.getOptionNode(*opt_idx);
        if (opt.m_kind == CommandOptionKind::eFlag) {
            if (has_inline) { return this->makeUnexpectedValueError("flag", opt_name, tok.m_text, tok.m_offset); }
            this->applyFlag(*opt_idx);
            return ContinueStep {};
        }

        if (has_inline) {
            const std::size_t val_offset = tok.m_offset + static_cast<std::size_t>(TokenSource::k_tracks_byte_offsets) * (eq_pos + 1u);
            if (auto err = this->applyOptionValue(*opt_idx, tok.m_text.substr(eq_pos + 1u), val_offset)) { return std::move(*err); }
            return ContinueStep {};
        }
        return this->consumeNextValueForOption(*opt_idx, opt_name, tok.m_offset);
    }

    StepOutcome processShortOption(const SourceToken & tok)
    {
        for (std::size_t j = 1u; j < tok.m_text.size(); ++j) {
            const std::array<char, 2> short_buf {'-', tok.m_text[j]};
            const std::string_view short_name {short_buf.data(), short_buf.size()};
            const bool next_is_eq = (j + 1u < tok.m_text.size() and tok.m_text[j + 1u] == '=');

            if (m_registry.matchesHelpFlag(m_current_cmd, short_name)) {
                if (next_is_eq) { return this->makeUnexpectedValueError("option", short_name, tok.m_text, tok.m_offset); }
                return this->makeHelpResult();
            }

            const std::optional<OptionIndex> opt_idx = m_registry.findOptionIndex(m_current_cmd, short_name);
            if (not opt_idx.has_value()) { return this->makeUnknownError(errc::unknown_option, "option", short_name, tok.m_offset); }

            const OptionNode & opt = m_registry.getOptionNode(*opt_idx);
            if (opt.m_kind == CommandOptionKind::eFlag) {
                if (next_is_eq) { return this->makeUnexpectedValueError("flag", short_name, tok.m_text, tok.m_offset); }
                this->applyFlag(*opt_idx);
                continue;
            }

            if (j + 1u < tok.m_text.size()) {
                const std::size_t skip = static_cast<std::size_t>(next_is_eq);
                const std::string_view attached = tok.m_text.substr(j + 1u + skip);
                const std::size_t val_offset = tok.m_offset + static_cast<std::size_t>(TokenSource::k_tracks_byte_offsets) * (j + 1u + skip);
                if (auto err = this->applyOptionValue(*opt_idx, attached, val_offset)) { return std::move(*err); }
                return ContinueStep {};
            }
            return this->consumeNextValueForOption(*opt_idx, short_name, tok.m_offset);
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
                .m_command_path = m_registry.buildCommandPath(m_current_cmd),
                .m_token = std::string {opt_name},
                .m_token_offset = opt_offset,
            };
        }
        if (auto err = this->applyOptionValue(opt_idx, (*next)->m_text, (*next)->m_offset)) { return std::move(*err); }
        return ContinueStep {};
    }

    StepOutcome processPositional(const SourceToken & tok)
    {
        const std::optional<OptionIndex> pos_idx = this->activePositionalIndex();
        if (not pos_idx.has_value()) {
            return ParseError {
                .m_code = make_error_code(errc::unexpected_positional),
                .m_message = std::format("unexpected positional argument '{}'", tok.m_text),
                .m_command_path = m_registry.buildCommandPath(m_current_cmd),
                .m_token = std::string {tok.m_text},
                .m_token_offset = tok.m_offset,
            };
        }

        const OptionNode & pos = m_registry.getOptionNode(*pos_idx);
        std::string_view value = tok.m_text;
        if (pos.m_rest_of_line) { value = m_source.consumeRestIncludingCurrent(tok); }
        if (auto err = this->applyOptionValue(*pos_idx, value, tok.m_offset)) { return std::move(*err); }
        m_pos_index += static_cast<std::size_t>(not pos.m_multi_value);
        m_finished = pos.m_rest_of_line;
        return ContinueStep {};
    }

    ParseError makeUnexpectedValueError(
        std::string_view kind, std::string_view opt_name, std::string_view full_token, std::size_t offset) const
    {
        return ParseError {
            .m_code = make_error_code(errc::unexpected_option_value),
            .m_message = std::format("{} '{}' does not accept a value", kind, opt_name),
            .m_command_path = m_registry.buildCommandPath(m_current_cmd),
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

        const CommandNode & leaf = m_registry.getCommandNode(m_current_cmd);
        if (leaf.m_require_subcommand) {
            return std::unexpected(ParseError {
                .m_code = make_error_code(errc::missing_required),
                .m_message = "a subcommand is required",
                .m_command_path = m_registry.buildCommandPath(m_current_cmd),
                .m_token_offset = end_offset,
            });
        }

        for (const OptionIndex pos_idx : leaf.m_positionals) {
            const OptionNode & pos = m_registry.getOptionNode(pos_idx);
            if (pos.m_required and this->getEntryCount(pos_idx) == 0u) {
                return std::unexpected(ParseError {
                    .m_code = make_error_code(errc::missing_required),
                    .m_message = std::format("missing required positional argument '{}'", pos.getPrimaryName()),
                    .m_command_path = m_registry.buildCommandPath(m_current_cmd),
                    .m_token = std::string {pos.getPrimaryName()},
                    .m_token_offset = end_offset,
                });
            }
        }

        ParseResult result {
            .m_matched_command = RegistryImpl::make_command_view(m_registry, m_current_cmd),
            .m_help_requested = false,
            .m_help_text = {},
            .m_matched_chain = std::vector<CommandIndex> {m_chain.begin(), m_chain.end()},
            .m_matched_options = std::move(m_matched_options),
        };

        for (const CommandIndex cmd_idx : result.m_matched_chain) {
            const CommandNode & cmd = m_registry.getCommandNode(cmd_idx);
            if (not cmd.m_callback) { continue; }
            auto res = cmd.m_callback(result, m_context);
            if (not res) {
                return std::unexpected(ParseError {
                    .m_code = make_error_code(errc::validation_failed),
                    .m_message = std::move(res.error()),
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
    CommandIndex m_current_cmd = k_root_command_index;
    std::size_t m_pos_index = 0;
    bool m_end_of_options = false;
    bool m_finished = false;
};

} // namespace

std::expected<ParseResult, ParseError> parse_args(RegistryImpl & registry, std::span<const std::string_view> args)
{
    std::array<std::byte, config::k_default_scratch_bytes> stack_buf {};
    std::pmr::monotonic_buffer_resource scratch {stack_buf.data(), stack_buf.size(), std::addressof(registry.getMemoryResource())};
    ArgvSource source {args, scratch};
    ParserEngine engine {registry, std::addressof(registry), source, scratch};
    return engine.run();
}

std::expected<ParseResult, ParseError> parse_line(RegistryImpl & registry, std::string_view line)
{
    std::array<std::byte, config::k_default_scratch_bytes> stack_buf {};
    std::pmr::monotonic_buffer_resource scratch {stack_buf.data(), stack_buf.size(), std::addressof(registry.getMemoryResource())};
    LineSource source {line, scratch};
    ParserEngine engine {registry, std::addressof(registry), source, scratch};
    return engine.run();
}

std::expected<ParseResult, ParseError> parse_args_const(
    const RegistryImpl & registry, std::span<const std::string_view> args, ContextRef context)
{
    std::array<std::byte, config::k_default_scratch_bytes> stack_buf {};
    std::pmr::monotonic_buffer_resource scratch {stack_buf.data(), stack_buf.size(), std::pmr::get_default_resource()};
    ArgvSource source {args, scratch};
    ParserEngine engine {registry, nullptr, source, scratch, context};
    return engine.run();
}

std::expected<ParseResult, ParseError> parse_line_const(
    const RegistryImpl & registry, std::string_view line, ContextRef context)
{
    std::array<std::byte, config::k_default_scratch_bytes> stack_buf {};
    std::pmr::monotonic_buffer_resource scratch {stack_buf.data(), stack_buf.size(), std::pmr::get_default_resource()};
    LineSource source {line, scratch};
    ParserEngine engine {registry, nullptr, source, scratch, context};
    return engine.run();
}

} // namespace lcf::cli::details
