#pragma once

#include <cli/declarations/concepts.h>
#include <cli/declarations/enums.h>
#include <cli/declarations/structs.h>
#include <cli/export.h>
#include <cli/utils/value_traits.h>

#include <concepts>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <functional>
#include <limits>
#include <memory>
#include <memory_resource>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace lcf::cli::details {

inline constexpr std::uint32_t k_invalid_node_index = std::numeric_limits<std::uint32_t>::max();

using validator_fn_t = std::function<std::expected<void, std::string>(std::string_view)>;
using completer_fn_t = std::function<void(std::string_view prefix, std::vector<CompletionCandidate> & out)>;
using void_callback_t = std::function<void()>;
using fallible_callback_t = std::function<std::expected<void, std::string>()>;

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

using raw_validator_fn_t = bool (*)(const void * option_node_p, std::string_view raw_value, ParseError & out_error);
using value_apply_fn_t = std::expected<void, ParseError> (*)(
    void * target_p,
    std::string_view raw_value,
    bool first_match,
    const void * option_node_p,
    raw_validator_fn_t validate_p);

template <typename T>
std::expected<void, ParseError> apply_bound_value(
    void * target_p,
    std::string_view raw_value,
    bool first_match,
    const void * option_node_p,
    raw_validator_fn_t validate_p)
{
    using ValueType = unwrapped_value_t<T>;
    auto parsed = ValueTraits<ValueType>::parse(raw_value);
    if (not parsed) {
        return std::unexpected(ParseError {.m_code = parsed.error()});
    }
    ParseError validation_error {};
    if (validate_p != nullptr and not validate_p(option_node_p, raw_value, validation_error)) {
        return std::unexpected(std::move(validation_error));
    }
    auto & target = *static_cast<T *>(target_p);
    if constexpr (is_vector_v<T>) {
        if (first_match) { target.clear(); }
        target.push_back(std::move(*parsed));
    } else {
        target = std::move(*parsed);
    }
    return {};
}

template <typename T>
ResetSlotBase * allocate_reset_slot(std::pmr::memory_resource & resource, T & target)
{
    if constexpr (std::copyable<T>) {
        std::pmr::polymorphic_allocator<TypedResetSlot<T>> alloc {std::addressof(resource)};
        return alloc.template new_object<TypedResetSlot<T>>(target);
    } else {
        return nullptr;
    }
}

struct ValueBindingDesc
{
    std::string_view m_names {};
    std::string_view m_description {};
    std::string_view m_value_name {};
    std::string_view m_default_text {};
    void * m_target_p = nullptr;
    value_apply_fn_t m_apply_fn_p = nullptr;
    ResetSlotBase * m_reset_slot_p = nullptr;
    CommandOptionKind m_kind = CommandOptionKind::eValue;
    bool m_multi_value = false;
};

struct ChoiceEntry
{
    explicit ChoiceEntry(std::pmr::memory_resource * resource_p) noexcept :
        m_value(resource_p), m_description(resource_p) {}
    ChoiceEntry(std::string_view value, std::string_view description, std::pmr::memory_resource * resource_p) :
        m_value(value, resource_p), m_description(description, resource_p) {}

    std::pmr::string m_value;
    std::pmr::string m_description;
};

struct OptionNode
{
    explicit OptionNode(std::pmr::memory_resource * resource_p) noexcept :
        m_resource_p(resource_p),
        m_names(resource_p),
        m_description(resource_p),
        m_value_name(resource_p),
        m_default_text(resource_p),
        m_choices(resource_p) {}

    ~OptionNode() noexcept
    {
        if (m_reset_slot_p != nullptr and m_resource_p != nullptr) {
            m_reset_slot_p->destroy(*m_resource_p);
            m_reset_slot_p = nullptr;
        }
    }

    OptionNode(const OptionNode &) = delete;
    OptionNode & operator=(const OptionNode &) = delete;

    OptionNode(OptionNode && other) noexcept :
        m_resource_p(other.m_resource_p),
        m_names(std::move(other.m_names)),
        m_description(std::move(other.m_description)),
        m_value_name(std::move(other.m_value_name)),
        m_default_text(std::move(other.m_default_text)),
        m_choices(std::move(other.m_choices)),
        m_target_p(std::exchange(other.m_target_p, nullptr)),
        m_apply_fn_p(std::exchange(other.m_apply_fn_p, nullptr)),
        m_reset_slot_p(std::exchange(other.m_reset_slot_p, nullptr)),
        m_validator_fn(std::move(other.m_validator_fn)),
        m_completer_fn(std::move(other.m_completer_fn)),
        m_count(other.m_count),
        m_kind(other.m_kind),
        m_required(other.m_required),
        m_rest_of_line(other.m_rest_of_line),
        m_multi_value(other.m_multi_value) {}

    LCF_CLI_API std::string_view getShortName() const noexcept;
    LCF_CLI_API std::string_view getLongName() const noexcept;
    LCF_CLI_API std::string_view getPrimaryName() const noexcept;
    LCF_CLI_API bool matchesName(std::string_view name) const noexcept;
    LCF_CLI_API void reset();
    LCF_CLI_API void applyFlag() noexcept;
    LCF_CLI_API std::expected<void, ParseError> applyValue(std::string_view raw_value);
    LCF_CLI_API void collectCompletions(
        std::string_view prefix,
        std::size_t replace_begin,
        std::size_t replace_end,
        CompletionKind kind,
        std::vector<CompletionCandidate> & out) const;

    std::pmr::memory_resource * m_resource_p = nullptr;
    std::pmr::vector<std::pmr::string> m_names;
    std::pmr::string m_description;
    std::pmr::string m_value_name;
    std::pmr::string m_default_text;
    std::pmr::vector<ChoiceEntry> m_choices;
    void * m_target_p = nullptr;
    value_apply_fn_t m_apply_fn_p = nullptr;
    ResetSlotBase * m_reset_slot_p = nullptr;
    validator_fn_t m_validator_fn {};
    completer_fn_t m_completer_fn {};
    std::size_t m_count = 0;
    CommandOptionKind m_kind = CommandOptionKind::eValue;
    bool m_required = false;
    bool m_rest_of_line = false;
    bool m_multi_value = false;
};

struct CommandNode
{
    explicit CommandNode(std::pmr::memory_resource * resource_p) noexcept :
        m_name(resource_p),
        m_description(resource_p),
        m_aliases(resource_p),
        m_subcommands(resource_p),
        m_options(resource_p),
        m_positionals(resource_p),
        m_help_flag_names(resource_p),
        m_help_flag_description(resource_p) {}

    CommandNode(const CommandNode &) = delete;
    CommandNode & operator=(const CommandNode &) = delete;
    CommandNode(CommandNode &&) noexcept = default;

    std::pmr::string m_name;
    std::pmr::string m_description;
    std::pmr::vector<std::pmr::string> m_aliases;
    std::pmr::vector<std::uint32_t> m_subcommands;
    std::pmr::vector<std::uint32_t> m_options;
    std::pmr::vector<std::uint32_t> m_positionals;
    std::pmr::vector<std::pmr::string> m_help_flag_names;
    std::pmr::string m_help_flag_description;
    fallible_callback_t m_callback {};
    std::uint32_t m_parent_index = k_invalid_node_index;
    bool m_require_subcommand = false;
    bool m_matched = false;
};

} // namespace lcf::cli::details
