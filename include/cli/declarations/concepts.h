#pragma once

#include <concepts>
#include <expected>
#include <optional>
#include <ranges>
#include <string_view>
#include <system_error>
#include <type_traits>
#include <vector>

namespace lcf::cli {

template <typename T>
struct ValueTraits;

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

template <typename T>
concept value_parsable_c = requires(std::string_view text) {
    { ValueTraits<T>::parse(text) } -> std::same_as<std::expected<T, std::error_code>>;
    { ValueTraits<T>::typeName() } -> std::convertible_to<std::string_view>;
};

struct ChoiceSpec;

template <typename R>
concept choice_string_range_c = std::ranges::input_range<R>
    and std::convertible_to<std::ranges::range_reference_t<R>, std::string_view>;

template <typename R>
concept choice_spec_range_c = std::ranges::input_range<R>
    and std::convertible_to<std::ranges::range_reference_t<R>, ChoiceSpec>;

} // namespace lcf::cli
