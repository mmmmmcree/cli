#if !LCF_TEST_USE_MODULES
    #include "library_under_test.h"
#endif

#include <gtest/gtest.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <functional>
#include <list>
#include <memory_resource>
#include <optional>
#include <ranges>
#include <span>
#include <string>
#include <string_view>
#include <utility>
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
    { return this == &other; }
private:
    std::pmr::memory_resource * m_upstream_p = nullptr;
    std::size_t m_alloc_count = 0;
    std::size_t m_active_bytes = 0;
};

struct ColorTag
{
    std::string m_name {};
};

struct TestDestroyTracker
{
    int m_count = 0;
    int m_last = 0;
};

struct TestUniqueTraits
{
    TestDestroyTracker * m_tracker_p = nullptr;

    void destroy(int * value_p) noexcept
    {
        if (m_tracker_p != nullptr) {
            ++m_tracker_p->m_count;
            m_tracker_p->m_last = *value_p;
        }
        delete value_p;
    }
};

struct TestRefCounted
{
    int m_refs = 1;
    int * m_destroyed_out_p = nullptr;

    void retain() noexcept { ++m_refs; }
    void release() noexcept
    {
        if (--m_refs == 0) {
            if (m_destroyed_out_p != nullptr) { *m_destroyed_out_p = 1; }
            delete this;
        }
    }
};

void write_out_int(int ** out_pp, int value)
{
    *out_pp = new int {value};
}

} // namespace

template <>
struct lcf::cli::utils::value_traits<ColorTag>
{
    static constexpr std::string_view type_name() noexcept { return "COLOR"; }
    static std::expected<ColorTag, std::error_code> parse(std::string_view text)
    {
        if (text.starts_with('#') and text.size() == 7u) {
            return ColorTag {.m_name = std::string {text}};
        }
        return std::unexpected(make_error_code(errc::invalid_value));
    }
};

TEST(CliError, UsesUnifiedErrorCategory)
{
    EXPECT_STREQ(cli::error_category().name(), "lcf.cli");
    const std::error_code ec = cli::make_error_code(cli::errc::invalid_spec);
    EXPECT_EQ(&ec.category(), &cli::error_category());
    EXPECT_FALSE(ec.message().empty());
}

TEST(CliOptions, SupportsConstexprSettersGettersAndClearMemoryResource)
{
    static_assert([]() constexpr {
        cli::RegistryOptions opts {};
        opts.setName("app").setDescription("desc").setHelpFlag("-?,--help", "usage");
        return opts.getName() == "app" and opts.getDescription() == "desc"
            and opts.getHelpFlagNames() == "-?,--help" and opts.getHelpFlagDescription() == "usage";
    }());

    CountingResource custom {};
    cli::RegistryOptions opts {};
    opts.setMemoryResource(custom);
    EXPECT_EQ(&opts.getMemoryResource(), &custom);
    opts.clearMemoryResource();
    EXPECT_EQ(&opts.getMemoryResource(), std::pmr::get_default_resource());
}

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
        cli::Command root = registry.getRoot();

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

TEST(CliRegistry, PimplMovePreservesHandlesAndLeavesMovedFromNullSafe)
{
    CountingResource counter {};
    {
        cli::CommandRegistry source {cli::RegistryOptions {}.setName("svc").setMemoryResource(counter)};
        bool flag = false;
        cli::Command sub = source.addCommand("run", "Run service");
        cli::CommandOption opt = sub.addFlag("-f,--force", flag, "Force");
        ASSERT_TRUE(sub);
        ASSERT_TRUE(opt);
        EXPECT_EQ(source.getRoot().buildCommandPath(), "svc");
        EXPECT_EQ(sub.buildCommandPath(), "svc run");

        const auto before_move_res = source.parseLine("run -f");
        ASSERT_TRUE(before_move_res.has_value());
        EXPECT_EQ(before_move_res->getMatchedCommand(), sub);
        EXPECT_EQ(opt.getMatchCount(), 1u);

        // Move-construct registry: existing Command, CommandOption, and ParseResult stay valid.
        cli::CommandRegistry moved {std::move(source)};
        EXPECT_FALSE(static_cast<bool>(source));
        EXPECT_TRUE(static_cast<bool>(moved));
        EXPECT_EQ(&source.getMemoryResource(), std::pmr::get_default_resource());
        EXPECT_FALSE(static_cast<bool>(source.getRoot()));
        EXPECT_FALSE(static_cast<bool>(source.addCommand("ignored")));
        EXPECT_FALSE(static_cast<bool>(source.findCommand("run")));
        EXPECT_TRUE(source.formatHelp().empty());
        EXPECT_TRUE(source.complete("r", 1u).isEmpty());
        const auto moved_from_parse = source.parse(std::array<std::string_view, 0> {});
        ASSERT_FALSE(moved_from_parse.has_value());
        EXPECT_EQ(moved_from_parse.error().getCode(), cli::make_error_code(cli::errc::invalid_spec));
        const auto moved_from_line = source.parseLine("run");
        ASSERT_FALSE(moved_from_line.has_value());
        EXPECT_EQ(moved_from_line.error().getCode(), cli::make_error_code(cli::errc::invalid_spec));

        EXPECT_EQ(before_move_res->getMatchedCommand(), sub);
        EXPECT_EQ(sub.buildCommandPath(), "svc run");
        EXPECT_TRUE(opt.isMatched());
        EXPECT_EQ(opt.getMatchCount(), 1u);

        // Move-assign registry over another live instance: existing handles remain valid and old impl is freed.
        cli::CommandRegistry target {cli::RegistryOptions {}.setName("old").setMemoryResource(counter)};
        target = std::move(moved);
        EXPECT_FALSE(static_cast<bool>(moved));
        EXPECT_TRUE(static_cast<bool>(target));

        const auto after_assign_res = target.parseLine("run --force --force");
        ASSERT_TRUE(after_assign_res.has_value());
        EXPECT_EQ(after_assign_res->getMatchedCommand(), sub);
        EXPECT_EQ(opt.getMatchCount(), 2u);
        EXPECT_TRUE(flag);
    }
    EXPECT_EQ(counter.getActiveBytes(), 0u);
}

TEST(CliRegistry, ParsesTypedOptionsFlagsPositionalsAndNegativeNumbers)
{
    cli::CommandRegistry registry {cli::RegistryOptions {}.setName("tool")};
    cli::Command root = registry.getRoot();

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
    EXPECT_EQ(flag_v.getMatchCount(), 2u);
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
    cli::Command root = registry.getRoot();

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

TEST(CliRegistry, RejectsRestOfLineCombinedWithVariadicPositional)
{
    cli::CommandRegistry registry {cli::RegistryOptions {}.setName("bad")};
    std::vector<std::string> items;
    registry.getRoot().addPositional("items", items, "Variadic items").setRestOfLine(true);

    const auto res = registry.parseLine("a b c");
    ASSERT_FALSE(res.has_value());
    EXPECT_EQ(res.error().getCode(), cli::make_error_code(cli::errc::invalid_spec));
}

TEST(CliRegistry, HandlesSubcommandsAliasesRestOfLineAndCallbacks)
{
    cli::CommandRegistry registry {cli::RegistryOptions {}.setName("console")};
    registry.getRoot().setRequireSubcommand(true);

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
    fail_cmd.setCallback([]() -> std::expected<void, std::string> { return std::unexpected("boom"); });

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
    cli::Command root = registry.getRoot();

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
            if (std::string_view {"cmd_alias"}.starts_with(prefix)) {
                out.push_back(cli::CompletionCandidate {.m_insert_text = "cmd_alias", .m_kind = cli::CompletionKind::eCommand});
            }
            for (const std::string_view name : std::array<std::string_view, 2> {"alpha.txt", "beta.txt"}) {
                if (name.starts_with(prefix)) {
                    out.push_back(cli::CompletionCandidate {.m_insert_text = std::string {name}, .m_description = "File"});
                }
            }
        });
    registry.addCommand("/clear", "Clear screen");

    const auto c1 = registry.complete("/lo", 3u);
    ASSERT_EQ(c1.getCandidates().size(), 1u);
    EXPECT_FALSE(c1.isEmpty());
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
    EXPECT_EQ(c6.getCandidates()[0].getKind(), cli::CompletionKind::ePositional);
    EXPECT_TRUE(c6.getInlineHint().empty());

    // Explicit CompletionKind::eCommand is preserved while default eUnspecified becomes slot kind.
    const auto c7 = registry.complete("/log cmd", 8u);
    ASSERT_EQ(c7.getCandidates().size(), 1u);
    EXPECT_EQ(c7.getCandidates()[0].getKind(), cli::CompletionKind::eCommand);

    const auto empty_comp = registry.complete("/zzz", 4u);
    EXPECT_TRUE(empty_comp.isEmpty());
}

TEST(CliUtilsHandle, CoversUniqueSharedBorrowedAdoptOutOpsAndHash)
{
    TestDestroyTracker tracker {};
    {
        auto uh = cli::utils::UniqueHandle<int *, TestUniqueTraits>::adopt(new int {42}, TestUniqueTraits {.m_tracker_p = &tracker});
        ASSERT_TRUE(uh);
        cli::utils::BorrowedHandle<int *> bh = uh.borrow();
        EXPECT_TRUE(bh);
        EXPECT_EQ(*bh, 42);
        EXPECT_EQ(bh, uh);
        EXPECT_EQ(std::hash<cli::utils::BorrowedHandle<int *>> {}(bh), std::hash<int *> {}(uh.get()));
        EXPECT_TRUE((cli::utils::handle_wrapper_c<decltype(uh)>));
        EXPECT_TRUE((cli::utils::owning_handle_wrapper_c<decltype(uh)>));
        EXPECT_TRUE((cli::utils::handle_wrapper_c<decltype(bh)>));
        EXPECT_FALSE((cli::utils::owning_handle_wrapper_c<decltype(bh)>));

        write_out_int(cli::utils::adopt_out(uh), 99);
        EXPECT_EQ(tracker.m_count, 1);
        EXPECT_EQ(tracker.m_last, 42);
        EXPECT_EQ(*uh, 99);
    }
    EXPECT_EQ(tracker.m_count, 2);
    EXPECT_EQ(tracker.m_last, 99);

    int destroyed = 0;
    {
        auto sh1 = cli::utils::SharedHandle<TestRefCounted *>::adopt(new TestRefCounted {.m_destroyed_out_p = &destroyed});
        EXPECT_EQ(sh1->m_refs, 1);
        {
            auto sh2 = sh1;
            EXPECT_EQ(sh1->m_refs, 2);
            EXPECT_EQ(sh1, sh2);
            EXPECT_EQ(destroyed, 0);
        }
        EXPECT_EQ(sh1->m_refs, 1);
        EXPECT_EQ(destroyed, 0);
    }
    EXPECT_EQ(destroyed, 1);

    EXPECT_EQ(sizeof(cli::CommandRegistry), sizeof(void *));
    EXPECT_TRUE(cli::utils::is_optional_v<std::optional<int>>);
    EXPECT_TRUE(cli::utils::is_vector_v<std::vector<int>>);
    EXPECT_TRUE((std::same_as<cli::utils::unwrapped_value_t<std::optional<int>>, int>));
}

TEST(CliChoices, AcceptsStringViewsStringsSpanAndNonContiguousRanges)
{
    cli::CommandRegistry registry {cli::RegistryOptions {}.setName("choices")};
    std::string mode;
    cli::CommandOption opt = registry.getRoot().addOption("-m,--mode", mode, "Mode");

    const std::vector<std::string> str_choices {"alpha", "beta"};
    opt.setChoices(str_choices);
    EXPECT_TRUE(registry.parseLine("-m alpha").has_value());
    EXPECT_EQ(mode, "alpha");
    EXPECT_FALSE(registry.parseLine("-m gamma").has_value());

    const std::vector<std::string_view> sv_choices {"fast", "slow"};
    opt.setChoices(sv_choices);
    EXPECT_TRUE(registry.parseLine("-m fast").has_value());
    EXPECT_EQ(mode, "fast");
    EXPECT_FALSE(registry.parseLine("-m alpha").has_value());

    const std::array<cli::ChoiceSpec, 2> spec_arr {{{"on", "Enabled"}, {"off", "Disabled"}}};
    opt.setChoices(std::span<const cli::ChoiceSpec> {spec_arr});
    EXPECT_TRUE(registry.parseLine("-m on").has_value());
    EXPECT_EQ(mode, "on");

    const std::list<cli::ChoiceSpec> non_contig_specs {{"low", "Low"}, {"high", "High"}};
    opt.setChoices(non_contig_specs);
    EXPECT_TRUE(registry.parseLine("-m high").has_value());
    EXPECT_EQ(mode, "high");

    const std::list<std::string> non_contig_strings {"one", "two"};
    opt.setChoices(non_contig_strings);
    EXPECT_TRUE(registry.parseLine("-m two").has_value());
    EXPECT_EQ(mode, "two");
    EXPECT_FALSE(registry.parseLine("-m high").has_value());

    // Unsized input/filter view ensures setChoices handles non-sized ranges cleanly.
    auto filtered = spec_arr | std::views::filter([](const cli::ChoiceSpec & s) noexcept { return s.getValue() == "off"; });
    opt.setChoices(filtered);
    EXPECT_TRUE(registry.parseLine("-m off").has_value());
    EXPECT_FALSE(registry.parseLine("-m on").has_value());
}

TEST(CliHandles, NullHandlesAndHierarchyAndHelpFlagControls)
{
    cli::Command null_cmd {};
    cli::CommandOption null_opt {};
    EXPECT_FALSE(static_cast<bool>(null_cmd));
    EXPECT_FALSE(static_cast<bool>(null_opt));
    bool unused_flag = false;
    null_cmd.setDescription("x").addAlias("a").setRequireSubcommand(true).setHelpFlag("-?", "h").disableHelpFlag().clearCallback();
    EXPECT_FALSE(static_cast<bool>(null_cmd.addCommand("sub")));
    EXPECT_FALSE(static_cast<bool>(null_cmd.addFlag("-f", unused_flag)));
    EXPECT_FALSE(static_cast<bool>(null_cmd.getParent()));
    EXPECT_FALSE(static_cast<bool>(null_cmd.findCommand("sub")));
    EXPECT_FALSE(static_cast<bool>(null_cmd.findOption("-f")));
    EXPECT_TRUE(null_cmd.getName().empty());
    EXPECT_TRUE(null_cmd.getDescription().empty());
    EXPECT_TRUE(null_cmd.buildCommandPath().empty());
    EXPECT_FALSE(null_cmd.isSubcommandRequired());
    EXPECT_FALSE(null_cmd.isMatched());
    EXPECT_TRUE(null_cmd.formatHelp().empty());
    EXPECT_TRUE(null_cmd.complete("a", 1u).isEmpty());

    null_opt.setDescription("x").setValueName("V").setRequired(true).setDefaultText("d").setRestOfLine(true);
    null_opt.setChoices({{"a", "A"}});
    EXPECT_TRUE(null_opt.getShortName().empty());
    EXPECT_TRUE(null_opt.getLongName().empty());
    EXPECT_TRUE(null_opt.getPrimaryName().empty());
    EXPECT_TRUE(null_opt.getDescription().empty());
    EXPECT_TRUE(null_opt.getValueName().empty());
    EXPECT_TRUE(null_opt.getDefaultText().empty());
    EXPECT_FALSE(null_opt.isRequired());
    EXPECT_FALSE(null_opt.isRestOfLine());
    EXPECT_FALSE(null_opt.isMultiValue());
    EXPECT_FALSE(null_opt.isMatched());
    EXPECT_EQ(null_opt.getMatchCount(), 0u);

    cli::CommandRegistry registry {cli::RegistryOptions {}.setName("app")};
    cli::Command root = registry.getRoot();
    EXPECT_FALSE(static_cast<bool>(root.getParent()));

    int calls = 0;
    cli::Command sub = root.addCommand("build", "Build target");
    bool dry = false;
    cli::CommandOption dry_opt = sub.addFlag("-d,--dry", dry, "Dry run");
    sub.setCallback([&] { ++calls; });

    EXPECT_EQ(sub.getParent(), root);
    EXPECT_EQ(root.findCommand("build"), sub);
    EXPECT_EQ(sub.findOption("--dry"), dry_opt);
    EXPECT_EQ(sub.findOption("-d"), dry_opt);
    EXPECT_FALSE(static_cast<bool>(sub.findOption("--missing")));

    sub.setHelpFlag("-?,--usage", "Custom help");
    const auto custom_help = registry.parseLine("build -?");
    ASSERT_TRUE(custom_help.has_value());
    EXPECT_TRUE(custom_help->isHelpRequested());
    EXPECT_NE(custom_help->getHelpText().find("--usage"), std::string_view::npos);
    EXPECT_EQ(calls, 0);

    sub.disableHelpFlag();
    const auto no_help = registry.parseLine("build --usage");
    ASSERT_FALSE(no_help.has_value());
    EXPECT_EQ(no_help.error().getCode(), cli::make_error_code(cli::errc::unknown_option));

    sub.clearCallback();
    EXPECT_TRUE(registry.parseLine("build -d").has_value());
    EXPECT_TRUE(dry);
    EXPECT_EQ(calls, 0);
}

TEST(CliRegistry, ValidatesRegistrationAndTreeSpecificationErrors)
{
    {
        cli::CommandRegistry r {};
        r.getRoot().addAlias("root_alias");
        const auto res = r.parseLine("");
        ASSERT_FALSE(res.has_value());
        EXPECT_EQ(res.error().getCode(), cli::make_error_code(cli::errc::invalid_spec));
    }
    {
        cli::CommandRegistry r {};
        bool f = false;
        r.getRoot().addFlag("badname", f);
        const auto res = r.parseLine("");
        ASSERT_FALSE(res.has_value());
        EXPECT_EQ(res.error().getCode(), cli::make_error_code(cli::errc::invalid_spec));
    }
    {
        cli::CommandRegistry r {};
        bool f1 = false;
        bool f2 = false;
        r.getRoot().addFlag("-x,--extra", f1);
        r.getRoot().addFlag("--extra", f2);
        const auto res = r.parseLine("");
        ASSERT_FALSE(res.has_value());
        EXPECT_EQ(res.error().getCode(), cli::make_error_code(cli::errc::duplicate_name));
    }
    {
        cli::CommandRegistry r {};
        std::string a;
        std::string b;
        r.getRoot().addPositional("same", a);
        r.getRoot().addPositional("same", b);
        const auto res = r.parseLine("");
        ASSERT_FALSE(res.has_value());
        EXPECT_EQ(res.error().getCode(), cli::make_error_code(cli::errc::duplicate_name));
    }
    {
        cli::CommandRegistry r {};
        r.addCommand("bad name");
        const auto res = r.parseLine("");
        ASSERT_FALSE(res.has_value());
        EXPECT_EQ(res.error().getCode(), cli::make_error_code(cli::errc::invalid_spec));
    }
    {
        cli::CommandRegistry r {};
        r.addCommand("dup").addAlias("alias1");
        r.addCommand("other").addAlias("alias1");
        const auto res = r.parseLine("");
        ASSERT_FALSE(res.has_value());
        EXPECT_EQ(res.error().getCode(), cli::make_error_code(cli::errc::duplicate_name));
    }
    {
        cli::CommandRegistry r {};
        std::string opt_val;
        r.getRoot().addOption("--opt", opt_val).setRestOfLine(true);
        const auto res = r.parseLine("");
        ASSERT_FALSE(res.has_value());
        EXPECT_EQ(res.error().getCode(), cli::make_error_code(cli::errc::invalid_spec));
    }
    {
        cli::CommandRegistry r {};
        std::string first;
        std::string second;
        r.getRoot().addPositional("first", first).setRestOfLine(true);
        r.getRoot().addPositional("second", second);
        const auto res = r.parseLine("");
        ASSERT_FALSE(res.has_value());
        EXPECT_EQ(res.error().getCode(), cli::make_error_code(cli::errc::invalid_spec));
    }
    {
        cli::CommandRegistry r {};
        std::vector<std::string> first;
        std::string second;
        r.getRoot().addPositional("first", first);
        r.getRoot().addPositional("second", second);
        const auto res = r.parseLine("");
        ASSERT_FALSE(res.has_value());
        EXPECT_EQ(res.error().getCode(), cli::make_error_code(cli::errc::invalid_spec));
    }
}

TEST(CliRegistry, ParseArgvHandlesEmptyNullAndEmbeddedNull)
{
    cli::CommandRegistry registry {cli::RegistryOptions {}.setName("prog")};
    std::vector<std::string> items;
    registry.getRoot().addPositional("items", items);

    EXPECT_TRUE(cli::utils::parse_argv(registry, 0, nullptr).has_value());
    EXPECT_TRUE(items.empty());
    EXPECT_TRUE(cli::utils::parse_argv(registry, 1, nullptr).has_value());
    EXPECT_TRUE(items.empty());
    EXPECT_TRUE(cli::utils::parse_argv(registry, 3, nullptr).has_value());

    const std::array<const char *, 4> argv {{"prog", "first", nullptr, "last"}};
    const auto res = cli::utils::parse_argv(registry, static_cast<int>(argv.size()), argv.data());
    ASSERT_TRUE(res.has_value());
    EXPECT_EQ(items, (std::vector<std::string> {"first", "", "last"}));
}

TEST(CliTokenizer, EscapedAndQuotedDashTokensAreTreatedAsValuesInParserAndCompleter)
{
    cli::CommandRegistry registry {cli::RegistryOptions {}.setName("dash")};
    bool v_flag = false;
    std::vector<std::string> items;
    std::string chosen;
    cli::Command root = registry.getRoot();
    root.addFlag("-v", v_flag, "Verbose");
    root.addOption("--opt", chosen, "Option");
    root.addPositional("items", items, "Items");

    const auto parsed = registry.parseLine(R"(\-- \-v "--")");
    ASSERT_TRUE(parsed.has_value()) << parsed.error().getMessage();
    EXPECT_FALSE(v_flag);
    EXPECT_EQ(items, (std::vector<std::string> {"--", "-v", "--"}));

    // In completer, escaped \-v and quoted "--" must not be treated as flag or end-of-options.
    const auto c_escaped = registry.complete(R"(\-v --)", 6u);
    EXPECT_TRUE(stdr::any_of(c_escaped.getCandidates(), [](const cli::CompletionCandidate & c) {
        return c.getInsertText() == "--opt";
    }));
    const auto c_quoted_sep = registry.complete(R"("--" --)", 7u);
    EXPECT_TRUE(stdr::any_of(c_quoted_sep.getCandidates(), [](const cli::CompletionCandidate & c) {
        return c.getInsertText() == "--opt";
    }));
    const auto c_escaped_sep = registry.complete(R"(\-- --)", 6u);
    EXPECT_TRUE(stdr::any_of(c_escaped_sep.getCandidates(), [](const cli::CompletionCandidate & c) {
        return c.getInsertText() == "--opt";
    }));
}
