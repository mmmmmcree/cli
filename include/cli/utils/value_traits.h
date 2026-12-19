#pragma once

#include <cli/config/macros.h>
#include <cli/declarations/concepts.h>
#include <cli/error.h>

#include <algorithm>
#include <array>
#include <charconv>
#include <concepts>
#include <expected>
#include <filesystem>
#include <format>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <type_traits>
#include <vector>

LCF_CLI_EXPORT
namespace lcf::cli::utils {

template <typename T>
struct is_optional : std::false_type {};

template <typename T>
struct is_optional<std::optional<T>> : std::true_type {};

template <typename T>
inline constexpr bool is_optional_v = is_optional<T>::value;

template <typename T>
struct is_vector : std::false_type {};

template <typename T, typename Alloc>
struct is_vector<std::vector<T, Alloc>> : std::true_type {};

template <typename T>
inline constexpr bool is_vector_v = is_vector<T>::value;

template <typename T>
struct unwrapped_value { using type = T; };

template <typename T>
struct unwrapped_value<std::optional<T>> { using type = T; };

template <typename T, typename Alloc>
struct unwrapped_value<std::vector<T, Alloc>> { using type = T; };

template <typename T>
using unwrapped_value_t = typename unwrapped_value<T>::type;

namespace details {

constexpr char to_ascii_lower(char ch) noexcept
{ return static_cast<char>(ch + static_cast<int>(ch >= 'A' and ch <= 'Z') * ('a' - 'A')); }

constexpr bool iequals_ascii(std::string_view lhs, std::string_view rhs) noexcept
{ return std::ranges::equal(lhs, rhs, {}, to_ascii_lower, to_ascii_lower); }

template <typename T>
std::string format_default_value(const T & value)
{
    if constexpr (std::same_as<T, bool>) {
        if (value) { return "true"; }
        return "false";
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
struct value_traits<bool>
{
    static constexpr std::string_view type_name() noexcept { return "BOOL"; }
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
struct value_traits<T>
{
    static constexpr std::string_view type_name() noexcept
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
struct value_traits<T>
{
    static constexpr std::string_view type_name() noexcept { return "FLOAT"; }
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
struct value_traits<std::string>
{
    static constexpr std::string_view type_name() noexcept { return "TEXT"; }
    static std::expected<std::string, std::error_code> parse(std::string_view text) { return std::string {text}; }
};

template <>
struct value_traits<std::filesystem::path>
{
    static constexpr std::string_view type_name() noexcept { return "PATH"; }
    static std::expected<std::filesystem::path, std::error_code> parse(std::string_view text) { return std::filesystem::path {text}; }
};

} // namespace lcf::cli::utils
