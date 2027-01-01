#pragma once
#include <JuceHeader.h>
#include "MidiMappingsPanel.h"
#include "KeyboardMappingsPanel.h"

/**
 * Slide-in settings panel that hosts device selectors for the master output
 * and the headphone (cue) output, plus per-device volume sliders.
 *
 * Call openSettings() / closeSettings() on the parent (MainComponent) to
 * animate this panel into / out of view.
 */
class SettingsPanel : public juce::Component,
                      private juce::ChangeListener
{
public:
	/**
	 * @param masterManager   The main AudioDeviceManager (from AudioAppComponent).
	 * @param headphoneManager The cue/headphone AudioDeviceManager.
	 * @param onClose          Called when the user presses the × button.
	 * @param masterGainSetter Callback to update master output gain (0-1).
	 * @param headphoneGainSetter Callback to update headphone output gain (0-1).
	 * @param initialMasterGain Initial master gain value (0-1).
	 * @param initialHeadphoneGain Initial headphone gain value (0-1).
	 * @param initialStartAtFirstHotCue Initial state for the start-at-first-hot-cue toggle.
	 * @param startAtFirstHotCueSetter Callback to update the start-at-first-hot-cue setting.
	 */
	SettingsPanel(juce::AudioDeviceManager& masterManager,
	              juce::AudioDeviceManager& headphoneManager,
	              Midi::MidiMapper&         midiMapper,
	              Control::KeyboardController& keyboardController,
	              std::function<void()>     onClose,
	              std::function<void(float)> masterGainSetter,
	              std::function<void(float)> headphoneGainSetter,
	              std::function<void(bool)>  startAtFirstHotCueSetter,
	              std::function<void(bool)>  muteOnCuePreviewSetter,
	              std::function<void(bool)>  useOutputs34Setter,
	              std::function<void(bool)>  testToneSetter,
	              float                      initialMasterGain = 1.0f,
	              float                      initialHeadphoneGain = 1.0f,
	              bool                       initialStartAtFirstHotCue = false,
	              bool                       initialMuteOnCuePreview = true,
	              bool                       initialUseOutputs34 = false);

	~SettingsPanel() override;

	/// Update the headphone warning banner (empty string hides it).
	void setHeadphoneWarning(const juce::String& warningText);

	/// Reflect a headphone gain change made from the main mixer column.
	void setHeadphoneGainDisplay(float gain);

	/// Open the requested tab (0 = General, 1 = Audio, 2 = MIDI, 3 = Keyboard).
	void showTab(int tabIndex);

	/// Optional callbacks for Plan 11 safe-loading toggles.
	std::function<void(bool)> onLockPlayingDeckChanged;
	std::function<void(bool)> onOverviewClickJumpsChanged;

	/// Optional callback for Plan 13 tempo fader direction toggle.
	std::function<void(bool)> onTempoFaderInvertedChanged;

	void paint(juce::Graphics& g) override;
	void resized() override;

private:
	void changeListenerCallback(juce::ChangeBroadcaster* source) override;
	int currentTab = 1;

	std::function<void()> closeCallback;
	std::function<void(float)> masterGainCallback;
	std::function<void(float)> headphoneGainCallback;
	std::function<void(bool)> startAtFirstHotCueCallback;
	std::function<void(bool)> muteOnCuePreviewCallback;
	std::function<void(bool)> useOutputs34Callback;
	std::function<void(bool)> testToneCallback;

	/// References held so we can persist device state when the panel closes.
	juce::AudioDeviceManager& masterManager;
	juce::AudioDeviceManager& headphoneManager;

	juce::TextButton generalTabBtn{ "General" };
	juce::TextButton audioTabBtn{ "Audio" };
	juce::TextButton midiTabBtn{ "MIDI" };
	juce::TextButton keyboardTabBtn{ "Keyboard" };

	juce::Component generalPanel;
	juce::Component audioPanel;
	MidiMappingsPanel midiPanel;
	KeyboardMappingsPanel keyboardPanel;

	juce::Label generalHeaderLabel{ "generalHeaderLabel", "General settings" };
	juce::Label masterLabel;
	juce::Label headphoneLabel;
	juce::Label headphoneWarningLabel;
	juce::Label masterVolLabel{ "masterVolLabel", "Master Volume" };
	juce::Label headphoneVolLabel{ "headphoneVolLabel", "Headphone Volume" };

	juce::AudioDeviceSelectorComponent masterSelector;
	juce::AudioDeviceSelectorComponent headphoneSelector;

	juce::Slider masterVolSlider;
	juce::Slider headphoneVolSlider;
	juce::ToggleButton startAtFirstHotCueToggle{ "Move loaded track playhead to first saved hot cue" };
	juce::ToggleButton muteOnCuePreviewToggle{ "Mute deck on master while CUE is held" };
	juce::ToggleButton lockPlayingDeckToggle{ "Lock playing deck (confirm before loading a new track)" };
	juce::ToggleButton overviewClickJumpsToggle{ "Single click on overview waveform jumps while playing" };
	juce::ToggleButton tempoFaderInvertedToggle{ "Tempo fader down = faster (DJ hardware direction)" };
	juce::Label        interfaceScaleLabel{ "interfaceScaleLabel", "Interface size (%)" };
	juce::Slider       interfaceScaleSlider;
	juce::ToggleButton useOutputs34Toggle{ "Headphones on outputs 3/4 (recommended, shared clock)" };
	juce::TextButton testHeadphonesBtn{ "Test headphones" };

	/// Display labels for slider values (updated in real-time, formatted to 2 decimals).
	juce::Label masterVolDisplayLabel;
	juce::Label headphoneVolDisplayLabel;

	juce::TextButton closeButton{ "X" };

	JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SettingsPanel)
};
