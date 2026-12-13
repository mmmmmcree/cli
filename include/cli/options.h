#pragma once

#include <cli/config/defaults.h>

#include <memory>
#include <memory_resource>
#include <string>
#include <string_view>

namespace lcf::cli {

class RegistryOptions
{
    using Self = RegistryOptions;
public:
    constexpr ~RegistryOptions() noexcept = default;
    constexpr RegistryOptions() noexcept = default;
    constexpr RegistryOptions(const RegistryOptions &) = default;
    constexpr RegistryOptions(RegistryOptions &&) noexcept = default;
    constexpr RegistryOptions & operator=(const RegistryOptions &) = default;
    constexpr RegistryOptions & operator=(RegistryOptions &&) noexcept = default;
public:
    Self & setName(std::string_view name) { m_name.assign(name); return *this; }
    Self & setDescription(std::string_view description) { m_description.assign(description); return *this; }
    Self & setHelpFlag(std::string_view names, std::string_view description)
    {
        m_help_flag_names.assign(names);
        m_help_flag_description.assign(description);
        return *this;
    }
    Self & disableHelpFlag() noexcept
    {
        m_help_flag_names.clear();
        m_help_flag_description.clear();
        return *this;
    }
    Self & setMemoryResource(std::pmr::memory_resource & resource) noexcept
    {
        m_memory_resource_p = std::addressof(resource);
        return *this;
    }
public:
    std::string_view getName() const noexcept { return m_name; }
    std::string_view getDescription() const noexcept { return m_description; }
    std::string_view getHelpFlagNames() const noexcept { return m_help_flag_names; }
    std::string_view getHelpFlagDescription() const noexcept { return m_help_flag_description; }
    std::pmr::memory_resource & getMemoryResource() const noexcept
    {
        return m_memory_resource_p ? *m_memory_resource_p : *std::pmr::get_default_resource();
    }
private:
    std::string m_name {};
    std::string m_description {};
    std::string m_help_flag_names {config::k_default_help_flag_names};
    std::string m_help_flag_description {config::k_default_help_flag_description};
    std::pmr::memory_resource * m_memory_resource_p = nullptr;
};

} // namespace lcf::cli
