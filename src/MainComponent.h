#pragma once

#include <JuceHeader.h>
#include "core/audio/DJAudioPlayer.h"
#include "core/audio/AudioEngine.h"
#include "ui/decks/DeckGUI.h"
#include "core/data/Library.h"
#include "ui/settings/CustomLookAndFeel.h"
#include "core/analysis/BeatSyncManager.h"
#include "core/midi/MidiMapper.h"
#include "core/data/MidiMappings.h"
#include "ui/decks/DeckLibrarySidebar.h"
#include "utilities/CueAudioCallback.h"
#include "core/data/AppSettings.h"
#include "ui/settings/SettingsPanel.h"
#include "core/control/ActionDispatcher.h"
#include "core/control/KeyboardController.h"
#include <unordered_set>

struct MidiFeedbackState
{
    bool playing[2] = { false, false };
    bool cueActive[2] = { false, false };
    bool beatFxOn[2] = { false, false };
    bool loopActive[2] = { false, false };
    bool quantizePending[2] = { false, false };
    bool endNear[2] = { false, false };
    bool sync[2] = { false, false };
    bool master[2] = { false, false };
    bool hotCues[2][6] = { { false, false, false, false, false, false }, { false, false, false, false, false, false } };
    int  vuValue[2] = { -1, -1 };
};

//==============================================================================
/*
	This component lives inside our window, and this is where you should put all
	your controls and content.
*/
class MainComponent : public juce::AudioAppComponent,
                      public juce::Slider::Listener,
                      public juce::Timer,
                      public juce::DragAndDropContainer
{
public:
	//==============================================================================

	/**
		* Class Constructor for MainComponent, initializes member variables and configures component details.
	*/
	MainComponent();

	/**
		* Class Destructor for MainComponent, initializes member variables and configures component details.
	*/
	~MainComponent() override;

	//==============================================================================

	/// Release any held keyboard actions (e.g. CUE preview, nudge) when focus is lost.
	void focusLost(FocusChangeType cause) override;

	/// Handle a decoded MIDI action from the MIDI mapper.
	void onMidiAction(Midi::MidiActionTarget target, int value, bool isPress);

	/// Toggle headphone cue routing for the requested deck.
	void toggleCue(int deckIndex);

	/// Start the hold-to-preview transport cue on the requested deck.
	void startCuePreview(int deckIndex);

	/// Stop the hold-to-preview transport cue and restore prior headphone routing.
	void stopCuePreview(int deckIndex);

	/// Check master & headphone device availability / overlap and update UI state.
	void updateHeadphoneDeviceStatus();

	/// Return true if either deck is currently playing audio (Plan 11, H34).
	bool isAnyDeckPlaying() const noexcept;
	//==============================================================================

	/**
		* Prepares audio source members
		*
		* @param Expected samples in a block
		* @param Number of samples per second
	*/
	void prepareToPlay(int samplesPerBlockExpected, double sampleRate) override;

	/**
		* Called repeatedly to fetch subsequent blocks of audio data.
		*
		* @param juce::AudioSourceChannelInfo&: Buffer to be filled by audio source
	*/
	void getNextAudioBlock(const juce::AudioSourceChannelInfo& bufferToFill) override;

	/**
		* Release resources on audio sources.
	*/
	void releaseResources() override;
	//==============================================================================

	/**
		* Called periodically to repaint the mixer column volume meters.
	*/
	void timerCallback() override;

	//==============================================================================

	/**
		* Paints the MainComponent.
		*
		* @param juce::Graphics object for the component to draw itself on
	*/
	void paint(juce::Graphics& g) override;

	/**
		* Set bounds of member components
	*/
	void resized() override;
	//==============================================================================

	/**
		* Called when slider knob in MainComponent listener is dragged.
		*
		* @param juce::Slider object that has added this component as its listener
	*/
	void sliderValueChanged(juce::Slider* slider) override;

	//==============================================================================

	/**
		* Right-click context menu for resettable sliders (crossfader).
	*/
	void mouseDown(const juce::MouseEvent& event) override;

	//==============================================================================

private:
	//==============================================================================

	/// Instance of CustomLookAndFeel class.
	CustomLookAndFeel customLookAndFeel;

	/// Instance of AudioFormatManager class. Declared BEFORE library so Library's
	/// constructor reference is bound to a fully-constructed object.
	juce::AudioFormatManager formatManager;

	/// Instance of Library class.
	Library library{ formatManager };

	/// AudioEngine: owns both DJAudioPlayers, the MixerAudioSource, and the
	/// off-thread track-loading pool.
	AudioEngine audioEngine{ formatManager };

	/// Instance of ZoomedWaveform class for the left DJ Deck's audio track.
	ZoomedWaveform zoomedDisplay1{ UI::deck1Accent };

	/// Instance of ZoomedWaveform class for the right DJ Deck's audio track.
	ZoomedWaveform zoomedDisplay2{ UI::deck2Accent };

	/// Compact 4-beat bar phase display between the two zoomed waveforms (Plan 12, H35).
	class PhaseMeter : public juce::Component
	{
	public:
		void setBeats(int beat1, int beat2) noexcept
		{
			if (deck1Beat != beat1 || deck2Beat != beat2)
			{
				deck1Beat = beat1;
				deck2Beat = beat2;
				repaint();
			}
		}

		void paint(juce::Graphics& g) override
		{
			const int W = getWidth();
			const int H = getHeight();
			g.fillAll(juce::Colours::black.withAlpha(0.75f));
			g.setColour(UI::borderSubtle);
			g.drawRect(getLocalBounds(), 1);

			constexpr int kBoxes = 4;
			const float boxW = (float) (W - 10) / (float) kBoxes;
			const float boxH = (float) (H - 6) * 0.5f;

			for (int i = 0; i < kBoxes; ++i)
			{
				const float x = 3.0f + (float) i * (boxW + 1.0f);
				const bool active1 = (deck1Beat == i);
				const bool active2 = (deck2Beat == i);
				g.setColour(active1 ? UI::deck1Accent : UI::deck1Accent.withAlpha(0.18f));
				g.fillRoundedRectangle(x, 2.0f, boxW - 1.0f, boxH - 1.0f, 1.5f);
				g.setColour(active2 ? UI::deck2Accent : UI::deck2Accent.withAlpha(0.18f));
				g.fillRoundedRectangle(x, 3.0f + boxH, boxW - 1.0f, boxH - 1.0f, 1.5f);
			}
		}

	private:
		int deck1Beat = -1;
		int deck2Beat = -1;
	};

	PhaseMeter phaseMeter;
	juce::TextButton zoomOutButton{ "-" };
	juce::TextButton zoomInButton{ "+" };

	/// Set shared zoom window (seconds) for both zoomed waveform strips.
	void applySharedZoom(double windowSeconds);

	/// Cross-deck beat-sync manager (master/slave coordinator).
	BeatSyncManager beatSyncManager;

	/// MIDI input mapper for controller actions.
	Midi::MidiMapper midiMapper;

	/// Whether the app should start playback at the first saved hot cue.
	bool startAtFirstHotCueSetting = false;

	/// Instance of DeckGUI class for the left DJ Deck.
	DeckGUI deckGUI1{ &audioEngine.getPlayer(0), formatManager, &zoomedDisplay1, library, UI::deck1Accent, &beatSyncManager, 0, &audioEngine };

	/// Instance of DeckGUI class for the right DJ Deck.
	DeckGUI deckGUI2{ &audioEngine.getPlayer(1), formatManager, &zoomedDisplay2, library, UI::deck2Accent, &beatSyncManager, 1, &audioEngine };

	/// Shared action dispatcher routing mouse, MIDI and keyboard actions (Plan 05).
	Control::ActionDispatcher actionDispatcher{ &audioEngine, &deckGUI1.getController(), &deckGUI2.getController() };

	/// Keyboard shortcut controller and JUCE listener adapter (Plan 06).
	Control::KeyboardController keyboardController;
	Control::KeyboardListenerAdapter keyboardListener{ keyboardController };

	/// Handle a global keyboard shortcut (library toggle, browse, search, etc.).
	void handleGlobalShortcut(Control::ShortcutId id);

	/// Update tooltips across MainComponent and both decks from current key mappings.
	void updateShortcutTooltips();

	/// Return index of the currently open sidebar (0 or 1), or -1 if both are closed.
	int getOpenSidebarIndex() const noexcept;

	/// Horizontal fader subclass that passes right-click to the parent so the
	/// context-menu handler in MainComponent::mouseDown can show a reset popup.
	struct ResetableFader : public juce::Slider {
		ResetableFader() : juce::Slider(juce::Slider::SliderStyle::LinearHorizontal, juce::Slider::TextEntryBoxPosition::NoTextBox) {}
		void mouseDown(const juce::MouseEvent& e) override { if (!e.mods.isPopupMenu()) juce::Slider::mouseDown(e); }
		void mouseDrag(const juce::MouseEvent& e) override { if (!e.mods.isPopupMenu()) juce::Slider::mouseDrag(e); }
	};

	/// Vertical fader subclass that blocks right-click from moving the slider.
	struct ResetableVerticalFader : public juce::Slider {
		ResetableVerticalFader() : juce::Slider(juce::Slider::SliderStyle::LinearVertical, juce::Slider::TextEntryBoxPosition::NoTextBox) {}
		void mouseDown(const juce::MouseEvent& e) override { if (!e.mods.isPopupMenu()) juce::Slider::mouseDown(e); }
		void mouseDrag(const juce::MouseEvent& e) override { if (!e.mods.isPopupMenu()) juce::Slider::mouseDrag(e); }
	};

	/// Instance of juce::Slider for cross fading functionality.
	ResetableFader crossFader;

	// ── Mixer column: per-deck volume faders and filter knobs ──────────────────

	/// Volume fader for Deck 1 (linear vertical, range 0–1, log skew).
	ResetableVerticalFader vol1Slider;

	/// Volume fader for Deck 2 (linear vertical, range 0–1, log skew).
	ResetableVerticalFader vol2Slider;

	/// Filter sweep knob for Deck 1 (LP→HP, range −20000…20000).
	juce::Slider filter1Slider{ juce::Slider::SliderStyle::RotaryVerticalDrag,
	                             juce::Slider::TextEntryBoxPosition::NoTextBox };

	/// Filter sweep knob for Deck 2 (LP→HP, range −20000…20000).
	juce::Slider filter2Slider{ juce::Slider::SliderStyle::RotaryVerticalDrag,
	                             juce::Slider::TextEntryBoxPosition::NoTextBox };

	/// Labels for the mixer column controls.
	juce::Label vol1Label, vol2Label, filter1Label, filter2Label;

	/// Headphone cue/master mix knob (0 = cue only, 1 = master only).
	juce::Slider cueMixSlider{ juce::Slider::SliderStyle::RotaryVerticalDrag,
	                           juce::Slider::TextEntryBoxPosition::NoTextBox };
	juce::Label cueMixLabel{ "cueMixLabel", "MIX" };

	/// Headphone output volume knob in the main mixer column.
	juce::Slider hpVolSlider{ juce::Slider::SliderStyle::RotaryVerticalDrag,
	                          juce::Slider::TextEntryBoxPosition::NoTextBox };
	juce::Label hpVolLabel{ "hpVolLabel", "HP" };

	/// Per-deck library sidebars. Open over the deck being loaded (Plan 11, H33).
	std::unique_ptr<DeckLibrarySidebar> sidebar1;
	std::unique_ptr<DeckLibrarySidebar> sidebar2;

	/// Explicit open-state flags to prevent stale delayed hides (Plan 11, H33).
	bool sidebarOpen[2] = { false, false };
	bool settingsOpen = false;

	/// Undo toast bar (shown for 8 seconds after a reversible library / hot cue delete).
	juce::Label      undoToastLabel;
	juce::TextButton undoToastBtn { "Undo" };
	double           undoToastExpireMs = 0.0;
	bool             lastUndoWasLibrary = true;
	int              lastUndoDeckIndex = 0;

	/// Show the 8-second undo toast bar.
	void showUndoToast(const juce::String& message, bool isLibrary, int deckIdx = 0);

	/// Persist a deck's queue to AppSettings.
	void saveDeckQueue(int deckIndex);

	/// Offer to restore saved queues at startup.
	void offerRestoreSavedQueues();

	/// Resolve drag payload from DeckLibrarySidebar by track identity (M23).
	track resolveLibraryDragSource(const juce::var& description) const;

	/// Session played-track hashes for visual markers in sidebars (H38).
	std::unordered_set<std::string> playedTrackHashes;

	/// Open or close a deck's sidebar with an animated slide.
	void openSidebar(int deckIndex);
	void closeSidebar(int deckIndex);

	/// @return The on-screen and off-screen bounds for the given deck's sidebar.
	juce::Rectangle<int> sidebarOpenBounds (int deckIndex) const;
	juce::Rectangle<int> sidebarClosedBounds(int deckIndex) const;

	//==============================================================================
	// Headphone cue output

	/// Separate device manager for the headphone / cue output channel.
	juce::AudioDeviceManager cueDeviceManager;

	/// Callback that reads the cued deck's ring buffer and feeds the headphone device.
	CueAudioCallback cueCallback;

	/// Slide-in panel for configuring master and headphone output devices.
	std::unique_ptr<SettingsPanel> settingsPanel;

	/// Gear button (SVG-icon) that opens / closes the settings panel above the crossfader.
	juce::DrawableButton settingsButton{ "settings", juce::DrawableButton::ImageFitted };

	/// Animate the settings panel into view from the top.
	void openSettings();

	/// Animate the settings panel out of view.
	void closeSettings();

	/// @return Bounds used when settings panel is fully open.
	juce::Rectangle<int> settingsPanelOpenBounds()  const;

	/// @return Bounds used when settings panel is fully closed (off-screen top).
	juce::Rectangle<int> settingsPanelClosedBounds() const;

	/// Cached RMS levels used to gate timer repaints (only repaint when meters change).
	float lastRms1 = -999.0f;
	/// Cached RMS level for deck 2.
	float lastRms2 = -999.0f;

    /// Tracks MIDI feedback state so only changed boolean targets are resent.
    MidiFeedbackState midiFeedbackState;

    /// Last MIDI output device identifier seen on the timer callback.
    juce::String lastMidiOutputDeviceIdentifier;

    /// Last time (ms) VU meter MIDI feedback was sent (capped at 20 Hz).
    double lastVuFeedbackTimeMs = 0.0;

    /// Automatic MIDI device list connection listener for hot-plug reconnect (H29/M21).
    juce::MidiDeviceListConnection midiDeviceListConnection;

    /// Re-attempt opening saved MIDI input/output devices (ID first, then name).
    void tryReconnectSavedMidiDevices();

    /// Force a full LED feedback resend on next timer tick.
    bool forceMidiFeedbackResend = false;

    /// Application-wide tooltip window - must be owned by the top-level component.
    juce::TooltipWindow tooltipWindow{ this, 600 };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MainComponent)
};

