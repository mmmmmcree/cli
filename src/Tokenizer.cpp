#include <cli/config/defaults.h>
#include <cli/error.h>
#include <cli/tokenizer.h>

#include "internal/Tokenizer.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <expected>
#include <memory_resource>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace lcf::cli {

namespace details {

std::size_t LineScanner::skipWhitespace() noexcept
{
    while (m_pos < m_line.size() and is_ascii_space(m_line[m_pos])) { ++m_pos; }
    return m_pos;
}

std::optional<ParseError> LineScanner::scanSingleQuoted(std::pmr::string & out, std::size_t token_begin, bool strict)
{
    const std::size_t quote_offset = m_pos++;
    const std::size_t close_pos = m_line.find('\'', m_pos);
    if (close_pos != std::string_view::npos) {
        out.append(m_line.substr(m_pos, close_pos - m_pos));
        m_pos = close_pos + 1u;
        return std::nullopt;
    }

    out.append(m_line.substr(m_pos));
    m_pos = m_line.size();
    if (not strict) { return std::nullopt; }
    return ParseError {
        .m_code = make_error_code(errc::unterminated_quote),
        .m_message = "unterminated single quote",
        .m_token = std::string {m_line.substr(token_begin)},
        .m_token_offset = quote_offset,
    };
}

std::optional<ParseError> LineScanner::scanDoubleQuoted(std::pmr::string & out, std::size_t token_begin, bool strict)
{
    const std::size_t quote_offset = m_pos++;
    while (m_pos < m_line.size()) {
        const char ch = m_line[m_pos];
        if (ch == '"') {
            ++m_pos;
            return std::nullopt;
        }
        if (ch == '\\' and m_pos + 1u < m_line.size()) {
            const char escaped = m_line[m_pos + 1u];
            if (escaped == '"' or escaped == '\\') {
                out.push_back(escaped);
                m_pos += 2u;
                continue;
            }
        }
        out.push_back(ch);
        ++m_pos;
    }

    if (not strict) { return std::nullopt; }
    return ParseError {
        .m_code = make_error_code(errc::unterminated_quote),
        .m_message = "unterminated double quote",
        .m_token = std::string {m_line.substr(token_begin)},
        .m_token_offset = quote_offset,
    };
}

std::optional<ParseError> LineScanner::scanBackslash(std::pmr::string & out, std::size_t token_begin, bool strict)
{
    if (m_pos + 1u < m_line.size()) {
        out.push_back(m_line[m_pos + 1u]);
        m_pos += 2u;
        return std::nullopt;
    }

    const std::size_t escape_offset = m_pos++;
    if (not strict) { return std::nullopt; }
    return ParseError {
        .m_code = make_error_code(errc::trailing_escape),
        .m_message = "trailing escape character",
        .m_token = std::string {m_line.substr(token_begin)},
        .m_token_offset = escape_offset,
    };
}

std::expected<std::optional<PmrToken>, ParseError> LineScanner::nextStrictToken()
{
    this->skipWhitespace();
    if (m_pos >= m_line.size()) { return std::nullopt; }

    PmrToken token {m_resource_p};
    token.m_begin = m_pos;

    while (m_pos < m_line.size() and not is_ascii_space(m_line[m_pos])) {
        const char ch = m_line[m_pos];
        std::optional<ParseError> err {};
        if (ch == '\'') {
            token.m_quoted = true;
            err = this->scanSingleQuoted(token.m_text, token.m_begin, true);
        } else if (ch == '"') {
            token.m_quoted = true;
            err = this->scanDoubleQuoted(token.m_text, token.m_begin, true);
        } else if (ch == '\\') {
            err = this->scanBackslash(token.m_text, token.m_begin, true);
        } else {
            token.m_text.push_back(ch);
            ++m_pos;
        }
        if (err) { return std::unexpected(std::move(*err)); }
    }

    token.m_end = m_pos;
    return token;
}

std::optional<PmrToken> LineScanner::nextLenientToken()
{
    this->skipWhitespace();
    if (m_pos >= m_line.size()) { return std::nullopt; }

    PmrToken token {m_resource_p};
    token.m_begin = m_pos;

    while (m_pos < m_line.size() and not is_ascii_space(m_line[m_pos])) {
        const char ch = m_line[m_pos];
        if (ch == '\'') {
            token.m_quoted = true;
            this->scanSingleQuoted(token.m_text, token.m_begin, false);
        } else if (ch == '"') {
            token.m_quoted = true;
            this->scanDoubleQuoted(token.m_text, token.m_begin, false);
        } else if (ch == '\\') {
            this->scanBackslash(token.m_text, token.m_begin, false);
        } else {
            token.m_text.push_back(ch);
            ++m_pos;
        }
    }

    token.m_end = m_pos;
    return token;
}

PrefixScan scan_prefix_for_completion(
    std::string_view line, std::size_t cursor_byte_offset, std::pmr::memory_resource & scratch)
{
    const std::size_t cursor = std::min(cursor_byte_offset, line.size());
    const std::string_view prefix = line.substr(0u, cursor);

    PrefixScan result {&scratch};
    result.m_active_begin = cursor;
    result.m_active_end = cursor;

    LineScanner scanner {prefix, scratch};
    while (auto token = scanner.nextLenientToken()) {
        if (token->m_end < cursor) {
            result.m_completed.push_back(std::move(*token));
            continue;
        }
        result.m_active_text = std::move(token->m_text);
        result.m_active_begin = token->m_begin;
        result.m_active_end = cursor;
        result.m_active_quoted = token->m_quoted;
        return result;
    }

    return result;
}

} // namespace details

std::expected<std::vector<TokenSpan>, ParseError> split_command_line(std::string_view line)
{
    std::array<std::byte, config::k_default_scratch_bytes> stack_buf {};
    std::pmr::monotonic_buffer_resource scratch {stack_buf.data(), stack_buf.size()};
    details::LineScanner scanner {line, scratch};

    std::vector<TokenSpan> tokens;
    while (true) {
        auto next = scanner.nextStrictToken();
        if (not next) { return std::unexpected(std::move(next.error())); }
        if (not next->has_value()) { break; }
        const details::PmrToken & tok = **next;
        tokens.push_back(TokenSpan {
            .m_text = std::string {tok.m_text},
            .m_begin = tok.m_begin,
            .m_end = tok.m_end,
            .m_quoted = tok.m_quoted,
        });
    }
    return tokens;
}

} // namespace lcf::cli
