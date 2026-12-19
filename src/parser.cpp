#include <cli/cli.h>

#include "internal/Completer.h"
#include "internal/EditDistance.h"
#include "internal/HelpFormatter.h"
#include "internal/RegistryAccess.h"
#include "internal/Tokenizer.h"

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

namespace stdv = std::views;

namespace {

using Access = details::RegistryAccess;

struct SourceToken
{
    std::string_view m_text {};
    std::size_t m_offset = 0;
    bool m_quoted = false;
    bool m_raw_starts_with_dash = false;
};

struct StepOutcome
{
    std::optional<ParseResult> m_help {};
    std::optional<ParseError> m_error {};
};

constexpr bool is_ascii_digit(char ch) noexcept
{
    return ch >= '0' and ch <= '9';
}

constexpr bool is_negative_number(std::string_view token) noexcept
{
    if (token.size() < 2u or token[0] != '-') { return false; }
    if (is_ascii_digit(token[1])) { return true; }
    return token[1] == '.' and token.size() >= 3u and is_ascii_digit(token[2]);
}

class ArgvSource
{
public:
    ArgvSource(std::span<const std::string_view> args, std::pmr::memory_resource & scratch) noexcept :
        m_args(args), m_joined_buf(&scratch) {}

    static constexpr bool k_tracks_byte_offsets = false;

    bool atEnd() const noexcept { return m_index >= m_args.size(); }
    std::size_t endOffset() const noexcept { return m_args.size(); }

    std::optional<std::pair<std::string_view, std::size_t>> tryConsumeRestEarly(bool)
    {
        return std::nullopt;
    }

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
        for (const char ch : m_args.subspan(current.m_offset) | stdv::join_with(' ')) {
            m_joined_buf.push_back(ch);
        }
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
        m_scanner(line, scratch), m_last_token(&scratch) {}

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
        const std::string_view line = m_scanner.getLine();
        return SourceToken {
            .m_text = m_last_token.m_text,
            .m_offset = m_last_token.m_begin,
            .m_quoted = m_last_token.m_quoted,
            .m_raw_starts_with_dash = m_last_token.m_begin < line.size() and line[m_last_token.m_begin] == '-',
        };
    }

    std::string_view consumeRestIncludingCurrent(const SourceToken & current) noexcept
    {
        m_exhausted = true;
        return m_scanner.getLine().substr(current.m_offset);
    }
private:
    details::LineScanner m_scanner;
    details::PmrToken m_last_token;
    bool m_exhausted = false;
};

template <typename TokenSource>
class ParserEngine
{
public:
    ParserEngine(CommandRegistry & registry, TokenSource & source, std::pmr::memory_resource & scratch) :
        m_registry(registry), m_source(source), m_scratch(scratch), m_chain(&scratch) {}

    std::expected<ParseResult, ParseError> run()
    {
        if (const auto & spec_err = Access::ensureSpecValid(m_registry); spec_err.has_value()) {
            return std::unexpected(*spec_err);
        }

        Access::resetAllState(m_registry);
        Access::getCommand(m_registry, 0u).m_matched = true;
        m_chain.push_back(0u);

        while (not m_source.atEnd()) {
            if (auto early = this->tryCaptureRestEarly()) {
                if (early->m_error) { return std::unexpected(std::move(*early->m_error)); }
                break;
            }

            auto next = m_source.nextToken();
            if (not next) { return std::unexpected(this->attachPath(std::move(next.error()))); }
            if (not next->has_value()) { break; }

            auto outcome = this->processToken(**next);
            if (outcome.m_help) { return std::move(*outcome.m_help); }
            if (outcome.m_error) { return std::unexpected(std::move(*outcome.m_error)); }
            if (m_finished) { break; }
        }

        return this->finalize();
    }
private:
    ParseError attachPath(ParseError err) const
    {
        if (err.m_command_path.empty()) { err.m_command_path = Access::buildCommandPath(m_registry, m_current_cmd); }
        return err;
    }

    ParseError makeUnknownError(errc code, std::string_view kind, std::string_view token, std::size_t offset) const
    {
        std::pmr::vector<std::string_view> candidates {&m_scratch};
        if (code == errc::unknown_option) { Access::collectOptionNames(m_registry, m_current_cmd, candidates); }
        else { Access::collectCommandNames(m_registry, m_current_cmd, candidates); }

        std::string message = std::format("unknown {} '{}'", kind, token);
        if (const auto suggestion = details::find_closest_match(token, candidates, m_scratch)) {
            message += std::format(" (did you mean '{}'?)", *suggestion);
        }
        return ParseError {
            .m_code = make_error_code(code),
            .m_message = std::move(message),
            .m_command_path = Access::buildCommandPath(m_registry, m_current_cmd),
            .m_token = std::string {token},
            .m_token_offset = offset,
        };
    }

    ParseResult makeHelpResult() const
    {
        return ParseResult {
            .m_matched_command = Access::makeCommand(m_registry, m_current_cmd),
            .m_help_requested = true,
            .m_help_text = details::format_command_help(m_registry, m_current_cmd),
        };
    }

    details::OptionNode * activePositional() noexcept
    {
        const auto & positionals = Access::getCommand(m_registry, m_current_cmd).m_positionals;
        if (m_pos_index >= positionals.size()) { return nullptr; }
        return &Access::getOption(m_registry, positionals[m_pos_index]);
    }

    std::optional<ParseError> applyOptionValue(details::OptionNode & opt, std::string_view value, std::size_t offset)
    {
        auto res = opt.applyValue(value);
        if (res) { return std::nullopt; }
        ParseError err = std::move(res.error());
        err.m_command_path = Access::buildCommandPath(m_registry, m_current_cmd);
        err.m_token.assign(value);
        err.m_token_offset = offset;
        return err;
    }

    std::optional<StepOutcome> tryCaptureRestEarly()
    {
        details::OptionNode * pos = this->activePositional();
        if (pos == nullptr or not pos->m_rest_of_line) { return std::nullopt; }
        const details::CommandNode & cmd = Access::getCommand(m_registry, m_current_cmd);
        const bool subcmd_slot_open = not m_end_of_options and m_pos_index == 0u and not cmd.m_subcommands.empty();
        if (subcmd_slot_open) { return std::nullopt; }

        auto rest = m_source.tryConsumeRestEarly(m_end_of_options);
        if (not rest) { return std::nullopt; }
        if (auto err = this->applyOptionValue(*pos, rest->first, rest->second)) {
            return StepOutcome {.m_error = std::move(*err)};
        }
        m_pos_index += static_cast<std::size_t>(not pos->m_multi_value);
        return StepOutcome {};
    }

    StepOutcome processToken(const SourceToken & tok)
    {
        if (not m_end_of_options and tok.m_raw_starts_with_dash) {
            if (tok.m_text == "--" and not tok.m_quoted) {
                m_end_of_options = true;
                return {};
            }
            if (tok.m_text.starts_with("--") and tok.m_text.size() > 2u) {
                return this->processLongOption(tok);
            }
            if (tok.m_text.size() >= 2u and not this->shouldTreatAsNegativePositional(tok.m_text)) {
                return this->processShortOption(tok);
            }
        }

        if (this->tryEnterSubcommand(tok)) { return {}; }
        if (this->isUnknownSubcommandPosition()) {
            return {.m_error = this->makeUnknownError(errc::unknown_command, "command", tok.m_text, tok.m_offset)};
        }
        return this->processPositional(tok);
    }

    bool shouldTreatAsNegativePositional(std::string_view text) noexcept
    {
        if (this->activePositional() == nullptr or not is_negative_number(text)) { return false; }
        const std::array<char, 2> short_buf {'-', text[1]};
        const std::string_view short_name {short_buf.data(), short_buf.size()};
        return not Access::matchesHelpFlag(m_registry, m_current_cmd, short_name)
            and Access::findOption(m_registry, m_current_cmd, short_name) == details::k_invalid_node_index;
    }

    bool tryEnterSubcommand(const SourceToken & tok) noexcept
    {
        if (m_end_of_options or m_pos_index != 0u) { return false; }
        const std::uint32_t sub_idx = Access::findSubcommand(m_registry, m_current_cmd, tok.m_text);
        if (sub_idx == details::k_invalid_node_index) { return false; }
        Access::getCommand(m_registry, sub_idx).m_matched = true;
        m_current_cmd = sub_idx;
        m_chain.push_back(sub_idx);
        m_pos_index = 0u;
        return true;
    }

    bool isUnknownSubcommandPosition() const noexcept
    {
        const details::CommandNode & cmd = Access::getCommand(m_registry, m_current_cmd);
        return not m_end_of_options and m_pos_index == 0u
            and not cmd.m_subcommands.empty() and cmd.m_positionals.empty();
    }

    StepOutcome processLongOption(const SourceToken & tok)
    {
        const std::size_t eq_pos = tok.m_text.find('=');
        const bool has_inline = (eq_pos != std::string_view::npos);
        const std::string_view opt_name = has_inline ? tok.m_text.substr(0u, eq_pos) : tok.m_text;

        if (Access::matchesHelpFlag(m_registry, m_current_cmd, opt_name)) {
            if (has_inline) {
                return {.m_error = this->makeUnexpectedValueError("option", opt_name, tok.m_text, tok.m_offset)};
            }
            return {.m_help = this->makeHelpResult()};
        }

        const std::uint32_t opt_idx = Access::findOption(m_registry, m_current_cmd, opt_name);
        if (opt_idx == details::k_invalid_node_index) {
            return {.m_error = this->makeUnknownError(errc::unknown_option, "option", opt_name, tok.m_offset)};
        }

        details::OptionNode & opt = Access::getOption(m_registry, opt_idx);
        if (opt.m_kind == CommandOptionKind::eFlag) {
            if (has_inline) {
                return {.m_error = this->makeUnexpectedValueError("flag", opt_name, tok.m_text, tok.m_offset)};
            }
            opt.applyFlag();
            return {};
        }

        if (has_inline) {
            const std::size_t val_offset = tok.m_offset + static_cast<std::size_t>(TokenSource::k_tracks_byte_offsets) * (eq_pos + 1u);
            return {.m_error = this->applyOptionValue(opt, tok.m_text.substr(eq_pos + 1u), val_offset)};
        }
        return this->consumeNextValueForOption(opt, opt_name, tok.m_offset);
    }

    StepOutcome processShortOption(const SourceToken & tok)
    {
        for (std::size_t j = 1u; j < tok.m_text.size(); ++j) {
            const std::array<char, 2> short_buf {'-', tok.m_text[j]};
            const std::string_view short_name {short_buf.data(), short_buf.size()};
            const bool next_is_eq = (j + 1u < tok.m_text.size() and tok.m_text[j + 1u] == '=');

            if (Access::matchesHelpFlag(m_registry, m_current_cmd, short_name)) {
                if (next_is_eq) {
                    return {.m_error = this->makeUnexpectedValueError("option", short_name, tok.m_text, tok.m_offset)};
                }
                return {.m_help = this->makeHelpResult()};
            }

            const std::uint32_t opt_idx = Access::findOption(m_registry, m_current_cmd, short_name);
            if (opt_idx == details::k_invalid_node_index) {
                return {.m_error = this->makeUnknownError(errc::unknown_option, "option", short_name, tok.m_offset)};
            }

            details::OptionNode & opt = Access::getOption(m_registry, opt_idx);
            if (opt.m_kind == CommandOptionKind::eFlag) {
                if (next_is_eq) {
                    return {.m_error = this->makeUnexpectedValueError("flag", short_name, tok.m_text, tok.m_offset)};
                }
                opt.applyFlag();
                continue;
            }

            if (j + 1u < tok.m_text.size()) {
                const std::size_t skip = static_cast<std::size_t>(next_is_eq);
                const std::string_view attached = tok.m_text.substr(j + 1u + skip);
                const std::size_t val_offset = tok.m_offset + static_cast<std::size_t>(TokenSource::k_tracks_byte_offsets) * (j + 1u + skip);
                return {.m_error = this->applyOptionValue(opt, attached, val_offset)};
            }
            return this->consumeNextValueForOption(opt, short_name, tok.m_offset);
        }
        return {};
    }

    StepOutcome consumeNextValueForOption(details::OptionNode & opt, std::string_view opt_name, std::size_t opt_offset)
    {
        auto next = m_source.nextToken();
        if (not next) { return {.m_error = this->attachPath(std::move(next.error()))}; }
        if (not next->has_value()) {
            return {.m_error = ParseError {
                .m_code = make_error_code(errc::missing_option_value),
                .m_message = std::format("option '{}' requires a value", opt_name),
                .m_command_path = Access::buildCommandPath(m_registry, m_current_cmd),
                .m_token = std::string {opt_name},
                .m_token_offset = opt_offset,
            }};
        }
        return {.m_error = this->applyOptionValue(opt, (*next)->m_text, (*next)->m_offset)};
    }

    StepOutcome processPositional(const SourceToken & tok)
    {
        details::OptionNode * pos = this->activePositional();
        if (pos == nullptr) {
            return {.m_error = ParseError {
                .m_code = make_error_code(errc::unexpected_positional),
                .m_message = std::format("unexpected positional argument '{}'", tok.m_text),
                .m_command_path = Access::buildCommandPath(m_registry, m_current_cmd),
                .m_token = std::string {tok.m_text},
                .m_token_offset = tok.m_offset,
            }};
        }

        const std::string_view value = pos->m_rest_of_line ? m_source.consumeRestIncludingCurrent(tok) : tok.m_text;
        if (auto err = this->applyOptionValue(*pos, value, tok.m_offset)) {
            return {.m_error = std::move(*err)};
        }
        m_pos_index += static_cast<std::size_t>(not pos->m_multi_value);
        m_finished = pos->m_rest_of_line;
        return {};
    }

    ParseError makeUnexpectedValueError(
        std::string_view kind, std::string_view opt_name, std::string_view full_token, std::size_t offset) const
    {
        return ParseError {
            .m_code = make_error_code(errc::unexpected_option_value),
            .m_message = std::format("{} '{}' does not accept a value", kind, opt_name),
            .m_command_path = Access::buildCommandPath(m_registry, m_current_cmd),
            .m_token = std::string {full_token},
            .m_token_offset = offset,
        };
    }

    std::expected<ParseResult, ParseError> finalize()
    {
        const std::size_t end_offset = m_source.endOffset();

        for (const std::uint32_t cmd_idx : m_chain) {
            for (const std::uint32_t opt_idx : Access::getCommand(m_registry, cmd_idx).m_options) {
                const details::OptionNode & opt = Access::getOption(m_registry, opt_idx);
                if (opt.m_required and opt.m_count == 0u) {
                    return std::unexpected(ParseError {
                        .m_code = make_error_code(errc::missing_required),
                        .m_message = std::format("missing required option '{}'", opt.getPrimaryName()),
                        .m_command_path = Access::buildCommandPath(m_registry, cmd_idx),
                        .m_token = std::string {opt.getPrimaryName()},
                        .m_token_offset = end_offset,
                    });
                }
            }
        }

        const details::CommandNode & leaf = Access::getCommand(m_registry, m_current_cmd);
        if (leaf.m_require_subcommand) {
            return std::unexpected(ParseError {
                .m_code = make_error_code(errc::missing_required),
                .m_message = "a subcommand is required",
                .m_command_path = Access::buildCommandPath(m_registry, m_current_cmd),
                .m_token_offset = end_offset,
            });
        }

        for (const std::uint32_t pos_idx : leaf.m_positionals) {
            const details::OptionNode & pos = Access::getOption(m_registry, pos_idx);
            if (pos.m_required and pos.m_count == 0u) {
                return std::unexpected(ParseError {
                    .m_code = make_error_code(errc::missing_required),
                    .m_message = std::format("missing required positional argument '{}'", pos.getPrimaryName()),
                    .m_command_path = Access::buildCommandPath(m_registry, m_current_cmd),
                    .m_token = std::string {pos.getPrimaryName()},
                    .m_token_offset = end_offset,
                });
            }
        }

        for (const std::uint32_t cmd_idx : m_chain) {
            const details::CommandNode & cmd = Access::getCommand(m_registry, cmd_idx);
            if (not cmd.m_callback) { continue; }
            auto res = cmd.m_callback();
            if (not res) {
                return std::unexpected(ParseError {
                    .m_code = make_error_code(errc::validation_failed),
                    .m_message = std::move(res.error()),
                    .m_command_path = Access::buildCommandPath(m_registry, cmd_idx),
                    .m_token_offset = end_offset,
                });
            }
        }

        return ParseResult {
            .m_matched_command = Access::makeCommand(m_registry, m_current_cmd),
            .m_help_requested = false,
        };
    }
private:
    CommandRegistry & m_registry;
    TokenSource & m_source;
    std::pmr::memory_resource & m_scratch;
    std::pmr::vector<std::uint32_t> m_chain;
    std::uint32_t m_current_cmd = 0;
    std::size_t m_pos_index = 0;
    bool m_end_of_options = false;
    bool m_finished = false;
};

} // namespace

int version() noexcept
{
    return 1;
}

std::expected<ParseResult, ParseError> CommandRegistry::parse(std::span<const std::string_view> args)
{
    std::array<std::byte, config::k_default_scratch_bytes> stack_buf {};
    std::pmr::monotonic_buffer_resource scratch {stack_buf.data(), stack_buf.size(), m_resource_p};
    ArgvSource source {args, scratch};
    ParserEngine engine {*this, source, scratch};
    return engine.run();
}

std::expected<ParseResult, ParseError> CommandRegistry::parseLine(std::string_view line)
{
    std::array<std::byte, config::k_default_scratch_bytes> stack_buf {};
    std::pmr::monotonic_buffer_resource scratch {stack_buf.data(), stack_buf.size(), m_resource_p};
    LineSource source {line, scratch};
    ParserEngine engine {*this, source, scratch};
    return engine.run();
}

CompletionResult CommandRegistry::complete(std::string_view line, std::size_t cursor_byte_offset) const
{
    return details::complete_command(*this, 0u, line, cursor_byte_offset);
}

std::string CommandRegistry::formatHelp() const
{
    return details::format_command_help(*this, 0u);
}

namespace utils {

std::expected<ParseResult, ParseError> parse_argv(CommandRegistry & registry, int argc, const char * const * argv)
{
    if (argc <= 1 or argv == nullptr) {
        return registry.parse(std::span<const std::string_view> {});
    }

    std::array<std::byte, 2048> stack_buf {};
    std::pmr::monotonic_buffer_resource scratch {stack_buf.data(), stack_buf.size(), &registry.getMemoryResource()};
    std::pmr::vector<std::string_view> args {&scratch};
    const auto count = static_cast<std::size_t>(argc - 1);
    args.reserve(count);
    for (const char * arg : std::span<const char * const> {argv + 1, count}) {
        args.emplace_back(arg != nullptr ? std::string_view {arg} : std::string_view {});
    }
    return registry.parse(args);
}

} // namespace utils

} // namespace lcf::cli
