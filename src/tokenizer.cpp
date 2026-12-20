#include <cli/config/defaults.h>
#include <cli/error.h>
#include <cli/tokenizer.h>

#include "internal/tokenizer.h"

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
    while (m_offset < m_line.size() and is_ascii_space(m_line[m_offset])) { ++m_offset; }
    return m_offset;
}

std::optional<ParseError> LineScanner::scanSingleQuoted(std::pmr::string & out, std::size_t token_begin, EScanMode mode)
{
    const std::size_t quote_offset = m_offset++;
    const std::size_t close_offset = m_line.find('\'', m_offset);
    if (close_offset != std::string_view::npos) {
        out.append(m_line.substr(m_offset, close_offset - m_offset));
        m_offset = close_offset + 1u;
        return std::nullopt;
    }

    out.append(m_line.substr(m_offset));
    m_offset = m_line.size();
    if (mode == EScanMode::Lenient) { return std::nullopt; }
    return ParseError {
        .m_code = make_error_code(errc::unterminated_quote),
        .m_message = "unterminated single quote",
        .m_token = std::string {m_line.substr(token_begin)},
        .m_token_offset = quote_offset,
    };
}

std::optional<ParseError> LineScanner::scanDoubleQuoted(std::pmr::string & out, std::size_t token_begin, EScanMode mode)
{
    const std::size_t quote_offset = m_offset++;
    while (m_offset < m_line.size()) {
        const char ch = m_line[m_offset];
        if (ch == '"') {
            ++m_offset;
            return std::nullopt;
        }
        if (ch == '\\' and m_offset + 1u < m_line.size()) {
            const char escaped = m_line[m_offset + 1u];
            if (escaped == '"' or escaped == '\\') {
                out.push_back(escaped);
                m_offset += 2u;
                continue;
            }
        }
        out.push_back(ch);
        ++m_offset;
    }

    if (mode == EScanMode::Lenient) { return std::nullopt; }
    return ParseError {
        .m_code = make_error_code(errc::unterminated_quote),
        .m_message = "unterminated double quote",
        .m_token = std::string {m_line.substr(token_begin)},
        .m_token_offset = quote_offset,
    };
}

std::optional<ParseError> LineScanner::scanBackslash(std::pmr::string & out, std::size_t token_begin, EScanMode mode)
{
    if (m_offset + 1u < m_line.size()) {
        out.push_back(m_line[m_offset + 1u]);
        m_offset += 2u;
        return std::nullopt;
    }

    const std::size_t escape_offset = m_offset++;
    if (mode == EScanMode::Lenient) { return std::nullopt; }
    return ParseError {
        .m_code = make_error_code(errc::trailing_escape),
        .m_message = "trailing escape character",
        .m_token = std::string {m_line.substr(token_begin)},
        .m_token_offset = escape_offset,
    };
}

std::expected<std::optional<PmrToken>, ParseError> LineScanner::scanToken(EScanMode mode)
{
    this->skipWhitespace();
    if (m_offset >= m_line.size()) { return std::nullopt; }

    PmrToken token {m_resource_p};
    token.m_begin = m_offset;
    token.m_raw_starts_with_dash = (m_line[m_offset] == '-');

    while (m_offset < m_line.size() and not is_ascii_space(m_line[m_offset])) {
        const char ch = m_line[m_offset];
        if (ch == '\'') {
            token.m_quoted = true;
            if (auto err = this->scanSingleQuoted(token.m_text, token.m_begin, mode)) { return std::unexpected(std::move(*err)); }
        } else if (ch == '"') {
            token.m_quoted = true;
            if (auto err = this->scanDoubleQuoted(token.m_text, token.m_begin, mode)) { return std::unexpected(std::move(*err)); }
        } else if (ch == '\\') {
            if (auto err = this->scanBackslash(token.m_text, token.m_begin, mode)) { return std::unexpected(std::move(*err)); }
        } else {
            token.m_text.push_back(ch);
            ++m_offset;
        }
    }

    token.m_end = m_offset;
    return token;
}

std::expected<std::optional<PmrToken>, ParseError> LineScanner::nextStrictToken()
{ return this->scanToken(EScanMode::Strict); }

std::optional<PmrToken> LineScanner::nextLenientToken()
{ return std::move(*this->scanToken(EScanMode::Lenient)); }

PrefixScan scan_prefix_for_completion(std::string_view prefix, std::pmr::memory_resource & scratch)
{
    const std::size_t cursor = prefix.size();
    PrefixScan result {std::addressof(scratch)};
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
        const details::PmrToken & token = **next;
        tokens.push_back(TokenSpan {
            .m_text = std::string {token.m_text},
            .m_begin = token.m_begin,
            .m_end = token.m_end,
            .m_quoted = token.m_quoted,
        });
    }
    return tokens;
}

} // namespace lcf::cli
