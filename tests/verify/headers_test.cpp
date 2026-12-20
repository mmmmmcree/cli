#if !LCF_TEST_USE_MODULES
    #include "library_under_test.h"
#endif

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <functional>
#include <limits>
#include <list>
#include <memory_resource>
#include <optional>
#include <ranges>
#include <span>
#include <string>
#include <string_view>
#include <thread>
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
    explicit CountingResource(std::pmr::memory_resource * upstream = std::pmr::get_default_resource()) noexcept : m_upstream_p(upstream) {}
    std::size_t getAllocCount() const noexcept { return m_alloc_count; }
    std::size_t getActiveBytes() const noexcept { return m_active_bytes; }
private:
    void * do_allocate(std::size_t bytes, std::size_t alignment) override
    { void * ptr = m_upstream_p->allocate(bytes, alignment); ++m_alloc_count; m_active_bytes += bytes; return ptr; }
    void do_deallocate(void * ptr, std::size_t bytes, std::size_t alignment) override
    { m_active_bytes -= bytes; m_upstream_p->deallocate(ptr, bytes, alignment); }
    bool do_is_equal(const std::pmr::memory_resource & other) const noexcept override { return this == &other; }
private:
    std::pmr::memory_resource * m_upstream_p = nullptr;
    std::size_t m_alloc_count = 0;
    std::size_t m_active_bytes = 0;
};

struct ColorTag { std::string m_name {}; };
struct MoveOnlyToken
{
    std::string m_text {};
    MoveOnlyToken() = default;
    explicit MoveOnlyToken(std::string text) : m_text(std::move(text)) {}
    MoveOnlyToken(const MoveOnlyToken &) = delete;
    MoveOnlyToken & operator=(const MoveOnlyToken &) = delete;
    MoveOnlyToken(MoveOnlyToken &&) noexcept = default;
    MoveOnlyToken & operator=(MoveOnlyToken &&) noexcept = default;
};

int g_free_callback_hits = 0;
void free_void_callback() noexcept { ++g_free_callback_hits; }
struct TestDestroyTracker { int m_count = 0; int m_last = 0; };
struct TestUniqueTraits
{
    TestDestroyTracker * m_tracker_p = nullptr;
    void destroy(int * p) noexcept { if (m_tracker_p != nullptr) { ++m_tracker_p->m_count; m_tracker_p->m_last = *p; } delete p; }
};
struct TestRefCounted
{
    int m_refs = 1;
    int * m_destroyed_out_p = nullptr;
    void retain() noexcept { ++m_refs; }
    void release() noexcept { if (--m_refs == 0) { if (m_destroyed_out_p != nullptr) { *m_destroyed_out_p = 1; } delete this; } }
};
void write_out_int(int ** out_pp, int value) { *out_pp = new int {value}; }

template <typename ExpectedT>
void expect_error(const ExpectedT & res, cli::errc code, std::string_view msg = {}, std::optional<std::size_t> offset = std::nullopt)
{
    ASSERT_FALSE(res.has_value());
    EXPECT_EQ(res.error().getCode(), cli::make_error_code(code));
    if (not msg.empty()) { EXPECT_NE(res.error().getMessage().find(msg), std::string_view::npos); }
    if (offset.has_value()) { EXPECT_EQ(res.error().getTokenOffset(), *offset); }
}

template <typename ConfigureFn>
void expect_spec_error(cli::errc code, ConfigureFn && configure)
{
    cli::CommandRegistry r {};
    configure(r);
    expect_error(std::as_const(r).validate(), code);
    expect_error(r.validate(), code);
    expect_error(r.parseLine(""), code);
}

bool has_candidate(const cli::CompletionResult & res, std::string_view insert_text) noexcept
{
    return stdr::any_of(res.getCandidates(), [insert_text](const cli::CompletionCandidate & c) noexcept {
        return c.getInsertText() == insert_text;
    });
}

} // namespace

template <>
struct lcf::cli::utils::value_traits<ColorTag>
{
    static constexpr std::string_view type_name() noexcept { return "COLOR"; }
    static std::expected<ColorTag, std::error_code> parse(std::string_view text)
    {
        if (text.starts_with('#') and text.size() == 7u) { return ColorTag {.m_name = std::string {text}}; }
        return std::unexpected(make_error_code(errc::invalid_value));
    }
};

template <>
struct lcf::cli::utils::value_traits<MoveOnlyToken>
{
    static constexpr std::string_view type_name() noexcept { return "TOKEN"; }
    static std::expected<MoveOnlyToken, std::error_code> parse(std::string_view text) { return MoveOnlyToken {std::string {text}}; }
};

TEST(CliCore, ErrorCategoryAndRegistryOptions)
{
    EXPECT_STREQ(cli::error_category().name(), "lcf.cli");
    const std::error_code ec = cli::make_error_code(cli::errc::invalid_spec);
    EXPECT_EQ(&ec.category(), &cli::error_category()); EXPECT_FALSE(ec.message().empty());

    static_assert([]() constexpr {
        cli::RegistryOptions o {};
        o.setName("app").setDescription("desc").setHelpFlag("-?,--help", "usage");
        const bool ok = o.getName() == "app" and o.getDescription() == "desc"
            and o.getHelpFlagNames() == "-?,--help" and o.getHelpFlagDescription() == "usage";
        o.disableHelpFlag();
        return ok and o.getHelpFlagNames().empty() and o.getHelpFlagDescription().empty();
    }());

    CountingResource custom {};
    cli::RegistryOptions opts {};
    opts.setMemoryResource(custom); EXPECT_EQ(&opts.getMemoryResource(), &custom);
    opts.clearMemoryResource(); EXPECT_EQ(&opts.getMemoryResource(), std::pmr::get_default_resource());
}

TEST(CliUtils, HandlesAdoptOutHashAndValueTraits)
{
    TestDestroyTracker tracker {};
    {
        auto uh = cli::utils::UniqueHandle<int *, TestUniqueTraits>::adopt(new int {42}, TestUniqueTraits {.m_tracker_p = &tracker});
        ASSERT_TRUE(uh);
        cli::utils::BorrowedHandle<int *> bh = uh.borrow();
        EXPECT_TRUE(bh); EXPECT_EQ(*bh, 42); EXPECT_EQ(bh, uh);
        EXPECT_EQ(std::hash<cli::utils::BorrowedHandle<int *>> {}(bh), std::hash<int *> {}(uh.get()));
        static_assert(cli::utils::handle_wrapper_c<decltype(uh)> and cli::utils::owning_handle_wrapper_c<decltype(uh)>);
        static_assert(cli::utils::handle_wrapper_c<decltype(bh)> and not cli::utils::owning_handle_wrapper_c<decltype(bh)>);
        write_out_int(cli::utils::adopt_out(uh), 99);
        EXPECT_EQ(tracker.m_count, 1); EXPECT_EQ(tracker.m_last, 42); EXPECT_EQ(*uh, 99);
    }
    EXPECT_EQ(tracker.m_count, 2); EXPECT_EQ(tracker.m_last, 99);

    int destroyed = 0;
    {
        auto sh1 = cli::utils::SharedHandle<TestRefCounted *>::adopt(new TestRefCounted {.m_destroyed_out_p = &destroyed});
        EXPECT_EQ(sh1->m_refs, 1);
        { auto sh2 = sh1; EXPECT_EQ(sh1->m_refs, 2); EXPECT_EQ(sh1, sh2); EXPECT_EQ(destroyed, 0); }
        EXPECT_EQ(sh1->m_refs, 1); EXPECT_EQ(destroyed, 0);
    }
    EXPECT_EQ(destroyed, 1);
    static_assert(sizeof(cli::CommandRegistry) == sizeof(void *));
    static_assert(cli::utils::is_optional_v<std::optional<int>> and cli::utils::is_vector_v<std::vector<int>>);
    static_assert(std::same_as<cli::utils::unwrapped_value_t<std::optional<int>>, int>);
}

TEST(CliTokenizer, SplitsQuotesEscapesErrorsAndDashLiterals)
{
    const auto tokens = cli::split_command_line(R"(  /log "hello \"world\"" 'a b' foo\ bar ""  )");
    ASSERT_TRUE(tokens.has_value()); ASSERT_EQ(tokens->size(), 5u);
    const auto & t = *tokens;
    EXPECT_EQ(t[0].getText(), "/log"); EXPECT_EQ(t[0].getBegin(), 2u); EXPECT_EQ(t[0].getEnd(), 6u); EXPECT_FALSE(t[0].isQuoted());
    EXPECT_EQ(t[1].getText(), "hello \"world\""); EXPECT_TRUE(t[1].isQuoted());
    EXPECT_EQ(t[2].getText(), "a b"); EXPECT_TRUE(t[2].isQuoted());
    EXPECT_EQ(t[3].getText(), "foo bar");
    EXPECT_EQ(t[4].getText(), ""); EXPECT_TRUE(t[4].isQuoted());

    expect_error(cli::split_command_line("/echo 'oops"), cli::errc::unterminated_quote, {}, 6u);
    expect_error(cli::split_command_line("/echo \"oops"), cli::errc::unterminated_quote);
    expect_error(cli::split_command_line("/echo tail\\"), cli::errc::trailing_escape, {}, 10u);

    cli::CommandRegistry registry {cli::RegistryOptions {}.setName("dash")};
    bool v_flag = false;
    std::vector<std::string> items;
    std::string chosen;
    cli::Command root = registry.getRoot();
    root.addFlag("-v", v_flag, "Verbose"); root.addOption("--opt", chosen, "Option"); root.addPositional("items", items, "Items");

    const auto parsed = registry.parseLine(R"(\-- \-v "--")");
    ASSERT_TRUE(parsed.has_value()) << parsed.error().getMessage();
    EXPECT_FALSE(v_flag); EXPECT_EQ(items, (std::vector<std::string> {"--", "-v", "--"}));
    // Escaped \-v and quoted/escaped "--" must not act as flags or end-of-options in completion.
    EXPECT_TRUE(has_candidate(registry.complete(R"(\-v --)", 6u), "--opt"));
    EXPECT_TRUE(has_candidate(registry.complete(R"("--" --)", 7u), "--opt"));
    EXPECT_TRUE(has_candidate(registry.complete(R"(\-- --)", 6u), "--opt"));
}

TEST(CliMemory, InjectedPmrZeroLeaksAndZeroSteadyStateAllocs)
{
    CountingResource counter {};
    {
        cli::CommandRegistry registry {cli::RegistryOptions {}.setName("tool").setMemoryResource(counter)};
        int port = 8080;
        bool verbose = false;
        registry.getRoot().addOption("-p,--port", port, "Listen port");
        registry.getRoot().addFlag("-v,--verbose", verbose, "Verbose output");
        ASSERT_TRUE(registry.parseLine("-v -p 9000").has_value());
        EXPECT_EQ(port, 9000); EXPECT_TRUE(verbose);
        const std::size_t before_mut = counter.getAllocCount();
        ASSERT_TRUE(registry.parseLine("--port=443").has_value());
        EXPECT_EQ(port, 443); EXPECT_FALSE(verbose); EXPECT_EQ(counter.getAllocCount(), before_mut);

        cli::CommandRegistry counted {cli::RegistryOptions {}.setName("c").setMemoryResource(counter)};
        counted.getRoot().addOption<int>("-n,--num", "Number", 7);
        counted.getRoot().addOption<std::string>("-p,--payload", "Payload");
        ASSERT_TRUE(counted.validate().has_value());
        const cli::CommandRegistry & cc = counted;
        const std::size_t before_const = counter.getAllocCount();
        const auto r1 = cc.parseLine("-n 42");
        ASSERT_TRUE(r1.has_value()); EXPECT_EQ(r1->getValue<int>("--num"), std::optional<int> {42});
        EXPECT_EQ(counter.getAllocCount(), before_const);
        const auto r2 = cc.parseLine("-n 99 --payload " + std::string(5000u, 'z'));
        ASSERT_TRUE(r2.has_value()); EXPECT_EQ(r2->getValue<int>("--num"), std::optional<int> {99});
        EXPECT_EQ(counter.getAllocCount(), before_const);
    }
    EXPECT_EQ(counter.getActiveBytes(), 0u);
}

TEST(CliRegistry, PimplMovePreservesHandlesAndMovedFromSafety)
{
    CountingResource counter {};
    {
        cli::CommandRegistry source {cli::RegistryOptions {}.setName("svc").setMemoryResource(counter)};
        bool flag = false;
        cli::Command sub = source.addCommand("run", "Run service");
        cli::CommandOption opt = sub.addFlag("-f,--force", flag, "Force");
        ASSERT_TRUE(sub); ASSERT_TRUE(opt);
        EXPECT_EQ(source.getRoot().buildCommandPath(), "svc"); EXPECT_EQ(sub.buildCommandPath(), "svc run");
        const auto before_move = source.parseLine("run -f");
        ASSERT_TRUE(before_move.has_value()); EXPECT_EQ(before_move->getMatchedCommand(), sub); EXPECT_EQ(opt.getMatchCount(), 1u);

        cli::CommandRegistry moved {std::move(source)};
        const cli::CommandRegistry & csrc = source;
        EXPECT_FALSE(source); EXPECT_TRUE(moved);
        EXPECT_EQ(&source.getMemoryResource(), std::pmr::get_default_resource());
        EXPECT_FALSE(source.getRoot()); EXPECT_FALSE(source.addCommand("ignored")); EXPECT_FALSE(source.findCommand("run"));
        EXPECT_FALSE(csrc.getRoot()); EXPECT_FALSE(csrc.findCommand("run"));
        EXPECT_TRUE(source.formatHelp().empty()); EXPECT_TRUE(source.complete("r", 1u).isEmpty());
        expect_error(source.validate(), cli::errc::invalid_spec); expect_error(csrc.validate(), cli::errc::invalid_spec);
        expect_error(source.parse(std::array<std::string_view, 0> {}), cli::errc::invalid_spec);
        expect_error(source.parseLine("run"), cli::errc::invalid_spec);
        EXPECT_EQ(before_move->getMatchedCommand(), sub); EXPECT_EQ(sub.buildCommandPath(), "svc run");
        EXPECT_TRUE(opt.isMatched()); EXPECT_EQ(opt.getMatchCount(), 1u);

        cli::CommandRegistry target {cli::RegistryOptions {}.setName("old").setMemoryResource(counter)};
        target = std::move(moved);
        EXPECT_FALSE(moved); EXPECT_TRUE(target); EXPECT_TRUE(target.validate().has_value());
        const auto after = target.parseLine("run --force --force");
        ASSERT_TRUE(after.has_value());
        EXPECT_EQ(after->getMatchedCommand(), sub); EXPECT_EQ(opt.getMatchCount(), 2u); EXPECT_TRUE(flag);
    }
    EXPECT_EQ(counter.getActiveBytes(), 0u);
}

TEST(CliHandles, NullSafetyAndHierarchyNavigation)
{
    auto check_null_cmd = [](auto cmd) {
        EXPECT_FALSE(cmd); EXPECT_FALSE(cmd.getParent()); EXPECT_FALSE(cmd.findCommand("sub"));
        EXPECT_FALSE(cmd.findOption("-f")); EXPECT_FALSE(cmd.findPositional("p"));
        EXPECT_TRUE(cmd.getName().empty()); EXPECT_TRUE(cmd.getDescription().empty()); EXPECT_TRUE(cmd.buildCommandPath().empty());
        EXPECT_FALSE(cmd.isSubcommandRequired()); EXPECT_TRUE(cmd.formatHelp().empty()); EXPECT_TRUE(cmd.complete("a", 1u).isEmpty());
    };
    auto check_null_opt = [](auto opt) {
        EXPECT_FALSE(opt); EXPECT_EQ(opt.getKind(), cli::CommandOptionKind::eValue);
        EXPECT_TRUE(opt.getShortName().empty()); EXPECT_TRUE(opt.getLongName().empty()); EXPECT_TRUE(opt.getPrimaryName().empty());
        EXPECT_TRUE(opt.getDescription().empty()); EXPECT_TRUE(opt.getValueName().empty()); EXPECT_TRUE(opt.getDefaultText().empty());
        EXPECT_FALSE(opt.isRequired()); EXPECT_FALSE(opt.isRestOfLine()); EXPECT_FALSE(opt.isMultiValue());
    };

    cli::Command null_cmd {};
    cli::CommandOption null_opt {};
    check_null_cmd(null_cmd); check_null_cmd(cli::CommandView {});
    check_null_opt(null_opt); check_null_opt(cli::OptionView {});
    bool unused_flag = false;
    null_cmd.setDescription("x").addAlias("a").setRequireSubcommand(true).setHelpFlag("-?", "h").disableHelpFlag().clearCallback();
    EXPECT_FALSE(null_cmd.addCommand("sub")); EXPECT_FALSE(null_cmd.addFlag("-f", unused_flag)); EXPECT_FALSE(null_cmd.isMatched());
    null_opt.setDescription("x").setValueName("V").setRequired(true).setDefaultText("d").setRestOfLine(true)
        .setChoices({{"a", "A"}}).setValidator({}).setCompleter({});
    EXPECT_FALSE(null_opt.isMatched()); EXPECT_EQ(null_opt.getMatchCount(), 0u);

    cli::CommandRegistry registry {cli::RegistryOptions {}.setName("app")};
    cli::Command root = registry.getRoot();
    EXPECT_FALSE(root.getParent());
    int calls = 0;
    bool dry = false;
    cli::Command sub = root.addCommand("build", "Build target");
    cli::CommandOption dry_opt = sub.addFlag("-d,--dry", dry, "Dry run");
    cli::CommandOption jobs_opt = sub.addOption<int>("-j,--jobs", "Jobs");
    cli::CommandOption target_pos = sub.addPositional<std::string>("target", "Target");
    sub.setCallback([&] { ++calls; });

    EXPECT_EQ(sub.getParent(), root); EXPECT_EQ(root.findCommand("build"), sub);
    EXPECT_EQ(sub.findOption("--dry"), dry_opt); EXPECT_EQ(sub.findOption("-d"), dry_opt); EXPECT_FALSE(sub.findOption("--missing"));
    EXPECT_EQ(dry_opt.getKind(), cli::CommandOptionKind::eFlag);
    EXPECT_EQ(cli::OptionView {dry_opt}.getKind(), cli::CommandOptionKind::eFlag);
    EXPECT_EQ(jobs_opt.getKind(), cli::CommandOptionKind::eValue);
    EXPECT_EQ(target_pos.getKind(), cli::CommandOptionKind::ePositional);

    sub.setHelpFlag("-?,--usage", "Custom help");
    const auto help = registry.parseLine("build -?");
    ASSERT_TRUE(help.has_value()); EXPECT_TRUE(help->isHelpRequested());
    EXPECT_NE(help->getHelpText().find("--usage"), std::string_view::npos); EXPECT_EQ(calls, 0);
    sub.disableHelpFlag(); expect_error(registry.parseLine("build --usage"), cli::errc::unknown_option);
    sub.clearCallback(); EXPECT_TRUE(registry.parseLine("build -d").has_value()); EXPECT_TRUE(dry); EXPECT_EQ(calls, 0);
}

TEST(CliRegistry, ParsesBoundTypesNegativeNumbersAndReplReset)
{
    cli::CommandRegistry registry {cli::RegistryOptions {}.setName("tool")};
    cli::Command root = registry.getRoot();
    bool flag_a = false, flag_b = false, enabled = false;
    int delta = 0;
    double ratio = 0.0;
    std::optional<std::uint16_t> port;
    std::vector<int> ids;
    std::filesystem::path output_path;
    ColorTag accent {};

    cli::CommandOption flag_v = root.addFlag("-v,--verbose", "Verbosity counter");
    root.addFlag("-a", flag_a, "Flag A"); root.addFlag("-b", flag_b, "Flag B");
    root.addOption("--enabled", enabled, "Boolean option"); root.addOption("-r,--ratio", ratio, "Ratio");
    root.addOption("-p,--port", port, "Optional port"); root.addOption("-i,--id", ids, "Repeatable id");
    root.addOption("-o,--out", output_path, "Output path"); root.addOption("--color", accent, "Custom hex color");
    root.addPositional("delta", delta, "Signed offset").setRequired(true);

    const std::array<std::string_view, 13> args {{
        "-abvv", "--enabled=yes", "-r2.5", "-p", "8443", "-i", "10", "--id=20", "-o", "logs/out.txt", "--color", "#ff00aa", "-42"
    }};
    const auto res = registry.parse(args);
    ASSERT_TRUE(res.has_value()) << res.error().getMessage();
    EXPECT_FALSE(res->isHelpRequested()); EXPECT_TRUE(flag_a); EXPECT_TRUE(flag_b);
    EXPECT_EQ(flag_v.getMatchCount(), 2u); EXPECT_TRUE(enabled); EXPECT_DOUBLE_EQ(ratio, 2.5);
    ASSERT_TRUE(port.has_value()); EXPECT_EQ(*port, 8443u); EXPECT_EQ(ids, (std::vector<int> {10, 20}));
    EXPECT_EQ(output_path, std::filesystem::path {"logs/out.txt"}); EXPECT_EQ(accent.m_name, "#ff00aa"); EXPECT_EQ(delta, -42);
    expect_error(registry.parseLine("--port 70000 1"), cli::errc::invalid_value);

    cli::CommandRegistry repl {cli::RegistryOptions {}.setName("repl")};
    std::string level = "info";
    int steps = 20;
    bool loud = false;
    std::vector<std::string> tags {"default"};
    repl.getRoot().addOption("-l,--level", level); repl.getRoot().addOption("-s,--steps", steps);
    repl.getRoot().addFlag("--loud", loud); repl.getRoot().addOption("-t,--tag", tags);
    ASSERT_TRUE(repl.parseLine("-l error -s 5 --loud -t a -t b").has_value());
    EXPECT_EQ(level, "error"); EXPECT_EQ(steps, 5); EXPECT_TRUE(loud); EXPECT_EQ(tags, (std::vector<std::string> {"a", "b"}));
    ASSERT_TRUE(repl.parseLine("").has_value());
    EXPECT_EQ(level, "info"); EXPECT_EQ(steps, 20); EXPECT_FALSE(loud); EXPECT_EQ(tags, (std::vector<std::string> {"default"}));
}

TEST(CliRegistry, SubcommandsAliasesRestOfLineCallbacksAndHelpFlags)
{
    cli::CommandRegistry registry {cli::RegistryOptions {}.setName("mytool").setDescription("Demo tool")};
    registry.getRoot().setRequireSubcommand(true);
    std::string level, msg;
    int hits = 0, jobs = 4;
    cli::Command log_cmd = registry.addCommand("/log", "Emit a log line");
    log_cmd.addOption("-j,--jobs", jobs, "Worker count").setValidator([](std::string_view v) -> std::expected<void, std::string> {
        if (v == "0") { return std::unexpected("jobs must be nonzero"); }
        return {};
    });
    log_cmd.addPositional("level", level).setRequired(true).setChoices({{"info", "Info"}, {"warn", "Warn"}, {"error", "Error"}});
    log_cmd.addPositional("message", msg).setRequired(true).setRestOfLine(true);
    log_cmd.setCallback([&] { ++hits; });
    bool quit_hit = false;
    registry.addCommand("/quit", "Quit").addAlias("/exit").setCallback([&] { quit_hit = true; });
    registry.addCommand("/fail", "Fail").setCallback([]() -> std::expected<void, std::string> { return std::unexpected("boom"); });

    const auto ok = registry.parseLine("/log warn   hello   world with spaces");
    ASSERT_TRUE(ok.has_value()) << ok.error().getMessage();
    EXPECT_EQ(ok->getMatchedCommand(), log_cmd);
    EXPECT_EQ(level, "warn"); EXPECT_EQ(msg, "hello   world with spaces"); EXPECT_EQ(hits, 1);
    ASSERT_TRUE(registry.parseLine("/log info -- -leading-dash text").has_value()); EXPECT_EQ(msg, "-leading-dash text");
    ASSERT_TRUE(registry.parse(std::array<std::string_view, 4> {{"/log", "error", "disk", "full"}}).has_value());
    EXPECT_EQ(msg, "disk full");
    ASSERT_TRUE(registry.parseLine("/exit").has_value()); EXPECT_TRUE(quit_hit);
    expect_error(registry.parseLine("/fail"), cli::errc::validation_failed, "boom");
    expect_error(registry.parseLine("/quitt"), cli::errc::unknown_command, "/quit");
    expect_error(registry.parseLine("/log --jobs"), cli::errc::missing_option_value);
    expect_error(registry.parseLine("/log --help=1"), cli::errc::unexpected_option_value);
    expect_error(registry.parseLine("/log info"), cli::errc::missing_required);
    expect_error(registry.parseLine("/quit extra"), cli::errc::unexpected_positional);
    expect_error(registry.parseLine("/log -j 0 info msg"), cli::errc::validation_failed, "jobs must be nonzero");

    const int hits_before = hits;
    const auto rh = registry.parseLine("--help");
    ASSERT_TRUE(rh.has_value()); EXPECT_TRUE(rh->isHelpRequested());
    EXPECT_NE(rh->getHelpText().find("Usage: mytool"), std::string_view::npos);
    EXPECT_NE(rh->getHelpText().find("/log"), std::string_view::npos);
    const auto sh = registry.parseLine("/log -h");
    ASSERT_TRUE(sh.has_value()); EXPECT_TRUE(sh->isHelpRequested()); EXPECT_EQ(sh->getMatchedCommand(), log_cmd);
    EXPECT_NE(sh->getHelpText().find("--jobs"), std::string_view::npos);
    EXPECT_NE(sh->getHelpText().find("[default: 4]"), std::string_view::npos);
    EXPECT_EQ(hits, hits_before);
}

TEST(CliRegistry, ValidatesRegistrationAndTreeSpecificationErrors)
{
    expect_spec_error(cli::errc::invalid_spec, [](cli::CommandRegistry & r) { r.getRoot().addAlias("root_alias"); });
    expect_spec_error(cli::errc::invalid_spec, [](cli::CommandRegistry & r) { r.getRoot().addFlag("badname"); });
    expect_spec_error(cli::errc::duplicate_name, [](cli::CommandRegistry & r) { r.getRoot().addFlag("-x,--extra"); r.getRoot().addFlag("--extra"); });
    expect_spec_error(cli::errc::duplicate_name, [](cli::CommandRegistry & r) {
        r.getRoot().addPositional<std::string>("same"); r.getRoot().addPositional<std::string>("same");
    });
    expect_spec_error(cli::errc::invalid_spec, [](cli::CommandRegistry & r) { r.addCommand("bad name"); });
    expect_spec_error(cli::errc::duplicate_name, [](cli::CommandRegistry & r) { r.addCommand("dup").addAlias("a1"); r.addCommand("other").addAlias("a1"); });
    expect_spec_error(cli::errc::invalid_spec, [](cli::CommandRegistry & r) { r.getRoot().addOption<std::string>("--opt").setRestOfLine(true); });
    expect_spec_error(cli::errc::invalid_spec, [](cli::CommandRegistry & r) {
        r.getRoot().addPositional<std::string>("a").setRestOfLine(true); r.getRoot().addPositional<std::string>("b");
    });
    expect_spec_error(cli::errc::invalid_spec, [](cli::CommandRegistry & r) {
        r.getRoot().addPositional<std::vector<std::string>>("a"); r.getRoot().addPositional<std::string>("b");
    });
    expect_spec_error(cli::errc::invalid_spec, [](cli::CommandRegistry & r) {
        r.getRoot().addPositional<std::vector<std::string>>("items", "Variadic").setRestOfLine(true);
    });
}

TEST(CliChoices, AcceptsStringViewsSpanListAndFilterRanges)
{
    cli::CommandRegistry registry {cli::RegistryOptions {}.setName("choices")};
    std::string mode;
    cli::CommandOption opt = registry.getRoot().addOption("-m,--mode", mode, "Mode");
    auto verify_choices = [&](auto && choices, std::string_view valid, std::string_view invalid) {
        opt.setChoices(choices);
        ASSERT_TRUE(registry.parseLine("-m " + std::string {valid}).has_value()); EXPECT_EQ(mode, valid);
        expect_error(registry.parseLine("-m " + std::string {invalid}), cli::errc::validation_failed);
    };
    const std::array<cli::ChoiceSpec, 2> spec_arr {{{"on", "Enabled"}, {"off", "Disabled"}}};
    auto filtered = spec_arr | std::views::filter([](const cli::ChoiceSpec & s) noexcept { return s.getValue() == "off"; });
    verify_choices(std::vector<std::string> {"alpha", "beta"}, "alpha", "gamma");
    verify_choices(std::vector<std::string_view> {"fast", "slow"}, "fast", "alpha");
    verify_choices(std::span<const cli::ChoiceSpec> {spec_arr}, "on", "offx");
    verify_choices(std::list<cli::ChoiceSpec> {{"low", "Low"}, {"high", "High"}}, "high", "mid");
    verify_choices(std::list<std::string> {"one", "two"}, "two", "high");
    verify_choices(filtered, "off", "on");
}

TEST(CliArgv, ParseArgvMutableConstContextEmptyAndNullEntries)
{
    struct ArgvCtx { std::string m_title {}; };
    cli::CommandRegistry registry {cli::RegistryOptions {}.setName("prog")};
    cli::Command root = registry.getRoot();
    bool smoke = false;
    std::string title = "default";
    std::vector<std::string> items;
    root.addFlag("--smoke", smoke, "Smoke mode"); root.addOption("--title", title, "Window title");
    root.addPositional("items", items, "Items");

    const std::array<const char *, 4> main_argv {{"prog.exe", "--smoke", "--title", "Hello"}};
    ASSERT_TRUE(cli::utils::parse_argv(registry, static_cast<int>(main_argv.size()), main_argv.data()).has_value());
    EXPECT_TRUE(smoke); EXPECT_EQ(title, "Hello");
    EXPECT_TRUE(cli::utils::parse_argv(registry, 0, nullptr).has_value()); EXPECT_TRUE(items.empty());
    EXPECT_TRUE(cli::utils::parse_argv(registry, 1, nullptr).has_value()); EXPECT_TRUE(items.empty());
    EXPECT_TRUE(cli::utils::parse_argv(registry, 3, nullptr).has_value());
    const std::array<const char *, 4> null_argv {{"prog", "first", nullptr, "last"}};
    ASSERT_TRUE(cli::utils::parse_argv(registry, static_cast<int>(null_argv.size()), null_argv.data()).has_value());
    EXPECT_EQ(items, (std::vector<std::string> {"first", "", "last"}));

    const cli::CommandRegistry & creg = registry;
    ASSERT_TRUE(creg.validate().has_value());
    const std::array<const char *, 3> cargv {{"prog.exe", "--title", "Const"}};
    const auto cres = cli::utils::parse_argv(creg, static_cast<int>(cargv.size()), cargv.data());
    ASSERT_TRUE(cres.has_value()); EXPECT_EQ(title, "default");
    EXPECT_EQ(cres->getValue<std::string>("--title"), std::optional<std::string> {"Const"});
    root.setCallback<ArgvCtx>([](const cli::ParseResult & res, ArgvCtx & ctx) { ctx.m_title = res.getValueOr<std::string>("--title", ""); });
    ASSERT_TRUE(creg.validate().has_value());
    ArgvCtx ctx {};
    ASSERT_TRUE(cli::utils::parse_argv(creg, static_cast<int>(cargv.size()), cargv.data(), ctx).has_value());
    EXPECT_EQ(title, "default"); EXPECT_EQ(ctx.m_title, "Const");
    EXPECT_TRUE(cli::utils::parse_argv(creg, 0, nullptr, ctx).has_value()); EXPECT_EQ(ctx.m_title, "");
}

TEST(CliCompleter, CompletesSlotsHintsAndShiftRanges)
{
    cli::CommandRegistry registry {cli::RegistryOptions {}.setName("console")};
    cli::Command log_cmd = registry.addCommand("/log", "Emit log");
    log_cmd.addOption<std::string>("-l,--level", "Log level").setChoices({{"trace", "Trace"}, {"debug", "Debug"}, {"warn", "Warn"}});
    log_cmd.addOption<int>("-s,--steps", "Step count");
    log_cmd.addPositional<std::string>("target", "Target file").setCompleter([](std::string_view p, std::vector<cli::CompletionCandidate> & out) {
        if (std::string_view {"cmd_alias"}.starts_with(p)) {
            out.push_back(cli::CompletionCandidate {.m_insert_text = "cmd_alias", .m_kind = cli::CompletionKind::eCommand});
        }
        for (const std::string_view n : std::array<std::string_view, 2> {"alpha.txt", "beta.txt"}) {
            if (n.starts_with(p)) { out.push_back(cli::CompletionCandidate {.m_insert_text = std::string {n}, .m_description = "File"}); }
        }
    });
    registry.addCommand("/clear", "Clear screen");

    const auto c1 = registry.complete("/lo", 3u);
    ASSERT_EQ(c1.getCandidates().size(), 1u); EXPECT_FALSE(c1.isEmpty());
    EXPECT_EQ(c1.getCandidates()[0].getInsertText(), "/log "); EXPECT_EQ(c1.getCandidates()[0].getLabel(), "/log"); EXPECT_EQ(c1.getInlineHint(), "g ");
    const auto c2 = registry.complete("/log --l", 8u);
    ASSERT_EQ(c2.getCandidates().size(), 1u); EXPECT_EQ(c2.getCandidates()[0].getInsertText(), "--level"); EXPECT_EQ(c2.getInlineHint(), "evel");
    const auto c3 = registry.complete("/log --level=w", 14u);
    ASSERT_EQ(c3.getCandidates().size(), 1u); EXPECT_EQ(c3.getCandidates()[0].getReplaceBegin(), 13u); EXPECT_EQ(c3.getCandidates()[0].getReplaceEnd(), 14u);
    EXPECT_EQ(c3.getCandidates()[0].getInsertText(), "warn"); EXPECT_EQ(c3.getInlineHint(), "arn");
    const auto c4 = registry.complete("/log -l tr", 10u);
    ASSERT_EQ(c4.getCandidates().size(), 1u); EXPECT_EQ(c4.getCandidates()[0].getInsertText(), "trace");
    const auto c5 = registry.complete("/log --level warn --", 20u);
    EXPECT_FALSE(has_candidate(c5, "--level")); EXPECT_TRUE(has_candidate(c5, "--steps"));
    const auto c6 = registry.complete("/log al trailing", 7u);
    ASSERT_EQ(c6.getCandidates().size(), 1u); EXPECT_EQ(c6.getCandidates()[0].getInsertText(), "alpha.txt");
    EXPECT_EQ(c6.getCandidates()[0].getKind(), cli::CompletionKind::ePositional); EXPECT_TRUE(c6.getInlineHint().empty());
    const auto c7 = registry.complete("/log cmd", 8u);
    ASSERT_EQ(c7.getCandidates().size(), 1u); EXPECT_EQ(c7.getCandidates()[0].getKind(), cli::CompletionKind::eCommand);
    EXPECT_TRUE(registry.complete("/zzz", 4u).isEmpty());

    constexpr std::size_t k_max = std::numeric_limits<std::size_t>::max();
    static_assert([]() constexpr {
        cli::CompletionResult r {};
        r.m_candidates.push_back(cli::CompletionCandidate {.m_replace_begin = 2u, .m_replace_end = 5u, .m_insert_text = "abc"});
        r.m_candidates.push_back(cli::CompletionCandidate {.m_replace_begin = k_max - 2u, .m_replace_end = k_max - 1u, .m_insert_text = "xyz"});
        r.m_inline_hint = "bc"; r.shiftRanges(4u);
        return r.getCandidates()[0].getReplaceBegin() == 6u and r.getCandidates()[0].getReplaceEnd() == 9u
            and r.getCandidates()[1].getReplaceBegin() == k_max and r.getCandidates()[1].getReplaceEnd() == k_max and r.getInlineHint() == "bc";
    }());
    static_assert([]() constexpr {
        cli::CompletionResult r {};
        r.m_candidates.push_back(cli::CompletionCandidate {.m_replace_begin = 1u, .m_replace_end = 3u, .m_insert_text = "run"});
        r.m_inline_hint = "n";
        const cli::CompletionResult s = std::move(r).shiftRanges(2u).shiftRanges(3u);
        return s.getCandidates()[0].getReplaceBegin() == 6u and s.getCandidates()[0].getReplaceEnd() == 8u and s.getInlineHint() == "n";
    }());

    const std::string_view full = "[0, 1]/log --level w";
    constexpr std::size_t k_prefix = 6u;
    const auto & shifted = registry.complete(full.substr(k_prefix), full.size() - k_prefix).shiftRanges(k_prefix);
    ASSERT_EQ(shifted.getCandidates().size(), 1u); EXPECT_EQ(shifted.getCandidates()[0].getReplaceBegin(), full.size() - 1u);
    EXPECT_EQ(shifted.getCandidates()[0].getReplaceEnd(), full.size());
    EXPECT_EQ(shifted.getCandidates()[0].getInsertText(), "warn"); EXPECT_EQ(shifted.getInlineHint(), "arn");
}

TEST(CliUnbound, TypedOptionsDefaultsShadowingMoveOnlyAndParseResult)
{
    using OptI = std::optional<int>;
    using OptS = std::optional<std::string>;
    using VecI = std::vector<int>;
    CountingResource counter {};
    {
        cli::CommandRegistry registry {cli::RegistryOptions {}.setName("app").setMemoryResource(counter)};
        cli::Command root = registry.getRoot();
        cli::CommandOption root_fmt = root.addOption<std::string>("-f,--format", "Root format", "text");
        cli::CommandOption root_flag = root.addFlag("-v,--verbose", "Verbose");
        cli::Command run_cmd = root.addCommand("run", "Run task");
        cli::CommandOption sub_fmt = run_cmd.addOption<std::string>("-f,--format", "Sub format", "json");
        cli::CommandOption port_opt = run_cmd.addOption<int>("-p,--port", "Listen port", 8080);
        cli::CommandOption opt_timeout = run_cmd.addOption<OptI>("--timeout", "Optional timeout");
        cli::CommandOption id_opt = run_cmd.addOption<VecI>("-i,--id", "Ids", VecI {7, 8});
        cli::CommandOption color_opt = run_cmd.addOption<ColorTag>("--color", "Accent color");
        cli::CommandOption mo_opt = run_cmd.addOption<std::vector<MoveOnlyToken>>("--tok", "Move-only token");
        std::vector<MoveOnlyToken> bound_tokens {};
        cli::CommandOption bound_mo_opt = run_cmd.addOption("--btok", bound_tokens, "Bound move-only token");
        cli::CommandOption target_pos = run_cmd.addPositional<std::string>("target", "Target name", "default-target");
        cli::CommandOption extra_pos = run_cmd.addPositional<VecI>("extra", "Extra numbers");

        const std::string help = run_cmd.formatHelp();
        EXPECT_NE(help.find("[default: json]"), std::string_view::npos);
        EXPECT_NE(help.find("[default: 8080]"), std::string_view::npos);
        EXPECT_NE(help.find("[default: default-target]"), std::string_view::npos);

        const auto defs = registry.parseLine("run");
        ASSERT_TRUE(defs.has_value()) << defs.error().getMessage();
        const auto & d = *defs;
        EXPECT_EQ(d.getMatchedCommand(), run_cmd); EXPECT_EQ(d.getMatchedCommandPath(), "app run");
        EXPECT_TRUE(d.isMatched(root)); EXPECT_TRUE(d.isMatched(run_cmd)); EXPECT_FALSE(d.isMatched(root_flag));
        EXPECT_EQ(d.getValue<bool>(root_flag), std::optional<bool> {false});
        EXPECT_EQ(d.getValue<std::string>("--format"), OptS {"json"}); EXPECT_EQ(d.getValue<std::string>(sub_fmt), OptS {"json"});
        EXPECT_EQ(d.getValue<std::string>(root_fmt), OptS {"text"});
        EXPECT_EQ(d.getValue<int>(port_opt), OptI {8080}); EXPECT_EQ(d.getValue<int>("--port"), OptI {8080});
        EXPECT_EQ(d.getValueOr<int>("--port", 1234), 8080); EXPECT_EQ(d.getValue<std::string>("--port"), std::nullopt);
        EXPECT_FALSE(d.getValue<int>(opt_timeout).has_value()); EXPECT_EQ(d.getValueOr<int>(opt_timeout, 30), 30);
        EXPECT_EQ(d.getValue<VecI>(id_opt), (std::optional<VecI> {VecI {7, 8}})); EXPECT_EQ(d.getValues<int>("--id"), (VecI {7, 8}));
        EXPECT_EQ(d.getValue<std::string>("target"), OptS {"default-target"});
        EXPECT_EQ(d.getValue<std::string>(target_pos), OptS {"default-target"});
        EXPECT_FALSE(d.getValue<std::vector<MoveOnlyToken>>(mo_opt).has_value());
        EXPECT_TRUE(d.getValues<MoveOnlyToken>(mo_opt).empty()); EXPECT_FALSE(d.getValue<std::string>("--missing").has_value());

        const auto parsed = registry.parseLine("-v run -f yaml -p 9090 --timeout 15 -i 1 --id=2 --color #112233 --tok a --tok b --btok x main 10 20");
        ASSERT_TRUE(parsed.has_value()) << parsed.error().getMessage();
        const auto & p = *parsed;
        ASSERT_EQ(bound_tokens.size(), 1u); EXPECT_EQ(bound_tokens[0].m_text, "x");
        EXPECT_TRUE(p.isMatched(bound_mo_opt)); EXPECT_TRUE(p.isMatched(root_flag)); EXPECT_TRUE(p.isMatched("-v"));
        EXPECT_EQ(p.getMatchCount("--verbose"), 1u); EXPECT_EQ(p.getValue<bool>("--verbose"), std::optional<bool> {true});
        EXPECT_EQ(p.getValue<std::string>("-f"), OptS {"yaml"});
        EXPECT_EQ(p.getRawValue(sub_fmt), std::optional<std::string_view> {"yaml"});
        EXPECT_EQ(p.getValue<std::string>(root_fmt), OptS {"text"});
        EXPECT_EQ(p.getValue<int>("--port"), OptI {9090}); EXPECT_EQ(p.getValue<int>("--timeout"), OptI {15});
        EXPECT_EQ(p.getValue<OptI>("--timeout"), std::optional<OptI> {15});
        EXPECT_EQ(p.getRawValues("--id").size(), 2u); EXPECT_EQ(p.getValues<int>("--id"), (VecI {1, 2}));
        EXPECT_EQ(p.getValue<VecI>("--id"), (std::optional<VecI> {VecI {1, 2}}));
        const auto color = p.getValue<ColorTag>(color_opt); ASSERT_TRUE(color.has_value()); EXPECT_EQ(color->m_name, "#112233");
        const auto toks = p.getValue<std::vector<MoveOnlyToken>>(mo_opt); ASSERT_TRUE(toks.has_value()); ASSERT_EQ(toks->size(), 2u);
        EXPECT_EQ((*toks)[0].m_text, "a"); EXPECT_EQ((*toks)[1].m_text, "b");
        const auto tvec = p.getValues<MoveOnlyToken>(mo_opt); ASSERT_EQ(tvec.size(), 2u);
        EXPECT_EQ(tvec[0].m_text, "a"); EXPECT_EQ(tvec[1].m_text, "b");
        EXPECT_EQ(p.getValue<std::string>("target"), OptS {"main"}); EXPECT_EQ(p.getValues<int>(extra_pos), (VecI {10, 20}));
        EXPECT_EQ(run_cmd.findPositional("target"), target_pos);
        EXPECT_EQ(cli::CommandView {run_cmd}.findPositional("extra"), extra_pos);
        expect_error(registry.parseLine("run --color nope"), cli::errc::invalid_value);
    }
    EXPECT_EQ(counter.getActiveBytes(), 0u);
}

TEST(CliStateless, ConstRegistryViewsValidationAndNonMutatingParse)
{
    cli::CommandRegistry registry {cli::RegistryOptions {}.setName("svc")};
    int bound_port = 1111;
    bool bound_flag = false;
    cli::Command sub = registry.getRoot().addCommand("serve", "Serve HTTP");
    cli::CommandOption port_opt = sub.addOption("-p,--port", bound_port, "Port");
    cli::CommandOption flag_opt = sub.addFlag("-d,--debug", bound_flag, "Debug");
    cli::CommandOption host_pos = sub.addPositional<std::string>("host", "Bind host", "127.0.0.1");

    const cli::CommandRegistry & creg = registry;
    const cli::CommandView root_view = creg.getRoot(), sub_view = creg.findCommand("serve");
    ASSERT_TRUE(root_view); ASSERT_TRUE(sub_view); EXPECT_EQ(sub_view.getParent(), root_view);
    EXPECT_EQ(sub_view.findOption("--port"), port_opt); EXPECT_EQ(sub_view.findPositional("host"), host_pos);

    const auto r1 = creg.parseLine("serve -d -p 2222 0.0.0.0");
    ASSERT_TRUE(r1.has_value()) << r1.error().getMessage();
    EXPECT_EQ(bound_port, 1111); EXPECT_FALSE(bound_flag); EXPECT_FALSE(sub.isMatched());
    EXPECT_EQ(port_opt.getMatchCount(), 0u); EXPECT_EQ(flag_opt.getMatchCount(), 0u);
    EXPECT_EQ(r1->getValue<int>(port_opt), std::optional<int> {2222});
    EXPECT_EQ(r1->getValue<bool>(flag_opt), std::optional<bool> {true});
    EXPECT_EQ(r1->getValue<std::string>(host_pos), std::optional<std::string> {"0.0.0.0"});

    cli::CommandRegistry other_reg {cli::RegistryOptions {}.setName("other")};
    const cli::OptionView other_flag = other_reg.getRoot().addFlag("-x,--other", "Other flag");
    EXPECT_FALSE((cli::ParseResult {}).getValue<bool>(flag_opt).has_value());
    EXPECT_FALSE(r1->getValue<bool>(other_flag).has_value());

    ASSERT_TRUE(creg.validate().has_value()); ASSERT_TRUE(registry.validate().has_value());
    const auto r2 = creg.parseLine("serve --port 3333 localhost");
    ASSERT_TRUE(r2.has_value()) << r2.error().getMessage();
    EXPECT_EQ(bound_port, 1111); EXPECT_FALSE(bound_flag);
    EXPECT_EQ(r2->getValue<int>("--port"), std::optional<int> {3333});
    EXPECT_EQ(r2->getValue<std::string>("host"), std::optional<std::string> {"localhost"});

    ASSERT_TRUE(registry.parseLine("serve -d -p 4444").has_value());
    EXPECT_EQ(bound_port, 4444); EXPECT_TRUE(bound_flag); EXPECT_TRUE(sub.isMatched());
    EXPECT_EQ(port_opt.getMatchCount(), 1u); EXPECT_EQ(flag_opt.getMatchCount(), 1u);
}

TEST(CliContext, CallbacksConstSafetyReentrancyAndClearing)
{
    struct RouterContext { std::vector<std::string> m_events {}; const cli::CommandRegistry * m_registry_p = nullptr; int m_depth = 0; };
    struct WrongContext { int m_dummy = 0; };
    constexpr std::string_view k_ctx_err = "missing or mismatched parse context";

    cli::CommandRegistry registry {cli::RegistryOptions {}.setName("router")};
    int hits = 0;
    cli::Command ping = registry.addCommand("/ping", "Stateless ping");
    ping.addOption<int>("-n,--count", "Count", 1);
    ping.setCallback([&hits](const cli::ParseResult & res) { hits += res.getValueOr<int>("--count", 0); });
    registry.addCommand("/echo", "Echo").addPositional<std::string>("msg", "Msg").setRequired(true).setRestOfLine(true);
    registry.findCommand("/echo").setCallback<RouterContext>([](const cli::ParseResult & r, RouterContext & c) {
        c.m_events.push_back(r.getValueOr<std::string>("msg", ""));
    });
    registry.addCommand("/touch", "Touch").setCallback<RouterContext>([](RouterContext & c) { c.m_events.push_back("touched"); });
    registry.addCommand("/check", "Check").setCallback<RouterContext>([](RouterContext & c) -> std::expected<void, std::string> {
        if (c.m_depth > 2) { return std::unexpected("too deep"); }
        c.m_events.push_back("checked"); return {};
    });
    cli::Command route = registry.addCommand("/route", "Route");
    route.addPositional<std::string>("inner", "Inner").setRequired(true).setRestOfLine(true);
    route.setCallback<RouterContext>([](const cli::ParseResult & r, RouterContext & c) -> std::expected<void, std::string> {
        if (c.m_registry_p == nullptr) { return std::unexpected("missing registry"); }
        ++c.m_depth; const auto in = c.m_registry_p->parseLine(r.getValueOr<std::string>("inner", ""), c); --c.m_depth;
        if (not in) { return std::unexpected(std::string {in.error().getMessage()}); }
        return {};
    });
    registry.addCommand("/read", "Read").setCallback<const RouterContext>([](const cli::ParseResult &, const RouterContext &) {});
    cli::Command chk = registry.addCommand("/check_res", "Stateless fallible");
    chk.addOption<int>("--v", "Value", 0);
    chk.setCallback([](const cli::ParseResult & r) -> std::expected<void, std::string> {
        if (r.getValueOr<int>("--v", 0) < 0) { return std::unexpected("negative"); }
        return {};
    });

    ASSERT_TRUE(registry.validate().has_value());
    const cli::CommandRegistry & creg = registry;
    ASSERT_TRUE(creg.parseLine("/ping -n 3").has_value()); EXPECT_EQ(hits, 3);
    ASSERT_TRUE(creg.parseLine("/check_res --v 5").has_value());
    expect_error(creg.parseLine("/check_res --v -1"), cli::errc::validation_failed, "negative");

    RouterContext ctx {.m_registry_p = &creg};
    const RouterContext & cctx = ctx;
    ASSERT_TRUE(creg.parseLine("/echo hello world", ctx).has_value());
    ASSERT_TRUE(creg.parseLine("/touch", ctx).has_value()); ASSERT_TRUE(creg.parseLine("/check", ctx).has_value());
    ASSERT_TRUE(creg.parseLine("/route /route /echo nested message", ctx).has_value());
    ASSERT_TRUE(creg.parseLine("/read", ctx).has_value()); ASSERT_TRUE(creg.parseLine("/read", cctx).has_value());
    EXPECT_EQ(ctx.m_events, (std::vector<std::string> {"hello world", "touched", "checked", "nested message"}));

    WrongContext wrong {};
    expect_error(creg.parseLine("/echo hi"), cli::errc::validation_failed, k_ctx_err);
    expect_error(creg.parseLine("/echo hi", wrong), cli::errc::validation_failed, k_ctx_err);
    expect_error(creg.parseLine("/touch", cctx), cli::errc::validation_failed, k_ctx_err);

    const int before = hits;
    std::function<void(const cli::ParseResult &)> empty_fn {};
    ping.setCallback(empty_fn); ASSERT_TRUE(creg.parseLine("/ping -n 9").has_value());
    ping.setCallback(cli::Command::void_callback_t {}); ASSERT_TRUE(creg.parseLine("/ping -n 1").has_value());
    ping.setCallback(cli::Command::fallible_callback_t {}); ASSERT_TRUE(creg.parseLine("/ping -n 1").has_value());
    ping.setCallback(static_cast<void (*)()>(nullptr)); ASSERT_TRUE(creg.parseLine("/ping -n 1").has_value());
    g_free_callback_hits = 0; ping.setCallback(free_void_callback); ASSERT_TRUE(creg.parseLine("/ping -n 1").has_value());
    EXPECT_EQ(g_free_callback_hits, 1); EXPECT_EQ(hits, before);
}

TEST(CliConcurrency, ParsesLargeLinesConcurrentlyAgainstMonotonicRegistry)
{
    std::array<std::byte, 64 * 1024> backing_buf {};
    std::pmr::monotonic_buffer_resource mono {backing_buf.data(), backing_buf.size(), std::pmr::null_memory_resource()};
    cli::CommandRegistry registry {cli::RegistryOptions {}.setName("mt").setMemoryResource(mono)};
    cli::Command cmd = registry.addCommand("job", "Run job");
    cmd.addOption<int>("-i,--id", "Job id").setRequired(true);
    cmd.addOption<std::string>("-p,--payload", "Large payload").setRequired(true);
    ASSERT_TRUE(registry.validate().has_value());

    const cli::CommandRegistry & creg = registry;
    std::atomic<bool> failed {false};
    std::vector<std::jthread> threads;
    for (int t = 0; t < 4; ++t) {
        threads.emplace_back([&, t]() {
            for (int i = 0; i < 50; ++i) {
                const int id = t * 1000 + i;
                const std::string payload (5000u, static_cast<char>('a' + ((t + i) % 26)));
                const auto res = creg.parseLine("job --id " + std::to_string(id) + " --payload " + payload);
                if (not res.has_value() or res->getValue<int>("--id") != std::optional<int> {id}
                    or res->getRawValue("--payload") != std::optional<std::string_view> {payload}) {
                    failed.store(true, std::memory_order_relaxed);
                }
            }
        });
    }
    threads.clear();
    EXPECT_FALSE(failed.load(std::memory_order_relaxed));
}
