#include <cli/cli.h>

#include <array>
#include <cstddef>
#include <format>
#include <iostream>
#include <memory_resource>
#include <string>
#include <string_view>

namespace cli = lcf::cli;

int main(int argc, char ** argv)
{
    std::array<std::byte, 16384> arena_buf {};
    std::pmr::monotonic_buffer_resource arena {arena_buf.data(), arena_buf.size()};

    // 1. Startup argv parsing (configure root Command directly)
    bool demo_mode = false;
    std::string user_name = "world";

    cli::CommandRegistry startup {
        cli::RegistryOptions {}
            .setName("cli_example_basic")
            .setDescription("Demonstrates lcf::cli startup argv + runtime REPL parsing and completion.")
            .setMemoryResource(arena)};
    cli::Command startup_root = startup.root();
    startup_root.addFlag("--demo", demo_mode, "Run non-interactive scripted REPL demo");
    startup_root.addOption("-n,--name", user_name, "Greeting target name");

    const auto startup_res = cli::utils::parse_argv(startup, argc, argv);
    if (not startup_res) {
        std::cerr << std::format("Argument error: {}\n", startup_res.error().getMessage());
        return 1;
    }
    if (startup_res->isHelpRequested()) {
        std::cout << startup_res->getHelpText();
        return 0;
    }

    // 2. Runtime REPL command registry with PMR arena + choices + rest-of-line + completion
    cli::CommandRegistry repl {
        cli::RegistryOptions {}
            .setName("repl")
            .setDescription("Interactive command router powered by lcf::cli.")
            .setMemoryResource(arena)};
    repl.root().setRequireSubcommand(true);

    std::string log_level = "info";
    std::string log_message;
    bool loud = false;
    int repeat = 1;

    cli::Command log_cmd = repl.addCommand("/log", "Emit a formatted log message");
    log_cmd.addFlag("-v,--verbose", loud, "Upper-case prefix");
    log_cmd.addOption("-r,--repeat", repeat, "Repeat count");
    log_cmd.addPositional("level", log_level, "Severity level")
        .setRequired(true)
        .setChoices({
            {"trace", "Trace verbosity"},
            {"debug", "Debug verbosity"},
            {"info", "Informational message"},
            {"warn", "Warning message"},
            {"error", "Error message"},
        });
    log_cmd.addPositional("message", log_message, "Message body")
        .setRequired(true)
        .setRestOfLine(true);
    log_cmd.setCallback([&] {
        for (int i = 0; i < repeat; ++i) {
            std::cout << std::format("[{}{}] {}\n", log_level, loud ? "!" : "", log_message);
        }
    });

    std::string target_help;
    cli::Command help_cmd = repl.addCommand("/help", "Show command help");
    help_cmd.addPositional("command", target_help, "Optional subcommand name");
    help_cmd.setCallback([&] {
        if (auto sub = repl.findCommand(target_help); not target_help.empty() and sub) {
            std::cout << sub.formatHelp();
        } else {
            std::cout << repl.formatHelp();
        }
    });

    bool quit_requested = false;
    repl.addCommand("/quit", "Exit REPL")
        .addAlias("/exit")
        .setCallback([&] { quit_requested = true; });

    std::cout << std::format("Hello, {}!\n", user_name);

    if (demo_mode) {
        const auto comp = repl.complete("/log w", 6u);
        std::cout << std::format("Completion for '/log w': hint='{}', count={}\n",
            comp.getInlineHint(), comp.getCandidates().size());

        constexpr std::array<std::string_view, 4> k_script {{
            "/help",
            "/log -v -r 2 warn disk space low",
            "/log info defaults restored cleanly",
            "/exit",
        }};
        for (const std::string_view line : k_script) {
            const auto res = repl.parseLine(line);
            if (not res) {
                std::cerr << std::format("Parse error: {}\n", res.error().getMessage());
                return 1;
            }
            if (res->isHelpRequested()) { std::cout << res->getHelpText(); }
            if (quit_requested) { break; }
        }
        return 0;
    }

    std::cout << "Type '/help' or '/quit'.\n";
    std::string line;
    while (not quit_requested) {
        std::cout << "repl> " << std::flush;
        if (not std::getline(std::cin, line)) { break; }
        if (not line.empty() and line.back() == '\r') { line.pop_back(); }
        if (line.empty()) { continue; }
        const auto res = repl.parseLine(line);
        if (not res) {
            std::cerr << std::format("error: {}\n", res.error().getMessage());
        } else if (res->isHelpRequested()) {
            std::cout << res->getHelpText();
        }
    }
    return 0;
}
