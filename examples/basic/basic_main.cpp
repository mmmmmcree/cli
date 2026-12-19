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

    // 1. Launch argv parsing (configure root Command directly)
    bool demo_mode = false;
    std::string user_name = "world";

    cli::CommandRegistry launch_registry {
        cli::RegistryOptions {}
            .setName("cli_example_basic")
            .setDescription("Demonstrates lcf::cli launch argv + runtime REPL parsing and completion.")
            .setMemoryResource(arena)};
    cli::Command launch_root = launch_registry.getRoot();
    launch_root.addFlag("--demo", demo_mode, "Run non-interactive scripted REPL demo");
    launch_root.addOption("-n,--name", user_name, "Greeting target name");

    const auto launch_res = cli::utils::parse_argv(launch_registry, argc, argv);
    if (not launch_res) {
        std::cerr << std::format("Argument error: {}\n", launch_res.error().getMessage());
        return 1;
    }
    if (launch_res->isHelpRequested()) {
        std::cout << launch_res->getHelpText();
        return 0;
    }

    // 2. Runtime REPL command registry with PMR arena + choices + rest-of-line + completion
    cli::CommandRegistry repl_registry {
        cli::RegistryOptions {}
            .setName("repl")
            .setDescription("Interactive command router powered by lcf::cli.")
            .setMemoryResource(arena)};
    repl_registry.getRoot().setRequireSubcommand(true);

    std::string log_level = "info";
    std::string log_message;
    bool loud = false;
    int repeat = 1;

    cli::Command log_cmd = repl_registry.addCommand("/log", "Emit a formatted log message");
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
        std::string_view suffix {};
        if (loud) { suffix = "!"; }
        for (int i = 0; i < repeat; ++i) {
            std::cout << std::format("[{}{}] {}\n", log_level, suffix, log_message);
        }
    });

    std::string target_help;
    cli::Command help_cmd = repl_registry.addCommand("/help", "Show command help");
    help_cmd.addPositional("command", target_help, "Optional subcommand name");
    help_cmd.setCallback([&] {
        if (auto sub = repl_registry.findCommand(target_help); not target_help.empty() and sub) {
            std::cout << sub.formatHelp();
        } else {
            std::cout << repl_registry.formatHelp();
        }
    });

    bool quit_requested = false;
    repl_registry.addCommand("/quit", "Exit REPL")
        .addAlias("/exit")
        .setCallback([&] { quit_requested = true; });

    std::cout << std::format("Hello, {}!\n", user_name);

    if (demo_mode) {
        const auto comp = repl_registry.complete("/log w", 6u);
        std::cout << std::format("Completion for '/log w': hint='{}', count={}\n",
            comp.getInlineHint(), comp.getCandidates().size());

        constexpr std::array<std::string_view, 4> k_script {{
            "/help",
            "/log -v -r 2 warn disk space low",
            "/log info defaults restored cleanly",
            "/exit",
        }};
        for (const std::string_view line : k_script) {
            const auto res = repl_registry.parseLine(line);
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
        const auto res = repl_registry.parseLine(line);
        if (not res) {
            std::cerr << std::format("error: {}\n", res.error().getMessage());
        } else if (res->isHelpRequested()) {
            std::cout << res->getHelpText();
        }
    }
    return 0;
}
