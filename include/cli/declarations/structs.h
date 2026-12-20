#pragma once

#include <cli/config/macros.h>
#include <cli/declarations/enums.h>

#include <cstddef>
#include <limits>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

LCF_CLI_EXPORT
namespace lcf::cli {

class Command;

struct ChoiceSpec
{
    constexpr ChoiceSpec() noexcept = default;
    constexpr ChoiceSpec(std::string_view value, std::string_view description = {}) noexcept :
        m_value(value), m_description(description) {}
    constexpr std::string_view getValue() const noexcept { return m_value; }
    constexpr std::string_view getDescription() const noexcept { return m_description; }
    constexpr bool operator==(const ChoiceSpec &) const noexcept = default;

    std::string_view m_value {};
    std::string_view m_description {};
};

struct TokenSpan
{
    constexpr std::string_view getText() const noexcept { return m_text; }
    constexpr std::size_t getBegin() const noexcept { return m_begin; }
    constexpr std::size_t getEnd() const noexcept { return m_end; }
    constexpr bool isQuoted() const noexcept { return m_quoted; }
    constexpr bool operator==(const TokenSpan &) const noexcept = default;

    std::string m_text {};
    std::size_t m_begin = 0;
    std::size_t m_end = 0;
    bool m_quoted = false;
};

struct ParseError
{
    std::error_code getCode() const noexcept { return m_code; }
    std::string_view getMessage() const noexcept { return m_message; }
    std::string_view getCommandPath() const noexcept { return m_command_path; }
    std::string_view getToken() const noexcept { return m_token; }
    std::size_t getTokenOffset() const noexcept { return m_token_offset; }
    bool operator==(const ParseError &) const noexcept = default;

    std::error_code m_code {};
    std::string m_message {};
    std::string m_command_path {};
    std::string m_token {};
    std::size_t m_token_offset = 0;
};

struct CompletionCandidate
{
    constexpr std::size_t getReplaceBegin() const noexcept { return m_replace_begin; }
    constexpr std::size_t getReplaceEnd() const noexcept { return m_replace_end; }
    constexpr std::string_view getInsertText() const noexcept { return m_insert_text; }
    constexpr std::string_view getLabel() const noexcept
    {
        if (m_label.empty()) { return m_insert_text; }
        return m_label;
    }
    constexpr std::string_view getDescription() const noexcept { return m_description; }
    constexpr ECompletionKind getKind() const noexcept { return m_kind; }
    constexpr bool operator==(const CompletionCandidate &) const noexcept = default;

    std::size_t m_replace_begin = 0;
    std::size_t m_replace_end = 0;
    std::string m_insert_text {};
    std::string m_label {};
    std::string m_description {};
    ECompletionKind m_kind = ECompletionKind::Unspecified;
};

struct CompletionResult
{
    constexpr std::span<const CompletionCandidate> getCandidates() const noexcept { return m_candidates; }
    constexpr std::string_view getInlineHint() const noexcept { return m_inline_hint; }
    constexpr bool isEmpty() const noexcept { return m_candidates.empty() and m_inline_hint.empty(); }
    constexpr CompletionResult & shiftRanges(std::size_t delta) & noexcept
    {
        const std::size_t max_pos = std::numeric_limits<std::size_t>::max();
        for (CompletionCandidate & candidate : m_candidates) {
            if (candidate.m_replace_begin > max_pos - delta) {
                candidate.m_replace_begin = max_pos;
            } else {
                candidate.m_replace_begin += delta;
            }
            if (candidate.m_replace_end > max_pos - delta) {
                candidate.m_replace_end = max_pos;
            } else {
                candidate.m_replace_end += delta;
            }
        }
        return *this;
    }
    constexpr CompletionResult shiftRanges(std::size_t delta) && noexcept
    {
        this->shiftRanges(delta);
        return std::move(*this);
    }
    constexpr void clear() noexcept
    {
        m_candidates.clear();
        m_inline_hint.clear();
    }
    constexpr bool operator==(const CompletionResult &) const noexcept = default;

    std::vector<CompletionCandidate> m_candidates {};
    std::string m_inline_hint {};
};

} // namespace lcf::cli
