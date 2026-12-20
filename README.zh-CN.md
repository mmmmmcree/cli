# lcf::cli

[English](README.md) | [简体中文](README.zh-CN.md)

零第三方依赖的 C++23 命令注册、类型化参数解析与 Tab 补全库（`LCFCli::cli`，模块 `lcf.cli`），同时支持进程启动 `argc/argv` 与交互式运行时 REPL 命令行。

## 特性

- **零外部依赖，Pimpl PMR 所有权**：`CommandRegistry` 仅持有一个 `utils::UniqueHandle<details::RegistryImpl *>`，内部节点池（`std::pmr::deque`）基于传入的 `std::pmr::memory_resource` 分配，解析、补全与帮助格式化均使用栈缓冲 `monotonic_buffer_resource`。移动构造或移动赋值 `CommandRegistry` 后，既有 `Command`、`CommandOption` 与 `ParseResult` 句柄依然有效，被移走对象处于安全的空状态。根命令属性通过 `registry.getRoot()` 配置。
- **统一句柄子系统（`lcf::cli::utils`）**：提供与 `lcf::win` 对齐的 `BorrowedHandle`、`UniqueHandle`（默认 `Traits = unique_handle_traits<Handle>`）、`SharedHandle` 与 `adopt_out`。
- **类型化变量绑定与无异常解析**：支持直接绑定 `bool`、有/无符号整数、浮点数（`float`/`double`，不含 `long double`）、`std::string`、`std::filesystem::path`、`std::optional<T>`、`std::vector<T>` 或自定义 `lcf::cli::utils::value_traits<T>`（提供 `type_name()` 与 `parse()`），返回 `std::expected<ParseResult, ParseError>`、统一 `lcf::cli::error_category()` 与拼写建议。
- **双入口（启动参数 + REPL）**：
  - `parse(std::span<const std::string_view>)` 与 `lcf::cli::utils::parse_argv(registry, argc, argv)` 用于启动参数解析。
  - `parseLine(std::string_view)` 支持引号/转义分词、重复调用间自动恢复默认值，以及 `setRestOfLine(true)` 捕获行尾文本（不可与可变参数位置参数同时使用）。
- **内置帮助与补全元数据**：自动生成对齐的 `--help`/`-h` 帮助文本，并提供渲染无关的 `complete(line, cursor)` 补全结果（`CompletionResult::isEmpty()`、子命令、别名、选项、`--opt=val`、候选列表、保留显式 `ECompletionKind` 的自定义补全器与行内提示）。

## 构建、示例与沙盒

```bash
cmake --preset clang-modules
cmake --build --preset clang-modules-debug
cmake --build --preset clang-modules-debug --target cli_examples cli_sandbox
ctest --preset clang-modules-debug --output-on-failure
```

- `sandbox/sandbox.cpp` 注册目标 `cli_sandbox`。
- `examples/basic/basic_main.cpp` 注册目标 `cli_example_basic`（传入 `--demo` 运行非交互演示）。
