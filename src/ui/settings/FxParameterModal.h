
#pragma once
#include <JuceHeader.h>
#include <functional>
#include "../../core/effects/FxProcessor.h"

/**
 * Small popup component shown inside a juce::CallOutBox to edit the live
 * parameters of an FxProcessor.
 *
 * The modal binds directly to a single FxProcessor instance (lifetime owned
 * by FxChain, which outlives the modal) and:
 *  - Renders one slider per parameter with formatted value (percent, ms, s, beats, Hz)
 *  - Double-click on a slider resets that parameter to its default
 *  - Click on the value label to type a value directly
 *  - Exposes a Bypass toggle and a Reset-to-defaults button
 *  - Auto-saves via SaveCallback on every change (no separate Save button)
 */
class FxParameterModal : public juce::Component
{
public:
	using SaveCallback = std::function<void()>;

	FxParameterModal(FxProcessor& processor,
	                 juce::Colour theme,
	                 SaveCallback onSave);

	void paint(juce::Graphics& g) override;
	void resized() override;

	int getPreferredHeight() const noexcept;
	int getPreferredWidth()  const noexcept { return 250; }

private:
	void buildControls();
	void triggerAutoSave();

	FxProcessor& fx;
	juce::Colour themeColour;
	SaveCallback saveCallback;

	juce::Label titleLabel;
	juce::ToggleButton bypassToggle { "Bypass" };
	juce::TextButton   resetButton  { "RESET" };

	struct Row
	{
		std::unique_ptr<juce::Label>  label;
		std::unique_ptr<juce::Slider> slider;
		std::unique_ptr<juce::Label>  valueLabel;
	};
	std::vector<Row> rows;

	JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(FxParameterModal)
};
