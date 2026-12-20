#pragma once

#include <cli/config/macros.h>
#include <cli/details/binding.h>

#include <concepts>
#include <expected>
#include <functional>
#include <string>
#include <type_traits>
#include <utility>

LCF_CLI_EXPORT
namespace lcf::cli::details {

template <typename T>
struct is_std_function : std::false_type {};

template <typename Sig>
struct is_std_function<std::function<Sig>> : std::true_type {};

template <typename F>
inline constexpr bool is_nullable_callable_v =
    std::is_pointer_v<std::remove_cvref_t<F>>
    or std::is_member_pointer_v<std::remove_cvref_t<F>>
    or is_std_function<std::remove_cvref_t<F>>::value;

template <typename R>
concept callback_return_c = std::same_as<R, void> or std::convertible_to<R, std::expected<void, std::string>>;

template <typename F, typename... Args>
concept callback_with_args_c = std::invocable<std::decay_t<F> &, Args...>
    and callback_return_c<std::invoke_result_t<std::decay_t<F> &, Args...>>;

template <typename F>
concept command_callback_c = std::copy_constructible<std::decay_t<F>>
    and (callback_with_args_c<F>
        or ((not std::invocable<std::decay_t<F> &>) and callback_with_args_c<F, const ParseResult &>));

template <typename Ctx, typename F>
concept context_callback_c = (not std::is_reference_v<Ctx>)
    and std::copy_constructible<std::decay_t<F>>
    and (callback_with_args_c<F, const ParseResult &, Ctx &>
        or ((not std::invocable<std::decay_t<F> &, const ParseResult &, Ctx &>) and callback_with_args_c<F, Ctx &>));

template <typename Fn, typename... Args>
std::expected<void, std::string> invoke_callback(Fn & callable, Args &&... args)
{
    if constexpr (std::same_as<std::invoke_result_t<Fn &, Args...>, void>) {
        std::invoke(callable, std::forward<Args>(args)...);
        return {};
    } else {
        return std::invoke(callable, std::forward<Args>(args)...);
    }
}

template <typename F>
parse_callback_t wrap_callback(F && callback)
{
    if constexpr (is_nullable_callable_v<F>) {
        if (not callback) { return {}; }
    }
    using Fn = std::decay_t<F>;
    return [callable = Fn {std::forward<F>(callback)}](
        [[maybe_unused]] const ParseResult & result, ContextRef) mutable -> std::expected<void, std::string> {
        if constexpr (std::invocable<Fn &>) {
            return invoke_callback(callable);
        } else {
            return invoke_callback(callable, result);
        }
    };
}

template <typename Ctx, typename F>
parse_callback_t wrap_context_callback(F && callback)
{
    if constexpr (is_nullable_callable_v<F>) {
        if (not callback) { return {}; }
    }
    using Fn = std::decay_t<F>;
    return [callable = Fn {std::forward<F>(callback)}](
        [[maybe_unused]] const ParseResult & result, ContextRef context) mutable -> std::expected<void, std::string> {
        Ctx * ctx_p = context.as<Ctx>();
        if (ctx_p == nullptr) { return std::unexpected(std::string {"missing or mismatched parse context"}); }
        if constexpr (std::invocable<Fn &, const ParseResult &, Ctx &>) {
            return invoke_callback(callable, result, *ctx_p);
        } else {
            return invoke_callback(callable, *ctx_p);
        }
    };
}

} // namespace lcf::cli::details
