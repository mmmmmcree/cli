#pragma once

#include <cli/config/defaults.h>
#include <cli/config/macros.h>

#include <memory>
#include <memory_resource>
#include <string>
#include <string_view>

LCF_CLI_EXPORT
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
    constexpr Self & setName(std::string_view name) { m_name.assign(name); return *this; }
    constexpr Self & setDescription(std::string_view description) { m_description.assign(description); return *this; }
    constexpr Self & setHelpFlag(std::string_view names, std::string_view description)
    {
        m_help_flag_names.assign(names);
        m_help_flag_description.assign(description);
        return *this;
    }
    constexpr Self & disableHelpFlag() noexcept
    {
        m_help_flag_names.clear();
        m_help_flag_description.clear();
        return *this;
    }
    constexpr Self & setMemoryResource(std::pmr::memory_resource & resource) noexcept
    {
        m_memory_resource_p = std::addressof(resource);
        return *this;
    }
    constexpr Self & clearMemoryResource() noexcept
    {
        m_memory_resource_p = nullptr;
        return *this;
    }
public:
    constexpr std::string_view getName() const noexcept { return m_name; }
    constexpr std::string_view getDescription() const noexcept { return m_description; }
    constexpr std::string_view getHelpFlagNames() const noexcept { return m_help_flag_names; }
    constexpr std::string_view getHelpFlagDescription() const noexcept { return m_help_flag_description; }
    constexpr std::pmr::memory_resource & getMemoryResource() const noexcept
    {
        if (m_memory_resource_p != nullptr) { return *m_memory_resource_p; }
        return *std::pmr::get_default_resource();
    }
private:
    std::string m_name {};
    std::string m_description {};
    std::string m_help_flag_names {config::k_default_help_flag_names};
    std::string m_help_flag_description {config::k_default_help_flag_description};
    std::pmr::memory_resource * m_memory_resource_p = nullptr;
};

} // namespace lcf::cli
