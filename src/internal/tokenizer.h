#pragma once

#include <cli/declarations/structs.h>

#include <cstddef>
#include <cstdint>
#include <expected>
#include <memory_resource>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace lcf::cli::details {

constexpr bool is_ascii_space(char ch) noexcept
{ return ch == ' ' or ch == '\t' or ch == '\r' or ch == '\n' or ch == '\v' or ch == '\f'; }

constexpr bool is_ascii_digit(char ch) noexcept
{ return ch >= '0' and ch <= '9'; }

constexpr bool is_negative_number(std::string_view token) noexcept
{
    if (token.size() < 2u or token[0] != '-') { return false; }
    if (is_ascii_digit(token[1])) { return true; }
    return token[1] == '.' and token.size() >= 3u and is_ascii_digit(token[2]);
}

constexpr std::string_view trim_ascii_space(std::string_view text) noexcept
{
    while (not text.empty() and is_ascii_space(text.front())) { text.remove_prefix(1u); }
    while (not text.empty() and is_ascii_space(text.back())) { text.remove_suffix(1u); }
    return text;
}

enum class ScanMode : std::uint8_t
{
    eStrict,
    eLenient,
};

struct PmrToken
{
    explicit PmrToken(std::pmr::memory_resource * resource_p) noexcept : m_text(resource_p) {}

    std::pmr::string m_text;
    std::size_t m_begin = 0;
    std::size_t m_end = 0;
    bool m_quoted = false;
    bool m_raw_starts_with_dash = false;
};

class LineScanner
{
public:
    LineScanner(std::string_view line, std::pmr::memory_resource & resource) noexcept : m_line(line), m_resource_p(&resource) {}
public:
    std::size_t skipWhitespace() noexcept;
    std::string_view getLine() const noexcept { return m_line; }
    std::expected<std::optional<PmrToken>, ParseError> nextStrictToken();
    std::optional<PmrToken> nextLenientToken();
private:
    std::expected<std::optional<PmrToken>, ParseError> scanToken(ScanMode mode);
    std::optional<ParseError> scanSingleQuoted(std::pmr::string & out, std::size_t token_begin, ScanMode mode);
    std::optional<ParseError> scanDoubleQuoted(std::pmr::string & out, std::size_t token_begin, ScanMode mode);
    std::optional<ParseError> scanBackslash(std::pmr::string & out, std::size_t token_begin, ScanMode mode);
private:
    std::string_view m_line {};
    std::pmr::memory_resource * m_resource_p = nullptr;
    std::size_t m_pos = 0;
};

struct PrefixScan
{
    explicit PrefixScan(std::pmr::memory_resource * resource_p) noexcept : m_completed(resource_p), m_active_text(resource_p) {}

    std::pmr::vector<PmrToken> m_completed;
    std::pmr::string m_active_text;
    std::size_t m_active_begin = 0;
    std::size_t m_active_end = 0;
};

PrefixScan scan_prefix_for_completion(std::string_view line, std::size_t cursor_byte_offset, std::pmr::memory_resource & scratch);

} // namespace lcf::cli::details
