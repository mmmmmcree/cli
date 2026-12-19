#pragma once

#include <cli/config/macros.h>
#include <cli/export.h>

#include <system_error>
#include <type_traits>
#include <utility>

LCF_CLI_EXPORT
namespace lcf::cli {

enum class errc : int
{
    ok = 0,
    invalid_spec,
    duplicate_name,
    unterminated_quote,
    trailing_escape,
    unknown_command,
    unknown_option,
    missing_option_value,
    unexpected_option_value,
    invalid_value,
    missing_required,
    unexpected_positional,
    validation_failed,
};

LCF_CLI_API const std::error_category & error_category() noexcept;

inline std::error_code make_error_code(errc code) noexcept
{ return {std::to_underlying(code), error_category()}; }

} // namespace lcf::cli

template <>
struct std::is_error_code_enum<lcf::cli::errc> : std::true_type {};
