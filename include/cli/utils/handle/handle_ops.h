#pragma once

#include <cli/config/macros.h>
#include <cli/utils/handle/handle_concepts.h>

#include <compare>
#include <concepts>
#include <cstddef>
#include <functional>

LCF_CLI_EXPORT
namespace lcf::cli::utils {

template <typename Lhs, typename Rhs> requires details::compatible_handle_wrapper_pair_c<Lhs, Rhs>
constexpr bool operator==(const Lhs & lhs, const Rhs & rhs) noexcept { return lhs.get() == rhs.get(); }

template <typename Lhs, typename Rhs>
requires details::compatible_handle_wrapper_pair_c<Lhs, Rhs> and std::three_way_comparable_with<typename Lhs::handle_t, typename Rhs::handle_t>
constexpr auto operator<=>(const Lhs & lhs, const Rhs & rhs) noexcept(noexcept(std::compare_three_way {}(lhs.get(), rhs.get())))
{ return std::compare_three_way {}(lhs.get(), rhs.get()); }

} // namespace lcf::cli::utils

namespace std {

template <lcf::cli::utils::handle_wrapper_c Wrapper>
requires requires(const typename Wrapper::handle_t & raw) {
    { std::hash<typename Wrapper::handle_t> {}(raw) } -> std::convertible_to<std::size_t>;
}
struct hash<Wrapper>
{
    constexpr std::size_t operator()(const Wrapper & handle) const noexcept(noexcept(std::hash<typename Wrapper::handle_t> {}(handle.get())))
    { return std::hash<typename Wrapper::handle_t> {}(handle.get()); }
};

} // namespace std
