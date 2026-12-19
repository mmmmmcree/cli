#pragma once

#include <cli/config/macros.h>

#include <concepts>
#include <expected>
#include <ranges>
#include <string_view>
#include <system_error>

LCF_CLI_EXPORT
namespace lcf::cli::utils {

template <typename T>
struct value_traits;

} // namespace lcf::cli::utils

LCF_CLI_EXPORT
namespace lcf::cli {

template <typename T>
concept cli_integer_c = std::integral<T>
    and not std::same_as<T, bool>
    and not std::same_as<T, char>
    and not std::same_as<T, wchar_t>
    and not std::same_as<T, char8_t>
    and not std::same_as<T, char16_t>
    and not std::same_as<T, char32_t>;

template <typename T>
concept cli_float_c = std::same_as<T, float> or std::same_as<T, double>;

template <typename T>
concept value_parsable_c = requires(std::string_view text) {
    { utils::value_traits<T>::parse(text) } -> std::same_as<std::expected<T, std::error_code>>;
    { utils::value_traits<T>::type_name() } -> std::convertible_to<std::string_view>;
};

struct ChoiceSpec;

template <typename R>
concept choice_string_range_c = std::ranges::input_range<R>
    and std::convertible_to<std::ranges::range_reference_t<R>, std::string_view>;

template <typename R>
concept choice_spec_range_c = std::ranges::input_range<R>
    and std::convertible_to<std::ranges::range_reference_t<R>, ChoiceSpec>
    and (not std::convertible_to<std::ranges::range_reference_t<R>, std::string_view>);

} // namespace lcf::cli
