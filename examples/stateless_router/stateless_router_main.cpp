#include <cli/cli.h>

#include <array>
#include <cstddef>
#include <format>
#include <iostream>
#include <string>
#include <string_view>

namespace cli = lcf::cli;

namespace {

struct SessionContext
{
    std::string m_name {};
    int m_messages = 0;
};

constexpr std::array<cli::ChoiceSpec, 3> k_levels {{
    {"info", "Informational entry"},
    {"warn", "Warning entry"},
    {"error", "Error entry"},
}};

void print_session_log(const cli::ParseResult & res, SessionContext & ctx)
{
    const std::string level = res.getValueOr<std::string>("--level", "info");
    const int repeat = res.getValueOr<int>("--repeat", 1);
    const std::string message = res.getValueOr<std::string>("message", "");
    for (int i = 0; i < repeat; ++i) {
        ++ctx.m_messages;
        std::cout << std::format("[{} #{} {}] {}\n", ctx.m_name, ctx.m_messages, level, message);
    }
}

} // namespace

int main()
{
    // Build one immutable schema with unbound typed options and context callbacks.
    cli::CommandRegistry registry {
        cli::RegistryOptions {}
            .setName("router")
            .setDescription("Shared read-only command registry routing into multiple session contexts.")};
    registry.getRoot().setRequireSubcommand(true);

    cli::Command log_cmd = registry.addCommand("/log", "Emit a message for the target session");
    log_cmd.addOption<std::string>("-l,--level", "Severity level", "info").setChoices(k_levels);
    log_cmd.addOption<int>("-r,--repeat", "Repeat count", 1);
    log_cmd.addPositional<std::string>("message", "Message text").setRequired(true).setRestOfLine(true);
    log_cmd.setCallback<SessionContext>(print_session_log);

    cli::Command stat_cmd = registry.addCommand("/stat", "Show session counters");
    stat_cmd.setCallback<SessionContext>([](SessionContext & ctx) {
        std::cout << std::format("[{}] total messages: {}\n", ctx.m_name, ctx.m_messages);
    });

    if (const auto valid = registry.validate(); not valid) {
        std::cerr << std::format("Registry validation failed: {}\n", valid.error().getMessage());
        return 1;
    }

    const cli::CommandRegistry & const_reg = registry;
    std::array<SessionContext, 2> sessions {{
        {.m_name = "session-0"},
        {.m_name = "session-1"},
    }};

    constexpr std::array<std::string_view, 4> k_inputs {{
        "[0]/log --level warn --repeat 2 cache near limit",
        "[1]/log hello from session 1",
        "[0]/stat",
        "[1]/stat",
    }};
    for (const std::string_view line : k_inputs) {
        if (line.size() < 4u or line[0] != '[' or line[2] != ']' or line[1] < '0' or line[1] > '9') { continue; }
        const auto index = static_cast<std::size_t>(line[1] - '0');
        if (index >= sessions.size()) { continue; }
        const std::string_view command = line.substr(3u);
        const auto parsed = const_reg.parseLine(command, sessions[index]);
        if (not parsed) {
            std::cerr << std::format("Parse error for '{}': {}\n", line, parsed.error().getMessage());
            return 1;
        }
    }

    // Prefix-shifted completion for addressed commands (e.g. "[1]/log --level w").
    const std::string_view addressed = "[1]/log --level w";
    constexpr std::size_t k_prefix_len = 3u;
    const cli::CompletionResult shifted =
        const_reg.complete(addressed.substr(k_prefix_len), addressed.size() - k_prefix_len).shiftRanges(k_prefix_len);
    for (const cli::CompletionCandidate & cand : shifted.getCandidates()) {
        std::cout << std::format(
            "Completion for '{}': [{}, {}) -> '{}' (hint='{}')\n",
            addressed, cand.getReplaceBegin(), cand.getReplaceEnd(), cand.getInsertText(), shifted.getInlineHint());
    }
    return 0;
}
