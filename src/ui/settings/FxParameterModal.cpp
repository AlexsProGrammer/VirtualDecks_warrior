
#include "../../utilities/UIConstants.h"
#include "FxParameterModal.h"

namespace
{
	constexpr int kRowHeight     = 26;
	constexpr int kHeaderHeight  = 24;
	constexpr int kFooterHeight  = 28;
	constexpr int kPadding       = 8;

	double parseParamText(const juce::String& raw, const FxParameter& p)
	{
		const auto trimmed = raw.trim().toUpperCase();
		if (p.format == FxParamFormat::Beats)
		{
			for (int i = 0; i <= 6; ++i)
			{
				if (trimmed == FxParameter::beatDivisionLabel(i))
					return (double) i;
			}
			return juce::jlimit(p.minValue, p.maxValue, trimmed.getDoubleValue());
		}

		// Strip common trailing units before parsing
		juce::String numPart = trimmed;
		if (numPart.endsWith("%"))
			return juce::jlimit(p.minValue, p.maxValue, numPart.dropLastCharacters(1).trim().getDoubleValue() / 100.0);
		if (numPart.endsWith("KHZ"))
			return juce::jlimit(p.minValue, p.maxValue, numPart.dropLastCharacters(3).trim().getDoubleValue() * 1000.0);
		if (numPart.endsWith("HZ"))
			return juce::jlimit(p.minValue, p.maxValue, numPart.dropLastCharacters(2).trim().getDoubleValue());
		if (numPart.endsWith("MS"))
			return juce::jlimit(p.minValue, p.maxValue, numPart.dropLastCharacters(2).trim().getDoubleValue());
		if (numPart.endsWith("S"))
			return juce::jlimit(p.minValue, p.maxValue, numPart.dropLastCharacters(1).trim().getDoubleValue());

		const double parsed = numPart.getDoubleValue();
		if (p.format == FxParamFormat::Percent && parsed > p.maxValue && parsed <= 100.0)
			return juce::jlimit(p.minValue, p.maxValue, parsed / 100.0);
		return juce::jlimit(p.minValue, p.maxValue, parsed);
	}
}

FxParameterModal::FxParameterModal(FxProcessor& processor,
                                   juce::Colour theme,
                                   SaveCallback onSave)
	: fx(processor), themeColour(theme), saveCallback(std::move(onSave))
{
	titleLabel.setText(fx.getName(), juce::dontSendNotification);
	titleLabel.setFont(juce::Font(juce::FontOptions(13.0f)).boldened());
	titleLabel.setColour(juce::Label::textColourId, themeColour);
	titleLabel.setJustificationType(juce::Justification::centredLeft);
	addAndMakeVisible(titleLabel);

	bypassToggle.setToggleState(fx.isBypassed(), juce::dontSendNotification);
	bypassToggle.setColour(juce::ToggleButton::textColourId, juce::Colours::white);
	bypassToggle.onClick = [this]
	{
		fx.setBypassed(bypassToggle.getToggleState());
		triggerAutoSave();
	};
	addAndMakeVisible(bypassToggle);

	resetButton.setColour(juce::TextButton::buttonColourId, juce::Colour::fromRGBA(40, 40, 40, 255));
	resetButton.setColour(juce::TextButton::textColourOffId, juce::Colours::white);
	resetButton.onClick = [this]
	{
		fx.resetParameters();
		for (size_t i = 0; i < rows.size() && i < fx.getParameters().size(); ++i)
		{
			const auto& p = fx.getParameters()[i];
			rows[i].slider->setValue(p.defaultValue, juce::dontSendNotification);
			rows[i].valueLabel->setText(p.formatValue(p.defaultValue), juce::dontSendNotification);
		}
		triggerAutoSave();
	};
	addAndMakeVisible(resetButton);

	buildControls();
	setSize(getPreferredWidth(), getPreferredHeight());
}

void FxParameterModal::triggerAutoSave()
{
	if (saveCallback) saveCallback();
}

void FxParameterModal::buildControls()
{
	auto& params = fx.getParameters();
	rows.reserve(params.size());

	for (size_t i = 0; i < params.size(); ++i)
	{
		auto& p = params[i];
		Row r;

		r.label = std::make_unique<juce::Label>(juce::String(), p.name);
		r.label->setFont(juce::Font(juce::FontOptions(11.0f)));
		r.label->setColour(juce::Label::textColourId, juce::Colours::white);
		addAndMakeVisible(*r.label);

		r.slider = std::make_unique<juce::Slider>(juce::Slider::LinearHorizontal,
		                                          juce::Slider::NoTextBox);
		r.slider->setRange(p.minValue, p.maxValue, p.format == FxParamFormat::Beats ? 1.0 : 0.0);
		r.slider->setValue(p.get(), juce::dontSendNotification);
		r.slider->setDoubleClickReturnValue(true, p.defaultValue);
		r.slider->setColour(juce::Slider::backgroundColourId, UI::bgCard);
		r.slider->setColour(juce::Slider::trackColourId, themeColour.withAlpha(0.7f));
		r.slider->setColour(juce::Slider::thumbColourId, themeColour);

		r.valueLabel = std::make_unique<juce::Label>(juce::String(), p.formatValue(p.get()));
		r.valueLabel->setFont(juce::Font(juce::FontOptions(10.0f)));
		r.valueLabel->setColour(juce::Label::textColourId, juce::Colours::lightgrey);
		r.valueLabel->setColour(juce::Label::textWhenEditingColourId, juce::Colours::white);
		r.valueLabel->setColour(juce::Label::backgroundWhenEditingColourId, UI::bgCard);
		r.valueLabel->setJustificationType(juce::Justification::centredRight);
		r.valueLabel->setEditable(true, false, false);
		addAndMakeVisible(*r.valueLabel);

		// Capture parameter index directly (no name comparisons).
		r.slider->onValueChange = [this, i]
		{
			auto& ps = fx.getParameters();
			if (i >= ps.size() || i >= rows.size()) return;
			ps[i].set(rows[i].slider->getValue());
			rows[i].valueLabel->setText(ps[i].formatValue(ps[i].get()), juce::dontSendNotification);
			triggerAutoSave();
		};

		r.valueLabel->onTextChange = [this, i]
		{
			auto& ps = fx.getParameters();
			if (i >= ps.size() || i >= rows.size()) return;
			const double newVal = parseParamText(rows[i].valueLabel->getText(), ps[i]);
			ps[i].set(newVal);
			rows[i].slider->setValue(ps[i].get(), juce::dontSendNotification);
			rows[i].valueLabel->setText(ps[i].formatValue(ps[i].get()), juce::dontSendNotification);
			triggerAutoSave();
		};

		addAndMakeVisible(*r.slider);
		rows.push_back(std::move(r));
	}
}

int FxParameterModal::getPreferredHeight() const noexcept
{
	return kHeaderHeight + (int) rows.size() * kRowHeight + kFooterHeight + kPadding * 3;
}

void FxParameterModal::paint(juce::Graphics& g)
{
	g.fillAll(UI::bgElevated.withAlpha(0.94f));
	g.setColour(themeColour.withAlpha(0.6f));
	g.drawRect(getLocalBounds(), 1);
}

void FxParameterModal::resized()
{
	auto area = getLocalBounds().reduced(kPadding);

	auto header = area.removeFromTop(kHeaderHeight);
	titleLabel.setBounds(header.removeFromLeft(header.getWidth() / 2));
	bypassToggle.setBounds(header);

	area.removeFromTop(kPadding);

	for (auto& r : rows)
	{
		auto row = area.removeFromTop(kRowHeight);
		r.label->setBounds(row.removeFromLeft(64));
		r.valueLabel->setBounds(row.removeFromRight(58));
		r.slider->setBounds(row);
	}

	area.removeFromTop(kPadding);
	auto footer = area.removeFromBottom(kFooterHeight);
	resetButton.setBounds(footer);
}
