#include <cli/CommandOption.h>
#include <cli/CommandRegistry.h>

#include <utility>

namespace lcf::cli {

CommandOption & CommandOption::setDescription(std::string_view description)
{
    if (*this) { m_registry_p->getOptionNode(m_index).m_description.assign(description); }
    return *this;
}

CommandOption & CommandOption::setValueName(std::string_view value_name)
{
    if (*this) { m_registry_p->getOptionNode(m_index).m_value_name.assign(value_name); }
    return *this;
}

CommandOption & CommandOption::setRequired(bool required) noexcept
{
    if (*this) { m_registry_p->getOptionNode(m_index).m_required = required; }
    return *this;
}

CommandOption & CommandOption::setDefaultText(std::string_view default_text)
{
    if (*this) { m_registry_p->getOptionNode(m_index).m_default_text.assign(default_text); }
    return *this;
}

CommandOption & CommandOption::setChoices(std::span<const ChoiceSpec> choices)
{
    if (not *this) { return *this; }
    details::OptionNode & opt = m_registry_p->getOptionNode(m_index);
    opt.m_choices.clear();
    opt.m_choices.reserve(choices.size());
    for (const ChoiceSpec spec : choices) {
        opt.m_choices.emplace_back(spec.m_value, spec.m_description, &m_registry_p->getMemoryResource());
    }
    return *this;
}

void CommandOption::clearChoices() noexcept
{
    if (*this) { m_registry_p->getOptionNode(m_index).m_choices.clear(); }
}

void CommandOption::appendChoice(ChoiceSpec spec)
{
    if (*this) {
        m_registry_p->getOptionNode(m_index).m_choices.emplace_back(
            spec.m_value, spec.m_description, &m_registry_p->getMemoryResource());
    }
}

CommandOption & CommandOption::setCompleter(completer_fn_t completer)
{
    if (*this) { m_registry_p->getOptionNode(m_index).m_completer_fn = std::move(completer); }
    return *this;
}

CommandOption & CommandOption::setValidator(validator_fn_t validator)
{
    if (*this) { m_registry_p->getOptionNode(m_index).m_validator_fn = std::move(validator); }
    return *this;
}

CommandOption & CommandOption::setRestOfLine(bool rest_of_line) noexcept
{
    if (*this) {
        m_registry_p->getOptionNode(m_index).m_rest_of_line = rest_of_line;
        m_registry_p->markSpecDirty();
    }
    return *this;
}

CommandOptionKind CommandOption::getKind() const noexcept
{
    if (not *this) { return CommandOptionKind::eValue; }
    return m_registry_p->getOptionNode(m_index).m_kind;
}

std::string_view CommandOption::getShortName() const noexcept
{
    if (not *this) { return {}; }
    return m_registry_p->getOptionNode(m_index).getShortName();
}

std::string_view CommandOption::getLongName() const noexcept
{
    if (not *this) { return {}; }
    return m_registry_p->getOptionNode(m_index).getLongName();
}

std::string_view CommandOption::getPrimaryName() const noexcept
{
    if (not *this) { return {}; }
    return m_registry_p->getOptionNode(m_index).getPrimaryName();
}

std::string_view CommandOption::getDescription() const noexcept
{
    if (not *this) { return {}; }
    return m_registry_p->getOptionNode(m_index).m_description;
}

std::string_view CommandOption::getValueName() const noexcept
{
    if (not *this) { return {}; }
    return m_registry_p->getOptionNode(m_index).m_value_name;
}

std::string_view CommandOption::getDefaultText() const noexcept
{
    if (not *this) { return {}; }
    return m_registry_p->getOptionNode(m_index).m_default_text;
}

bool CommandOption::isRequired() const noexcept
{
    return *this and m_registry_p->getOptionNode(m_index).m_required;
}

bool CommandOption::isRestOfLine() const noexcept
{
    return *this and m_registry_p->getOptionNode(m_index).m_rest_of_line;
}

bool CommandOption::isMultiValue() const noexcept
{
    return *this and m_registry_p->getOptionNode(m_index).m_multi_value;
}

bool CommandOption::isMatched() const noexcept
{
    return *this and m_registry_p->getOptionNode(m_index).m_count > 0u;
}

std::size_t CommandOption::getCount() const noexcept
{
    if (not *this) { return 0u; }
    return m_registry_p->getOptionNode(m_index).m_count;
}

} // namespace lcf::cli
