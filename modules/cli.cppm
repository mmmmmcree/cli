module;

#include <cli/cli.h>

export module lcf.cli;

export namespace lcf::cli {

namespace config {
using lcf::cli::config::k_default_help_flag_names;
using lcf::cli::config::k_default_help_flag_description;
using lcf::cli::config::k_default_scratch_bytes;
} // namespace config

namespace utils {
using lcf::cli::utils::parse_argv;

using lcf::cli::utils::is_optional;
using lcf::cli::utils::is_optional_v;
using lcf::cli::utils::is_vector;
using lcf::cli::utils::is_vector_v;
using lcf::cli::utils::unwrapped_value;
using lcf::cli::utils::unwrapped_value_t;
using lcf::cli::utils::value_traits;

using lcf::cli::utils::adopt_handle_t;
using lcf::cli::utils::retain_handle_t;
using lcf::cli::utils::adopt_handle;
using lcf::cli::utils::retain_handle;
using lcf::cli::utils::handle_c;
using lcf::cli::utils::handle_traits;
using lcf::cli::utils::handle_traits_c;
using lcf::cli::utils::unique_handle_traits;
using lcf::cli::utils::unique_handle_traits_c;
using lcf::cli::utils::shared_handle_traits;
using lcf::cli::utils::shared_handle_traits_c;
using lcf::cli::utils::BorrowedHandle;
using lcf::cli::utils::UniqueHandle;
using lcf::cli::utils::SharedHandle;
using lcf::cli::utils::is_borrowed_handle_v;
using lcf::cli::utils::is_unique_handle_v;
using lcf::cli::utils::is_shared_handle_v;
using lcf::cli::utils::handle_wrapper_c;
using lcf::cli::utils::owning_handle_wrapper_c;
using lcf::cli::utils::operator==;
using lcf::cli::utils::operator<=>;
using lcf::cli::utils::OutHandleProxy;
using lcf::cli::utils::adopt_out_t;
using lcf::cli::utils::adopt_out;
} // namespace utils

using lcf::cli::errc;
using lcf::cli::error_category;
using lcf::cli::make_error_code;

using lcf::cli::ECompletionKind;
using lcf::cli::ECommandOptionKind;

using lcf::cli::cli_integer_c;
using lcf::cli::cli_float_c;
using lcf::cli::value_parsable_c;
using lcf::cli::choice_string_range_c;
using lcf::cli::choice_spec_range_c;

using lcf::cli::ChoiceSpec;
using lcf::cli::TokenSpan;
using lcf::cli::ParseError;
using lcf::cli::CompletionCandidate;
using lcf::cli::CompletionResult;
using lcf::cli::ParseResult;

using lcf::cli::RegistryOptions;
using lcf::cli::OptionView;
using lcf::cli::CommandOption;
using lcf::cli::CommandView;
using lcf::cli::Command;
using lcf::cli::CommandRegistry;
using lcf::cli::split_command_line;

} // namespace lcf::cli
