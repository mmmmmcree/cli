#pragma once

#include <cli/config/macros.h>
#include <cli/declarations/concepts.h>
#include <cli/details/binding.h>
#include <cli/utils/value_traits.h>

#include <concepts>
#include <optional>
#include <span>
#include <string>
#include <typeinfo>
#include <utility>
#include <vector>

LCF_CLI_EXPORT
namespace lcf::cli::details {

template <typename T>
concept default_slot_copyable_c = std::copy_constructible<T>
    and (not utils::is_vector_v<T> or std::copy_constructible<utils::unwrapped_value_t<T>>);

template <typename T>
struct ValueParser
{
    static std::optional<T> parse(std::span<const std::string>) noexcept { return std::nullopt; }
};

template <typename T>
requires value_parsable_c<T> and (not utils::is_vector_v<T>) and (not utils::is_optional_v<T>)
struct ValueParser<T>
{
    static std::optional<T> parse(std::span<const std::string> raw_values)
    {
        if (raw_values.empty()) { return std::nullopt; }
        auto parsed = utils::value_traits<T>::parse(raw_values.back());
        if (not parsed) { return std::nullopt; }
        return std::move(*parsed);
    }
};

template <value_parsable_c Inner>
struct ValueParser<std::optional<Inner>>
{
    static std::optional<std::optional<Inner>> parse(std::span<const std::string> raw_values)
    {
        if (raw_values.empty()) { return std::nullopt; }
        auto parsed = utils::value_traits<Inner>::parse(raw_values.back());
        if (not parsed) { return std::nullopt; }
        return std::optional<Inner> {std::move(*parsed)};
    }
};

template <value_parsable_c Elem, typename Alloc>
struct ValueParser<std::vector<Elem, Alloc>>
{
    static std::optional<std::vector<Elem, Alloc>> parse(std::span<const std::string> raw_values)
    {
        if (raw_values.empty()) { return std::nullopt; }
        std::vector<Elem, Alloc> values {};
        values.reserve(raw_values.size());
        for (const std::string & raw : raw_values) {
            auto parsed = utils::value_traits<Elem>::parse(raw);
            if (not parsed) { return std::nullopt; }
            values.push_back(std::move(*parsed));
        }
        return values;
    }
};

template <typename T>
std::optional<T> read_default_value(const DefaultSlotBase *) noexcept { return std::nullopt; }

template <default_slot_copyable_c T>
std::optional<T> read_default_value(const DefaultSlotBase * slot_p)
{
    if (slot_p == nullptr) { return std::nullopt; }
    const void * value_p = slot_p->getValuePtr(typeid(T));
    if (value_p == nullptr) { return std::nullopt; }
    return *static_cast<const T *>(value_p);
}

template <typename T>
std::vector<T> read_default_values(const DefaultSlotBase *) noexcept { return {}; }

template <default_slot_copyable_c T>
std::vector<T> read_default_values(const DefaultSlotBase * slot_p)
{
    if (slot_p == nullptr) { return {}; }
    if (const void * vec_p = slot_p->getValuePtr(typeid(std::vector<T>)); vec_p != nullptr) {
        return *static_cast<const std::vector<T> *>(vec_p);
    }
    const void * val_p = slot_p->getValuePtr(typeid(T));
    if (val_p == nullptr) { return {}; }
    std::vector<T> values {};
    values.push_back(*static_cast<const T *>(val_p));
    return values;
}

} // namespace lcf::cli::details
