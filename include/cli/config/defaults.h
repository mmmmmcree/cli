#pragma once

#include <cli/config/macros.h>

#include <cstddef>
#include <string_view>

LCF_CLI_EXPORT
namespace lcf::cli::config {

inline constexpr std::string_view k_default_help_flag_names = "-h,--help";
inline constexpr std::string_view k_default_help_flag_description = "Show help message";
inline constexpr std::size_t k_default_scratch_bytes = 4096u;

} // namespace lcf::cli::config
