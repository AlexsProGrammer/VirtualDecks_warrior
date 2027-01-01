#pragma once
#include <JuceHeader.h>

/**
 * Thin namespace for persisting application settings (other than the main
 * JUCE AudioDeviceManager state) to ~/.otodecks/AppSettings.xml.
 */
namespace AppSettings
{
	/// Returns the on-disk path for the settings XML file.
	juce::File getSettingsFile();

	/**
	 * Load and return the serialised AudioDeviceManager state for the
	 * headphone (cue) output device. Returns nullptr if the file does not
	 * exist or contains no headphone state.
	 */
	std::unique_ptr<juce::XmlElement> loadHeadphoneDeviceState();

	/**
	 * Persist the headphone device manager state. Pass nullptr to remove
	 * any previously stored state.
	 */
	void saveHeadphoneDeviceState(const juce::XmlElement* state);

	/**
	 * Load and return the serialised AudioDeviceManager state for the
	 * master output device. Returns nullptr if the file does not exist or
	 * contains no master device state.
	 */
	std::unique_ptr<juce::XmlElement> loadMasterDeviceState();

	/**
	 * Persist the master device manager state. Pass nullptr to remove any
	 * previously stored state.
	 */
	void saveMasterDeviceState(const juce::XmlElement* state);

	/**
	 * Load whether playback should start at the first saved hot cue.
	 * Returns false if not found.
	 */
	bool loadStartAtFirstHotCue();

	/**
	 * Save whether playback should start at the first saved hot cue.
	 */
	void saveStartAtFirstHotCue(bool value);

	/**
	 * Load the master output gain from persisted settings.
	 * Returns 1.0f if not found or invalid.
	 */
	float loadMasterGain();

	/**
	 * Save the master output gain to persisted settings.
	 */
	void saveMasterGain(float gain);

	/**
	 * Load the headphone output gain from persisted settings.
	 * Returns 1.0f if not found or invalid.
	 */
	float loadHeadphoneGain();

	/**
	 * Load the previously selected MIDI input device identifier.
	 */
	juce::String loadMidiDeviceId();

	/**
	 * Save the selected MIDI input device identifier.
	 */
	void saveMidiDeviceId(const juce::String& deviceId);

	/**
	 * Load the previously selected MIDI input device name (fallback for reconnect).
	 */
	juce::String loadMidiDeviceName();

	/**
	 * Save the selected MIDI input device name.
	 */
	void saveMidiDeviceName(const juce::String& deviceName);

	/**
	 * Load the previously selected MIDI output device identifier.
	 */
	juce::String loadMidiOutputDeviceId();

	/**
	 * Save the selected MIDI output device identifier.
	 */
	void saveMidiOutputDeviceId(const juce::String& deviceId);

	/**
	 * Load the previously selected MIDI output device name (fallback for reconnect).
	 */
	juce::String loadMidiOutputDeviceName();

	/**
	 * Save the selected MIDI output device name.
	 */
	void saveMidiOutputDeviceName(const juce::String& deviceName);

	/**
	 * Save the headphone output gain to persisted settings.
	 */
	void saveHeadphoneGain(float gain);

	/**
	 * Load the crossfader curve index (0 = Smooth, 1 = Linear, 2 = Cut).
	 * Returns 0 if not found or invalid.
	 */
	int loadCrossfaderCurve();

	/**
	 * Save the crossfader curve index (0 = Smooth, 1 = Linear, 2 = Cut).
	 */
	void saveCrossfaderCurve(int curveIndex);

	/**
	 * Load the cue/master headphone mix (0.0 = cue only, 1.0 = master only).
	 */
	float loadCueMasterMix();

	/**
	 * Save the cue/master headphone mix.
	 */
	void saveCueMasterMix(float mix);

	/**
	 * Load whether holding transport CUE mutes that deck on the master output.
	 * Defaults to true.
	 */
	bool loadMuteMasterOnCuePreview();

	/**
	 * Save whether holding transport CUE mutes that deck on the master output.
	 */
	void saveMuteMasterOnCuePreview(bool mute);

	/**
	 * Load whether headphones should use outputs 3/4 of the master audio interface.
	 */
	bool loadUseOutputs34ForHeadphones();

	/**
	 * Save whether headphones should use outputs 3/4 of the master audio interface.
	 */
	void saveUseOutputs34ForHeadphones(bool use);

	/**
	 * Immediately write any pending debounced settings changes to disk (Plan 10, M11).
	 * Safe to call during shutdown.
	 */
	void flushPendingSave();
} // namespace AppSettings
