#pragma once

#include <cli/config/macros.h>
#include <cli/declarations/enums.h>
#include <cli/declarations/structs.h>
#include <cli/export.h>
#include <cli/utils/handle/UniqueHandle.h>
#include <cli/utils/value_traits.h>

#include <concepts>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <functional>
#include <memory>
#include <memory_resource>
#include <string>
#include <string_view>
#include <type_traits>
#include <typeinfo>
#include <utility>
#include <vector>

LCF_CLI_EXPORT
namespace lcf::cli {

struct ParseResult;

} // namespace lcf::cli

LCF_CLI_EXPORT
namespace lcf::cli::details {

struct RegistryImpl;

enum class CommandIndex : std::uint32_t {};
enum class OptionIndex : std::uint32_t {};

inline constexpr CommandIndex k_root_command_index {0u};

// Type-erased non-owning reference matched by exact std::type_info (no base/derived conversion).
struct ContextRef
{
    void * m_context_p = nullptr;
    const std::type_info * m_type_p = nullptr;
    bool m_is_const = false;

    template <typename Ctx>
    static ContextRef from(Ctx & ctx) noexcept
    {
        using Base = std::remove_cv_t<Ctx>;
        return ContextRef {
            .m_context_p = const_cast<void *>(static_cast<const void *>(std::addressof(ctx))),
            .m_type_p = &typeid(Base),
            .m_is_const = std::is_const_v<Ctx>,
        };
    }

    template <typename Ctx>
    Ctx * as() const noexcept
    {
        using Base = std::remove_cv_t<Ctx>;
        if (m_context_p == nullptr or m_type_p == nullptr) { return nullptr; }
        if (*m_type_p != typeid(Base)) { return nullptr; }
        if (m_is_const and not std::is_const_v<Ctx>) { return nullptr; }
        return static_cast<Ctx *>(m_context_p);
    }
};

struct ParsedOptionEntry
{
    OptionIndex m_index {};
    std::size_t m_count = 0;
    std::vector<std::string> m_raw_values {};

    bool operator==(const ParsedOptionEntry &) const noexcept = default;
};

using validator_fn_t = std::function<std::expected<void, std::string>(std::string_view)>;
using completer_fn_t = std::function<void(std::string_view prefix, std::vector<CompletionCandidate> & out)>;
using void_callback_t = std::function<void()>;
using fallible_callback_t = std::function<std::expected<void, std::string>()>;
using parse_callback_t = std::function<std::expected<void, std::string>(const ParseResult &, ContextRef)>;

struct ResetSlotBase
{
    virtual ~ResetSlotBase() noexcept = default;
    virtual void restore() const = 0;
    virtual void destroy(std::pmr::memory_resource & resource) noexcept = 0;
};

template <typename T>
class TypedResetSlot final : public ResetSlotBase
{
public:
    explicit TypedResetSlot(T & target) : m_target_p(std::addressof(target)), m_initial(target) {}
    void restore() const override { *m_target_p = m_initial; }
    void destroy(std::pmr::memory_resource & resource) noexcept override
    {
        std::pmr::polymorphic_allocator<TypedResetSlot> alloc {std::addressof(resource)};
        alloc.delete_object(this);
    }
private:
    T * m_target_p = nullptr;
    T m_initial {};
};

struct ResetSlotTraits
{
    std::pmr::memory_resource * m_resource_p = nullptr;

    void destroy(ResetSlotBase * slot_p) noexcept
    {
        if (m_resource_p != nullptr) { slot_p->destroy(*m_resource_p); }
    }
};

using reset_slot_handle_t = utils::UniqueHandle<ResetSlotBase *, ResetSlotTraits>;

struct DefaultSlotBase
{
    virtual ~DefaultSlotBase() noexcept = default;
    virtual const void * getValuePtr(const std::type_info & type) const noexcept = 0;
    virtual void destroy(std::pmr::memory_resource & resource) noexcept = 0;
};

template <typename T>
class TypedDefaultSlot final : public DefaultSlotBase
{
public:
    explicit TypedDefaultSlot(T value) : m_value(std::move(value)) {}
    const void * getValuePtr(const std::type_info & type) const noexcept override
    {
        if (type == typeid(T)) { return std::addressof(m_value); }
        return nullptr;
    }
    void destroy(std::pmr::memory_resource & resource) noexcept override
    {
        std::pmr::polymorphic_allocator<TypedDefaultSlot> alloc {std::addressof(resource)};
        alloc.delete_object(this);
    }
private:
    T m_value {};
};

struct DefaultSlotTraits
{
    std::pmr::memory_resource * m_resource_p = nullptr;

    void destroy(DefaultSlotBase * slot_p) noexcept
    {
        if (m_resource_p != nullptr) { slot_p->destroy(*m_resource_p); }
    }
};

using default_slot_handle_t = utils::UniqueHandle<DefaultSlotBase *, DefaultSlotTraits>;

using raw_validator_fn_t = bool (*)(const void * option_node_p, std::string_view raw_value, ParseError & out_error);
using value_apply_fn_t = std::expected<void, ParseError> (*)(
    void * target_p,
    std::string_view raw_value,
    bool first_match,
    const void * option_node_p,
    raw_validator_fn_t validate_f);

template <typename T>
std::expected<void, ParseError> apply_bound_value(
    void * target_p,
    std::string_view raw_value,
    [[maybe_unused]] bool first_match,
    const void * option_node_p,
    raw_validator_fn_t validate_f)
{
    using ValueType = utils::unwrapped_value_t<T>;
    auto parsed = utils::value_traits<ValueType>::parse(raw_value);
    if (not parsed) { return std::unexpected(ParseError {.m_code = parsed.error()}); }
    ParseError validation_error {};
    if (validate_f != nullptr and not validate_f(option_node_p, raw_value, validation_error)) {
        return std::unexpected(std::move(validation_error));
    }
    if (target_p == nullptr) { return {}; }
    auto & target = *static_cast<T *>(target_p);
    if constexpr (utils::is_vector_v<T>) {
        if (first_match) { target.clear(); }
        target.push_back(std::move(*parsed));
    } else {
        target = std::move(*parsed);
    }
    return {};
}

template <typename T>
concept reset_slot_copyable_c = std::copyable<T>
    and (not utils::is_vector_v<T> or std::copyable<utils::unwrapped_value_t<T>>);

template <typename T>
reset_slot_handle_t allocate_reset_slot(
    [[maybe_unused]] std::pmr::memory_resource & resource,
    [[maybe_unused]] T & target)
{
    if constexpr (reset_slot_copyable_c<T>) {
        std::pmr::polymorphic_allocator<TypedResetSlot<T>> alloc {std::addressof(resource)};
        ResetSlotBase * slot_p = alloc.template new_object<TypedResetSlot<T>>(target);
        return reset_slot_handle_t::adopt(slot_p, ResetSlotTraits {.m_resource_p = std::addressof(resource)});
    } else {
        return {};
    }
}

template <typename T>
default_slot_handle_t allocate_default_slot(std::pmr::memory_resource & resource, T value)
{
    std::pmr::polymorphic_allocator<TypedDefaultSlot<T>> alloc {std::addressof(resource)};
    DefaultSlotBase * slot_p = alloc.template new_object<TypedDefaultSlot<T>>(std::move(value));
    return default_slot_handle_t::adopt(slot_p, DefaultSlotTraits {.m_resource_p = std::addressof(resource)});
}

struct ValueBindingDesc
{
    std::string_view m_names {};
    std::string_view m_description {};
    std::string_view m_value_name {};
    std::string_view m_default_text {};
    void * m_target_p = nullptr;
    value_apply_fn_t m_apply_f = nullptr;
    reset_slot_handle_t m_reset_slot_uh {};
    default_slot_handle_t m_default_slot_uh {};
    CommandOptionKind m_kind = CommandOptionKind::eValue;
    bool m_multi_value = false;
};

template <typename T>
ValueBindingDesc make_binding_desc(
    CommandOptionKind kind,
    std::string_view names,
    std::string_view description,
    std::string_view default_text = {},
    void * target_p = nullptr,
    reset_slot_handle_t reset_slot_uh = {},
    default_slot_handle_t default_slot_uh = {}) noexcept
{
    using ValueType = utils::unwrapped_value_t<T>;
    return ValueBindingDesc {
        .m_names = names,
        .m_description = description,
        .m_value_name = utils::value_traits<ValueType>::type_name(),
        .m_default_text = default_text,
        .m_target_p = target_p,
        .m_apply_f = &apply_bound_value<T>,
        .m_reset_slot_uh = std::move(reset_slot_uh),
        .m_default_slot_uh = std::move(default_slot_uh),
        .m_kind = kind,
        .m_multi_value = utils::is_vector_v<T>,
    };
}

} // namespace lcf::cli::details

LCF_CLI_EXPORT
namespace lcf::cli::utils {

template <>
struct unique_handle_traits<cli::details::RegistryImpl *>
{
    LCF_CLI_API static void destroy(cli::details::RegistryImpl * impl_p) noexcept;
};

} // namespace lcf::cli::utils
