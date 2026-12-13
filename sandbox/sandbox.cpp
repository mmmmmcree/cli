#include <cli/cli.h>

#include <array>
#include <cstddef>
#include <format>
#include <iostream>
#include <memory_resource>
#include <string>

namespace cli = lcf::cli;

int main()
{
    std::array<std::byte, 8192> buf {};
    std::pmr::monotonic_buffer_resource pool {buf.data(), buf.size()};

    cli::CommandRegistry registry {cli::RegistryOptions {}.setName("cli_sandbox").setMemoryResource(pool)};

    std::string text;
    cli::Command echo = registry.addCommand("/echo", "Echo text");
    echo.addPositional("text", text, "Text to echo").setRequired(true).setRestOfLine(true);
    echo.setCallback([&] { std::cout << std::format("echo: {}\n", text); });

    const auto comp = registry.complete("/ec", 3u);
    std::cout << std::format("hint='{}'\n", comp.getInlineHint());

    const auto res = registry.parseLine("/echo hello from lcf::cli sandbox");
    if (not res) {
        std::cerr << res.error().getMessage() << '\n';
        return 1;
    }
    return 0;
}
