#include <cli/CommandOption.h>

#include "internal/RegistryImpl.h"

#include <memory>
#include <utility>

namespace lcf::cli {

ECommandOptionKind OptionView::getKind() const noexcept
{
    if (not *this) { return ECommandOptionKind::Value; }
    return m_registry_bh->getOptionNode(m_index).m_kind;
}

std::string_view OptionView::getShortName() const noexcept
{
    if (not *this) { return {}; }
    return m_registry_bh->getOptionNode(m_index).getShortName();
}

std::string_view OptionView::getLongName() const noexcept
{
    if (not *this) { return {}; }
    return m_registry_bh->getOptionNode(m_index).getLongName();
}

std::string_view OptionView::getPrimaryName() const noexcept
{
    if (not *this) { return {}; }
    return m_registry_bh->getOptionNode(m_index).getPrimaryName();
}

std::string_view OptionView::getDescription() const noexcept
{
    if (not *this) { return {}; }
    return m_registry_bh->getOptionNode(m_index).m_description;
}

std::string_view OptionView::getValueName() const noexcept
{
    if (not *this) { return {}; }
    return m_registry_bh->getOptionNode(m_index).m_value_name;
}

std::string_view OptionView::getDefaultText() const noexcept
{
    if (not *this) { return {}; }
    return m_registry_bh->getOptionNode(m_index).m_default_text;
}

bool OptionView::isRequired() const noexcept
{ return *this and m_registry_bh->getOptionNode(m_index).m_required; }

bool OptionView::isRestOfLine() const noexcept
{ return *this and m_registry_bh->getOptionNode(m_index).m_rest_of_line; }

bool OptionView::isMultiValue() const noexcept
{ return *this and m_registry_bh->getOptionNode(m_index).m_multi_value; }

CommandOption & CommandOption::setDescription(std::string_view description)
{
    if (*this) { m_registry_bh->getOptionNode(m_index).m_description.assign(description); }
    return *this;
}

CommandOption & CommandOption::setValueName(std::string_view value_name)
{
    if (*this) { m_registry_bh->getOptionNode(m_index).m_value_name.assign(value_name); }
    return *this;
}

CommandOption & CommandOption::setRequired(bool required) noexcept
{
    if (*this) { m_registry_bh->getOptionNode(m_index).m_required = required; }
    return *this;
}

CommandOption & CommandOption::setDefaultText(std::string_view default_text)
{
    if (*this) { m_registry_bh->getOptionNode(m_index).m_default_text.assign(default_text); }
    return *this;
}

CommandOption & CommandOption::setChoices(std::span<const ChoiceSpec> choices)
{
    if (not *this) { return *this; }
    details::OptionNode & opt = m_registry_bh->getOptionNode(m_index);
    std::pmr::memory_resource * resource_p = std::addressof(m_registry_bh->getMemoryResource());
    std::pmr::vector<details::ChoiceEntry> next_choices {resource_p};
    next_choices.reserve(choices.size());
    for (const ChoiceSpec spec : choices) { next_choices.emplace_back(spec.m_value, spec.m_description, resource_p); }
    opt.m_choices.swap(next_choices);
    return *this;
}

CommandOption & CommandOption::setCompleter(completer_fn_t completer)
{
    if (*this) { m_registry_bh->getOptionNode(m_index).m_completer_fn = std::move(completer); }
    return *this;
}

CommandOption & CommandOption::setValidator(validator_fn_t validator)
{
    if (*this) { m_registry_bh->getOptionNode(m_index).m_validator_fn = std::move(validator); }
    return *this;
}

CommandOption & CommandOption::setRestOfLine(bool rest_of_line) noexcept
{
    if (*this) {
        m_registry_bh->getOptionNode(m_index).m_rest_of_line = rest_of_line;
        m_registry_bh->markSpecDirty();
    }
    return *this;
}

ECommandOptionKind CommandOption::getKind() const noexcept
{ return OptionView {*this}.getKind(); }

std::string_view CommandOption::getShortName() const noexcept
{ return OptionView {*this}.getShortName(); }

std::string_view CommandOption::getLongName() const noexcept
{ return OptionView {*this}.getLongName(); }

std::string_view CommandOption::getPrimaryName() const noexcept
{ return OptionView {*this}.getPrimaryName(); }

std::string_view CommandOption::getDescription() const noexcept
{ return OptionView {*this}.getDescription(); }

std::string_view CommandOption::getValueName() const noexcept
{ return OptionView {*this}.getValueName(); }

std::string_view CommandOption::getDefaultText() const noexcept
{ return OptionView {*this}.getDefaultText(); }

bool CommandOption::isRequired() const noexcept
{ return OptionView {*this}.isRequired(); }

bool CommandOption::isRestOfLine() const noexcept
{ return OptionView {*this}.isRestOfLine(); }

bool CommandOption::isMultiValue() const noexcept
{ return OptionView {*this}.isMultiValue(); }

bool CommandOption::isMatched() const noexcept
{ return *this and m_registry_bh->getOptionNode(m_index).m_count > 0u; }

std::size_t CommandOption::getMatchCount() const noexcept
{
    if (not *this) { return 0u; }
    return m_registry_bh->getOptionNode(m_index).m_count;
}

} // namespace lcf::cli
