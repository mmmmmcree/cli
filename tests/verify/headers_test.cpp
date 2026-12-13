#if !LCF_TEST_USE_MODULES
    #include "library_under_test.h"
#endif

#include <gtest/gtest.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <memory_resource>
#include <optional>
#include <ranges>
#include <string>
#include <string_view>
#include <vector>

#if LCF_TEST_USE_MODULES
    #include "library_under_test.h"
#endif

namespace cli = lcf::cli;
namespace stdr = std::ranges;

namespace {

class CountingResource final : public std::pmr::memory_resource
{
public:
    explicit CountingResource(std::pmr::memory_resource * upstream = std::pmr::get_default_resource()) noexcept :
        m_upstream_p(upstream) {}
    std::size_t getAllocCount() const noexcept { return m_alloc_count; }
    std::size_t getActiveBytes() const noexcept { return m_active_bytes; }
private:
    void * do_allocate(std::size_t bytes, std::size_t alignment) override
    {
        void * ptr = m_upstream_p->allocate(bytes, alignment);
        ++m_alloc_count;
        m_active_bytes += bytes;
        return ptr;
    }
    void do_deallocate(void * ptr, std::size_t bytes, std::size_t alignment) override
    {
        m_active_bytes -= bytes;
        m_upstream_p->deallocate(ptr, bytes, alignment);
    }
    bool do_is_equal(const std::pmr::memory_resource & other) const noexcept override
    {
        return this == &other;
    }
private:
    std::pmr::memory_resource * m_upstream_p = nullptr;
    std::size_t m_alloc_count = 0;
    std::size_t m_active_bytes = 0;
};

struct ColorTag
{
    std::string m_name {};
};

} // namespace

template <>
struct lcf::cli::ValueTraits<ColorTag>
{
    static constexpr std::string_view typeName() noexcept { return "COLOR"; }
    static std::expected<ColorTag, std::error_code> parse(std::string_view text)
    {
        if (text.starts_with('#') and text.size() == 7u) {
            return ColorTag {.m_name = std::string {text}};
        }
        return std::unexpected(make_error_code(errc::invalid_value));
    }
};

TEST(CliTokenizer, SplitsQuotesEscapesAndOffsets)
{
    const auto tokens = cli::split_command_line(R"(  /log "hello \"world\"" 'a b' foo\ bar ""  )");
    ASSERT_TRUE(tokens.has_value());
    ASSERT_EQ(tokens->size(), 5u);
    EXPECT_EQ((*tokens)[0].getText(), "/log");
    EXPECT_EQ((*tokens)[0].getBegin(), 2u);
    EXPECT_EQ((*tokens)[0].getEnd(), 6u);
    EXPECT_FALSE((*tokens)[0].isQuoted());
    EXPECT_EQ((*tokens)[1].getText(), "hello \"world\"");
    EXPECT_TRUE((*tokens)[1].isQuoted());
    EXPECT_EQ((*tokens)[2].getText(), "a b");
    EXPECT_TRUE((*tokens)[2].isQuoted());
    EXPECT_EQ((*tokens)[3].getText(), "foo bar");
    EXPECT_EQ((*tokens)[4].getText(), "");
    EXPECT_TRUE((*tokens)[4].isQuoted());
}

TEST(CliTokenizer, ReportsUnterminatedQuotesAndTrailingEscape)
{
    const auto bad_single = cli::split_command_line("/echo 'oops");
    ASSERT_FALSE(bad_single.has_value());
    EXPECT_EQ(bad_single.error().getCode(), cli::make_error_code(cli::errc::unterminated_quote));
    EXPECT_EQ(bad_single.error().getTokenOffset(), 6u);

    const auto bad_double = cli::split_command_line("/echo \"oops");
    ASSERT_FALSE(bad_double.has_value());
    EXPECT_EQ(bad_double.error().getCode(), cli::make_error_code(cli::errc::unterminated_quote));

    const auto bad_escape = cli::split_command_line("/echo tail\\");
    ASSERT_FALSE(bad_escape.has_value());
    EXPECT_EQ(bad_escape.error().getCode(), cli::make_error_code(cli::errc::trailing_escape));
    EXPECT_EQ(bad_escape.error().getTokenOffset(), 10u);
}

TEST(CliMemory, UsesInjectedPmrResourceWithZeroLeaksAndZeroParseUpstreamAllocs)
{
    CountingResource counter {};
    {
        cli::CommandRegistry registry {cli::RegistryOptions {}.setName("tool").setMemoryResource(counter)};
        cli::Command root = registry.root();

        int port = 8080;
        bool verbose = false;
        root.addOption("-p,--port", port, "Listen port");
        root.addFlag("-v,--verbose", verbose, "Verbose output");

        // Warm once to cache spec validation.
        ASSERT_TRUE(registry.parseLine("-v -p 9000").has_value());
        EXPECT_EQ(port, 9000);
        EXPECT_TRUE(verbose);

        // Steady-state parseLine should not allocate from the upstream resource at all.
        const std::size_t before = counter.getAllocCount();
        ASSERT_TRUE(registry.parseLine("--port=443").has_value());
        EXPECT_EQ(port, 443);
        EXPECT_FALSE(verbose);
        EXPECT_EQ(counter.getAllocCount(), before);
    }
    EXPECT_EQ(counter.getActiveBytes(), 0u);
}

TEST(CliRegistry, ParsesTypedOptionsFlagsPositionalsAndNegativeNumbers)
{
    cli::CommandRegistry registry {cli::RegistryOptions {}.setName("tool")};
    cli::Command root = registry.root();

    bool flag_a = false;
    bool flag_b = false;
    bool enabled = false;
    int delta = 0;
    double ratio = 0.0;
    std::optional<std::uint16_t> port;
    std::vector<int> ids;
    std::filesystem::path output_path;
    ColorTag accent {};

    cli::CommandOption flag_v = root.addFlag("-v,--verbose", "Verbosity counter");
    root.addFlag("-a", flag_a, "Flag A");
    root.addFlag("-b", flag_b, "Flag B");
    root.addOption("--enabled", enabled, "Boolean option");
    root.addOption("-r,--ratio", ratio, "Ratio");
    root.addOption("-p,--port", port, "Optional port");
    root.addOption("-i,--id", ids, "Repeatable id");
    root.addOption("-o,--out", output_path, "Output path");
    root.addOption("--color", accent, "Custom hex color");
    root.addPositional("delta", delta, "Signed offset").setRequired(true);

    const std::array<std::string_view, 13> args {{
        "-abvv", "--enabled=yes", "-r2.5", "-p", "8443",
        "-i", "10", "--id=20", "-o", "logs/out.txt", "--color", "#ff00aa", "-42"
    }};
    const auto res = registry.parse(args);
    ASSERT_TRUE(res.has_value()) << res.error().getMessage();
    EXPECT_FALSE(res->isHelpRequested());
    EXPECT_TRUE(flag_a);
    EXPECT_TRUE(flag_b);
    EXPECT_EQ(flag_v.getCount(), 2u);
    EXPECT_TRUE(enabled);
    EXPECT_DOUBLE_EQ(ratio, 2.5);
    ASSERT_TRUE(port.has_value());
    EXPECT_EQ(*port, 8443u);
    EXPECT_EQ(ids, (std::vector<int> {10, 20}));
    EXPECT_EQ(output_path, std::filesystem::path {"logs/out.txt"});
    EXPECT_EQ(accent.m_name, "#ff00aa");
    EXPECT_EQ(delta, -42);

    const auto bad = registry.parseLine("--port 70000 1");
    ASSERT_FALSE(bad.has_value());
    EXPECT_EQ(bad.error().getCode(), cli::make_error_code(cli::errc::invalid_value));
}

TEST(CliRegistry, RestoresDefaultsAcrossRepeatedReplParses)
{
    cli::CommandRegistry registry {cli::RegistryOptions {}.setName("repl")};
    cli::Command root = registry.root();

    std::string level = "info";
    int steps = 20;
    bool loud = false;
    std::vector<std::string> tags {"default"};

    root.addOption("-l,--level", level);
    root.addOption("-s,--steps", steps);
    root.addFlag("--loud", loud);
    root.addOption("-t,--tag", tags);

    ASSERT_TRUE(registry.parseLine("-l error -s 5 --loud -t a -t b").has_value());
    EXPECT_EQ(level, "error");
    EXPECT_EQ(steps, 5);
    EXPECT_TRUE(loud);
    EXPECT_EQ(tags, (std::vector<std::string> {"a", "b"}));

    ASSERT_TRUE(registry.parseLine("").has_value());
    EXPECT_EQ(level, "info");
    EXPECT_EQ(steps, 20);
    EXPECT_FALSE(loud);
    EXPECT_EQ(tags, (std::vector<std::string> {"default"}));
}

TEST(CliRegistry, HandlesSubcommandsAliasesRestOfLineAndCallbacks)
{
    cli::CommandRegistry registry {cli::RegistryOptions {}.setName("console")};
    registry.root().setRequireSubcommand(true);

    std::string captured_level;
    std::string captured_msg;
    int callback_hits = 0;

    cli::Command log_cmd = registry.addCommand("/log", "Emit a log line");
    log_cmd.addPositional("level", captured_level)
        .setRequired(true)
        .setChoices({{"info", "Info"}, {"warn", "Warn"}, {"error", "Error"}});
    log_cmd.addPositional("message", captured_msg)
        .setRequired(true)
        .setRestOfLine(true);
    log_cmd.setCallback([&] { ++callback_hits; });

    bool quit_hit = false;
    registry.addCommand("/quit", "Quit")
        .addAlias("/exit")
        .setCallback([&] { quit_hit = true; });

    cli::Command fail_cmd = registry.addCommand("/fail", "Failing command");
    fail_cmd.setCallback([]() -> std::expected<void, std::string> {
        return std::unexpected("boom");
    });

    const auto ok = registry.parseLine("/log warn   hello   world with spaces");
    ASSERT_TRUE(ok.has_value()) << ok.error().getMessage();
    EXPECT_EQ(ok->getMatchedCommand(), log_cmd);
    EXPECT_EQ(captured_level, "warn");
    EXPECT_EQ(captured_msg, "hello   world with spaces");
    EXPECT_EQ(callback_hits, 1);

    const auto dash_ok = registry.parseLine("/log info -- -leading-dash text");
    ASSERT_TRUE(dash_ok.has_value()) << dash_ok.error().getMessage();
    EXPECT_EQ(captured_msg, "-leading-dash text");

    const std::array<std::string_view, 4> argv_tokens {{"/log", "error", "disk", "full"}};
    const auto argv_ok = registry.parse(argv_tokens);
    ASSERT_TRUE(argv_ok.has_value());
    EXPECT_EQ(captured_msg, "disk full");

    ASSERT_TRUE(registry.parseLine("/exit").has_value());
    EXPECT_TRUE(quit_hit);

    const auto failed = registry.parseLine("/fail");
    ASSERT_FALSE(failed.has_value());
    EXPECT_EQ(failed.error().getCode(), cli::make_error_code(cli::errc::validation_failed));
    EXPECT_EQ(failed.error().getMessage(), "boom");

    const auto typo = registry.parseLine("/quitt");
    ASSERT_FALSE(typo.has_value());
    EXPECT_EQ(typo.error().getCode(), cli::make_error_code(cli::errc::unknown_command));
    EXPECT_NE(typo.error().getMessage().find("/quit"), std::string_view::npos);
}

TEST(CliRegistry, HelpFlagSkipsCallbacksAndFormatsHelp)
{
    cli::CommandRegistry registry {cli::RegistryOptions {}.setName("mytool").setDescription("Demo tool")};

    bool invoked = false;
    cli::Command sub = registry.addCommand("run", "Execute job");
    int jobs = 4;
    sub.addOption("-j,--jobs", jobs, "Worker count");
    sub.setCallback([&] { invoked = true; });

    const auto root_help = registry.parseLine("--help");
    ASSERT_TRUE(root_help.has_value());
    EXPECT_TRUE(root_help->isHelpRequested());
    EXPECT_NE(root_help->getHelpText().find("Usage: mytool"), std::string_view::npos);
    EXPECT_NE(root_help->getHelpText().find("run"), std::string_view::npos);
    EXPECT_FALSE(invoked);

    const auto sub_help = registry.parseLine("run -h");
    ASSERT_TRUE(sub_help.has_value());
    EXPECT_TRUE(sub_help->isHelpRequested());
    EXPECT_EQ(sub_help->getMatchedCommand(), sub);
    EXPECT_NE(sub_help->getHelpText().find("--jobs"), std::string_view::npos);
    EXPECT_NE(sub_help->getHelpText().find("[default: 4]"), std::string_view::npos);
    EXPECT_FALSE(invoked);
}

TEST(CliRegistry, ParseArgvHelperWorksWithMainStyleArgv)
{
    cli::CommandRegistry registry {cli::RegistryOptions {}.setName("prog")};
    cli::Command root = registry.root();

    bool smoke = false;
    std::string title = "default";
    root.addFlag("--smoke", smoke, "Smoke mode");
    root.addOption("--title", title, "Window title");

    const std::array<const char *, 4> argv {{"prog.exe", "--smoke", "--title", "Hello"}};
    const auto res = cli::utils::parse_argv(registry, static_cast<int>(argv.size()), argv.data());
    ASSERT_TRUE(res.has_value());
    EXPECT_TRUE(smoke);
    EXPECT_EQ(title, "Hello");
}

TEST(CliCompleter, CompletesSubcommandsOptionsValuesPositionalsAndHints)
{
    cli::CommandRegistry registry {cli::RegistryOptions {}.setName("console")};

    std::string level;
    std::string file;
    int steps = 10;

    cli::Command log_cmd = registry.addCommand("/log", "Emit log");
    log_cmd.addOption("-l,--level", level, "Log level")
        .setChoices({{"trace", "Trace"}, {"debug", "Debug"}, {"warn", "Warn"}});
    log_cmd.addOption("-s,--steps", steps, "Step count");
    log_cmd.addPositional("target", file, "Target file")
        .setCompleter([](std::string_view prefix, std::vector<cli::CompletionCandidate> & out) {
            for (const std::string_view name : std::array<std::string_view, 2> {"alpha.txt", "beta.txt"}) {
                if (name.starts_with(prefix)) {
                    out.push_back(cli::CompletionCandidate {.m_insert_text = std::string {name}, .m_description = "File"});
                }
            }
        });
    registry.addCommand("/clear", "Clear screen");

    const auto c1 = registry.complete("/lo", 3u);
    ASSERT_EQ(c1.getCandidates().size(), 1u);
    EXPECT_EQ(c1.getCandidates()[0].getInsertText(), "/log ");
    EXPECT_EQ(c1.getCandidates()[0].getLabel(), "/log");
    EXPECT_EQ(c1.getInlineHint(), "g ");

    const auto c2 = registry.complete("/log --l", 8u);
    ASSERT_EQ(c2.getCandidates().size(), 1u);
    EXPECT_EQ(c2.getCandidates()[0].getInsertText(), "--level");
    EXPECT_EQ(c2.getInlineHint(), "evel");

    const auto c3 = registry.complete("/log --level=w", 14u);
    ASSERT_EQ(c3.getCandidates().size(), 1u);
    EXPECT_EQ(c3.getCandidates()[0].getReplaceBegin(), 13u);
    EXPECT_EQ(c3.getCandidates()[0].getReplaceEnd(), 14u);
    EXPECT_EQ(c3.getCandidates()[0].getInsertText(), "warn");
    EXPECT_EQ(c3.getInlineHint(), "arn");

    const auto c4 = registry.complete("/log -l tr", 10u);
    ASSERT_EQ(c4.getCandidates().size(), 1u);
    EXPECT_EQ(c4.getCandidates()[0].getInsertText(), "trace");

    const auto c5 = registry.complete("/log --level warn --", 20u);
    EXPECT_FALSE(stdr::any_of(c5.getCandidates(), [](const cli::CompletionCandidate & c) {
        return c.getInsertText() == "--level";
    }));
    EXPECT_TRUE(stdr::any_of(c5.getCandidates(), [](const cli::CompletionCandidate & c) {
        return c.getInsertText() == "--steps";
    }));

    const auto c6 = registry.complete("/log al trailing", 7u);
    ASSERT_EQ(c6.getCandidates().size(), 1u);
    EXPECT_EQ(c6.getCandidates()[0].getInsertText(), "alpha.txt");
    EXPECT_TRUE(c6.getInlineHint().empty());
}
