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
} // namespace utils

using lcf::cli::version;
using lcf::cli::errc;
using lcf::cli::cli_category;
using lcf::cli::make_error_code;

using lcf::cli::CompletionKind;
using lcf::cli::CommandOptionKind;

using lcf::cli::cli_integer_c;
using lcf::cli::cli_float_c;
using lcf::cli::is_optional;
using lcf::cli::is_optional_v;
using lcf::cli::is_vector;
using lcf::cli::is_vector_v;
using lcf::cli::unwrapped_value;
using lcf::cli::unwrapped_value_t;
using lcf::cli::ValueTraits;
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
using lcf::cli::CommandOption;
using lcf::cli::Command;
using lcf::cli::CommandRegistry;
using lcf::cli::split_command_line;

} // namespace lcf::cli
