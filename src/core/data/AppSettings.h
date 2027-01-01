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

	// ── Plan 11 settings ──────────────────────────────────────────────────────

	/**
	 * Load whether loading onto a playing deck asks for confirmation (Plan 11, H34).
	 * Defaults to true.
	 */
	bool loadLockPlayingDeck();

	/**
	 * Save whether loading onto a playing deck asks for confirmation.
	 */
	void saveLockPlayingDeck(bool lock);

	/**
	 * Load whether a single click on the overview waveform jumps while playing (Plan 11, H34).
	 * Defaults to false (drag or Ctrl+click jumps).
	 */
	bool loadOverviewClickJumpsWhilePlaying();

	/**
	 * Save whether a single click on the overview waveform jumps while playing.
	 */
	void saveOverviewClickJumpsWhilePlaying(bool jump);

	/**
	 * Load saved library table sort column ID (0 = unsorted).
	 */
	int loadLibrarySortColumn();

	/**
	 * Save library table sort column ID.
	 */
	void saveLibrarySortColumn(int columnId);

	/**
	 * Load saved library table sort direction.
	 */
	bool loadLibrarySortForwards();

	/**
	 * Save library table sort direction.
	 */
	void saveLibrarySortForwards(bool forwards);

	/**
	 * Load saved library search scope (false = current folder, true = everywhere).
	 */
	bool loadLibrarySearchScopeAll();

	/**
	 * Save library search scope.
	 */
	void saveLibrarySearchScopeAll(bool searchAll);

	/**
	 * Save a deck's queued track identities/URLs to settings XML (Plan 11, step 2).
	 */
	void saveQueueState(int deckIndex, const juce::StringArray& trackIdentities,
	                    const juce::StringArray& trackUrls,
	                    const juce::StringArray& trackTitles,
	                    const juce::Array<double>& trackLengths,
	                    const juce::StringArray& trackHashes,
	                    const juce::Array<double>& trackBpms);

	/**
	 * Load saved queue state for a deck. Returns number of entries loaded.
	 */
	int loadQueueState(int deckIndex, juce::StringArray& trackIdentities,
	                   juce::StringArray& trackUrls,
	                   juce::StringArray& trackTitles,
	                   juce::Array<double>& trackLengths,
	                   juce::StringArray& trackHashes,
	                   juce::Array<double>& trackBpms);

	// ── Plan 13 settings ──────────────────────────────────────────────────────

	/**
	 * Load per-deck tempo slider range in percent (6, 10, 16, or 50). Default 10.
	 */
	int loadTempoRangePercent(int deckIndex);

	/**
	 * Save per-deck tempo slider range in percent (6, 10, 16, or 50).
	 */
	void saveTempoRangePercent(int deckIndex, int percent);

	/**
	 * Load whether moving the tempo fader down increases tempo (DJ hardware convention).
	 * Defaults to true.
	 */
	bool loadTempoFaderInverted();

	/**
	 * Save whether moving the tempo fader down increases tempo.
	 */
	void saveTempoFaderInverted(bool inverted);

	/**
	 * Load UI scale factor in percent (80..150). Defaults to 100.
	 */
	int loadInterfaceScalePercent();

	/**
	 * Save UI scale factor in percent (80..150).
	 */
	void saveInterfaceScalePercent(int percent);

	/**
	 * Load persisted active deck sub-panel tab (0=Effects, 1=Beat jump, 2=Grid).
	 */
	int loadDeckActiveTab(int deckIndex);

	/**
	 * Save persisted active deck sub-panel tab (0=Effects, 1=Beat jump, 2=Grid).
	 */
	void saveDeckActiveTab(int deckIndex, int tabIndex);

	/**
	 * Load whether the deck's primary large readout shows remaining time (true) or elapsed (false).
	 */
	bool loadDeckShowRemainingTime(int deckIndex);

	/**
	 * Save whether the deck's primary large readout shows remaining time.
	 */
	void saveDeckShowRemainingTime(int deckIndex, bool showRemaining);

	/**
	 * Immediately write any pending debounced settings changes to disk (Plan 10, M11).
	 * Safe to call during shutdown.
	 */
	void flushPendingSave();
} // namespace AppSettings
