# lcf::cli

Zero-third-party-dependency C++23 command registration, typed argument parsing, and tab-completion library (`LCFCli::cli`, module `lcf.cli`) supporting both process startup `argc/argv` and interactive runtime REPL command lines.

## Features

- **Zero external dependencies, direct PMR ownership (no Pimpl indirection)**: `CommandRegistry` directly owns its PMR-backed command & option pools (`std::pmr::deque`), using stack-backed `monotonic_buffer_resource` scratch buffers during parsing, completion, and help formatting. `Command` and `CommandOption` are lightweight 16-byte non-owning index handles; root command attributes are configured through `registry.root()`.
- **Typed variable binding + zero-exception parsing**: Bind `bool`, signed/unsigned integers, floating-point numbers, `std::string`, `std::filesystem::path`, `std::optional<T>`, `std::vector<T>`, or custom `ValueTraits<T>` types directly to caller variables, with `std::expected<ParseResult, ParseError>` diagnostics and typo suggestions.
- **Dual entry points (startup + REPL)**:
  - `parse(std::span<const std::string_view>)` and `lcf::cli::utils::parse_argv(registry, argc, argv)` for startup flags/options.
  - `parseLine(std::string_view)` with quote/escape tokenization, automatic bound-default restoration between invocations, and `setRestOfLine(true)` trailing capture for console/REPL commands.
- **Built-in help & completion metadata**: Auto-formats aligned `--help`/`-h` usage text and provides renderer-agnostic `complete(line, cursor)` results (subcommands, aliases, options, `--opt=val`, choice lists, custom completers, and inline hints) that bridge directly to `lcf::console`.

## Build, Examples & Sandbox

```bash
cmake --preset clang -DLCF_CLI_USE_MODULES=ON
cmake --build build/clang --config Debug
ctest --preset clang-debug --output-on-failure
```

- `sandbox/sandbox.cpp` registers `cli_sandbox`.
- `examples/basic/basic_main.cpp` registers `cli_example_basic` (pass `--demo` for non-interactive mode).
