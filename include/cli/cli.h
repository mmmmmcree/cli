#pragma once

#include <cli/Command.h>
#include <cli/CommandOption.h>
#include <cli/CommandRegistry.h>
#include <cli/config/defaults.h>
#include <cli/declarations/concepts.h>
#include <cli/declarations/enums.h>
#include <cli/declarations/structs.h>
#include <cli/error.h>
#include <cli/export.h>
#include <cli/options.h>
#include <cli/tokenizer.h>
#include <cli/utils/argv.h>
#include <cli/utils/value_traits.h>

namespace lcf::cli {

LCF_CLI_API int version() noexcept;

} // namespace lcf::cli
