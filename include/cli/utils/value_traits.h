#pragma once

#include <cli/declarations/concepts.h>
#include <cli/error.h>

#include <algorithm>
#include <array>
#include <charconv>
#include <concepts>
#include <expected>
#include <filesystem>
#include <format>
#include <ranges>
#include <string>
#include <string_view>
#include <system_error>

namespace lcf::cli {

namespace details {

constexpr char to_ascii_lower(char ch) noexcept
{
    return static_cast<char>(ch + static_cast<int>(ch >= 'A' and ch <= 'Z') * ('a' - 'A'));
}

constexpr bool iequals_ascii(std::string_view lhs, std::string_view rhs) noexcept
{
    return std::ranges::equal(lhs, rhs, {}, to_ascii_lower, to_ascii_lower);
}

template <typename T>
std::string format_default_value(const T & value)
{
    if constexpr (std::same_as<T, bool>) {
        return value ? "true" : "false";
    } else if constexpr (cli_integer_c<T> or cli_float_c<T>) {
        return std::format("{}", value);
    } else if constexpr (std::same_as<T, std::string>) {
        return value;
    } else if constexpr (std::same_as<T, std::filesystem::path>) {
        return value.string();
    } else if constexpr (is_optional_v<T>) {
        if (value.has_value()) { return format_default_value(*value); }
        return {};
    } else {
        return {};
    }
}

} // namespace details

template <>
struct ValueTraits<bool>
{
    static constexpr std::string_view typeName() noexcept { return "BOOL"; }
    static std::expected<bool, std::error_code> parse(std::string_view text) noexcept
    {
        constexpr std::array<std::string_view, 4> k_true_literals {"true", "1", "yes", "on"};
        constexpr std::array<std::string_view, 4> k_false_literals {"false", "0", "no", "off"};
        const auto match = [text](std::string_view literal) noexcept {
            return details::iequals_ascii(text, literal);
        };
        if (std::ranges::any_of(k_true_literals, match)) { return true; }
        if (std::ranges::any_of(k_false_literals, match)) { return false; }
        return std::unexpected(make_error_code(errc::invalid_value));
    }
};

template <cli_integer_c T>
struct ValueTraits<T>
{
    static constexpr std::string_view typeName() noexcept
    {
        if constexpr (std::signed_integral<T>) { return "INT"; }
        else { return "UINT"; }
    }
    static std::expected<T, std::error_code> parse(std::string_view text) noexcept
    {
        if (text.empty()) { return std::unexpected(make_error_code(errc::invalid_value)); }
        T value {};
        const char * const last = text.data() + text.size();
        const auto [ptr, ec] = std::from_chars(text.data(), last, value);
        if (ec != std::errc {} or ptr != last) {
            return std::unexpected(make_error_code(errc::invalid_value));
        }
        return value;
    }
};

template <cli_float_c T>
struct ValueTraits<T>
{
    static constexpr std::string_view typeName() noexcept { return "FLOAT"; }
    static std::expected<T, std::error_code> parse(std::string_view text) noexcept
    {
        if (text.empty()) { return std::unexpected(make_error_code(errc::invalid_value)); }
        T value {};
        const char * const last = text.data() + text.size();
        const auto [ptr, ec] = std::from_chars(text.data(), last, value);
        if (ec != std::errc {} or ptr != last) {
            return std::unexpected(make_error_code(errc::invalid_value));
        }
        return value;
    }
};

template <>
struct ValueTraits<std::string>
{
    static constexpr std::string_view typeName() noexcept { return "TEXT"; }
    static std::expected<std::string, std::error_code> parse(std::string_view text)
    {
        return std::string {text};
    }
};

template <>
struct ValueTraits<std::filesystem::path>
{
    static constexpr std::string_view typeName() noexcept { return "PATH"; }
    static std::expected<std::filesystem::path, std::error_code> parse(std::string_view text)
    {
        return std::filesystem::path {text};
    }
};

} // namespace lcf::cli
