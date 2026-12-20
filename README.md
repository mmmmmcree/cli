# lcf::cli

Zero-third-party-dependency C++23 command registration, typed argument parsing, and tab-completion library (`LCFCli::cli`, module `lcf.cli`) supporting both process startup `argc/argv` and interactive runtime REPL command lines.

## Features

- **Zero external dependencies, Pimpl PMR ownership**: `CommandRegistry` owns a single `utils::UniqueHandle<details::RegistryImpl *>` backed by the configured `std::pmr::memory_resource` (`std::pmr::deque` command & option pools plus stack-backed `monotonic_buffer_resource` scratch buffers during parsing, completion, and help formatting). Moving or move-assigning `CommandRegistry` preserves existing `Command`, `CommandOption`, and `ParseResult` handles and leaves moved-from registries null-safe. Root command attributes are configured through `registry.getRoot()`.
- **Unified handle subsystem (`lcf::cli::utils`)**: Ships `BorrowedHandle`, `UniqueHandle` (defaulting `Traits = unique_handle_traits<Handle>`), `SharedHandle`, and `adopt_out` matching the `lcf::win` handle model.
- **Typed variable binding + zero-exception parsing**: Bind `bool`, signed/unsigned integers, floating-point numbers (`float`/`double`, not `long double`), `std::string`, `std::filesystem::path`, `std::optional<T>`, `std::vector<T>`, or custom `lcf::cli::utils::value_traits<T>` specializations (`type_name()` + `parse()`) directly to caller variables, with `std::expected<ParseResult, ParseError>` diagnostics, unified `lcf::cli::error_category()`, and typo suggestions.
- **Dual entry points (startup + REPL)**:
  - `parse(std::span<const std::string_view>)` and `lcf::cli::utils::parse_argv(registry, argc, argv)` for startup flags/options.
  - `parseLine(std::string_view)` with quote/escape tokenization, automatic bound-default restoration between invocations, and `setRestOfLine(true)` trailing capture for console/REPL commands (cannot be combined with variadic positionals).
- **Built-in help & completion metadata**: Auto-formats aligned `--help`/`-h` usage text and provides renderer-agnostic `complete(line, cursor)` results (`CompletionResult::isEmpty()`, subcommands, aliases, options, `--opt=val`, choice lists, custom completers preserving explicit `ECompletionKind`, and inline hints) that bridge directly to `lcf::console`.

## Build, Examples & Sandbox

```bash
cmake --preset clang-modules
cmake --build --preset clang-modules-debug
cmake --build --preset clang-modules-debug --target cli_examples cli_sandbox
ctest --preset clang-modules-debug --output-on-failure
```

- `sandbox/sandbox.cpp` registers `cli_sandbox`.
- `examples/basic/basic_main.cpp` registers `cli_example_basic` (pass `--demo` for non-interactive mode).
