#include <cli/error.h>

#include <array>
#include <cstddef>
#include <string>
#include <string_view>

namespace lcf::cli {

namespace {

constexpr std::array<std::string_view, 13> k_error_messages {{
    "success",
    "invalid CLI specification",
    "duplicate command or option name",
    "unterminated quote",
    "trailing escape character",
    "unknown command",
    "unknown option",
    "missing option value",
    "unexpected option value",
    "invalid value",
    "missing required argument",
    "unexpected positional argument",
    "validation failed",
}};

class CliErrorCategory final : public std::error_category
{
public:
    const char * name() const noexcept override { return "lcf.cli"; }
    std::string message(int value) const override
    {
        if (const auto message_index = static_cast<std::size_t>(value); value >= 0 and message_index < k_error_messages.size()) {
            return std::string {k_error_messages[message_index]};
        }
        return "unknown CLI error";
    }
};

} // namespace

const std::error_category & error_category() noexcept
{
    static const CliErrorCategory k_category {};
    return k_category;
}

} // namespace lcf::cli
