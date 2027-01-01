#include "MainComponent.h"
#include "core/effects/FxSettings.h"
#include "core/data/BackgroundJobs.h"
#include "core/data/SafeFileWriter.h"

//==============================================================================

/**
 * Implementation of a constructor for MainComponent
 *
 * In the constructor, graphic component data members are made visible here.
 * Initial component configurations are performed here, such as
 * registering basic formats, configuring look and feel properties of components,
 * and adding component listeners.
 *
 */
MainComponent::MainComponent()
{
	SafeFileWriter::setErrorHandler([](const juce::String& message) {
		juce::AlertWindow::showMessageBoxAsync(
			juce::MessageBoxIconType::WarningIcon,
			"Save Error",
			message);
	});

	setSize(800, 600);

	auto initAudio = [this]() {
		// Try to initialize carefully so we can log safely instead of jasserting.
		// AudioAppComponent requires us to call setAudioChannels to link its internal player.
		// We'll call setAudioChannels(0, 0) which is almost guaranteed to succeed without opening a device,
		// and then we will manually initialize the deviceManager (which we have protected access to).
		try { setAudioChannels(0, 0); }
		catch (const std::exception& e) { DBG("Audio bind error: " << e.what()); }

		auto savedState = AppSettings::loadMasterDeviceState();
		if (savedState != nullptr)
		{
			auto err = deviceManager.initialise(0, 2, savedState.get(), true);
			if (err.isNotEmpty())
			{
				DBG("Warning: Failed to restore master device manager state: " << err);
				err = deviceManager.initialise(0, 2, nullptr, true);
				if (err.isNotEmpty())
					DBG("Warning: Failed to open default master output: " << err);
			}
		}
		else
		{
			auto err = deviceManager.initialise(0, 2, nullptr, true);
			if (err.isNotEmpty())
				DBG("Warning: Failed to open 2 output channels: " << err);
		}
	};

	initAudio();


	addAndMakeVisible(deckGUI1);
	addAndMakeVisible(deckGUI2);
	addAndMakeVisible(zoomedDisplay1);
	addAndMakeVisible(zoomedDisplay2);
	addAndMakeVisible(phaseMeter);
	addAndMakeVisible(zoomOutButton);
	addAndMakeVisible(zoomInButton);
	addAndMakeVisible(crossFader);

	// Plan 12 (H35): stacked strips with shared time scale and beat-tick orientation.
	zoomedDisplay1.setIsTopDeck(true);
	zoomedDisplay2.setIsTopDeck(false);
	zoomedDisplay1.onZoomChanged = [this](double secs) { applySharedZoom(secs); };
	zoomedDisplay2.onZoomChanged = [this](double secs) { applySharedZoom(secs); };
	zoomOutButton.setTooltip("Zoom out both waveforms");
	zoomInButton.setTooltip("Zoom in both waveforms");
	zoomOutButton.onClick = [this]() { applySharedZoom(zoomedDisplay1.getWindowSeconds() * 1.25); };
	zoomInButton.onClick  = [this]() { applySharedZoom(zoomedDisplay1.getWindowSeconds() * 0.80); };

	// Per-deck library sidebars. Slide in from the opposite side of the deck
	// when the user clicks that deck's load button.
	auto loadCb1 = [this](const track& t) { deckGUI1.loadTrack(t); closeSidebar(0); };
	auto queueCb1 = [this](const track& t) { deckGUI1.enqueueTrack(t); };
	auto closeCb1 = [this]() { closeSidebar(0); };

	auto loadCb2 = [this](const track& t) { deckGUI2.loadTrack(t); closeSidebar(1); };
	auto queueCb2 = [this](const track& t) { deckGUI2.enqueueTrack(t); };
	auto closeCb2 = [this]() { closeSidebar(1); };

	sidebar1 = std::make_unique<DeckLibrarySidebar>(library, UI::deck1Accent, 0,
	                                                std::move(loadCb1), std::move(queueCb1), std::move(closeCb1));
	sidebar2 = std::make_unique<DeckLibrarySidebar>(library, UI::deck2Accent, 1,
	                                                std::move(loadCb2), std::move(queueCb2), std::move(closeCb2));

	// Plan 11 (H33): mini transport strip controls on each sidebar control the covered deck.
	sidebar1->onDeckPlayToggle = [this]() { deckGUI1.triggerPlayStop(); };
	sidebar1->onDeckCueTrigger = [this]() { startCuePreview(0); stopCuePreview(0); };
	sidebar1->getReferenceBpm  = [this]() {
		if (deckGUI2.isDeckPlaying()) return deckGUI2.getEffectiveBpm();
		if (deckGUI1.isDeckPlaying()) return deckGUI1.getEffectiveBpm();
		return deckGUI2.getEffectiveBpm();
	};
	sidebar1->onUndoRequested = [this]() {
		if (lastUndoWasLibrary) library.undo();
		else (lastUndoDeckIndex == 1 ? deckGUI2 : deckGUI1).undoLastHotCueAction();
		undoToastLabel.setVisible(false);
		undoToastBtn.setVisible(false);
	};

	sidebar2->onDeckPlayToggle = [this]() { deckGUI2.triggerPlayStop(); };
	sidebar2->onDeckCueTrigger = [this]() { startCuePreview(1); stopCuePreview(1); };
	sidebar2->getReferenceBpm  = [this]() {
		if (deckGUI1.isDeckPlaying()) return deckGUI1.getEffectiveBpm();
		if (deckGUI2.isDeckPlaying()) return deckGUI2.getEffectiveBpm();
		return deckGUI1.getEffectiveBpm();
	};
	sidebar2->onUndoRequested = [this]() {
		if (lastUndoWasLibrary) library.undo();
		else (lastUndoDeckIndex == 1 ? deckGUI2 : deckGUI1).undoLastHotCueAction();
		undoToastLabel.setVisible(false);
		undoToastBtn.setVisible(false);
	};

	addChildComponent(*sidebar1);
	addChildComponent(*sidebar2);

	// Plan 11 (M23): resolve drag payloads from library sidebars by track identity.
	auto dragResolver = [this](const juce::var& desc) { return resolveLibraryDragSource(desc); };
	deckGUI1.setResolveQueueDragSource(dragResolver);
	deckGUI2.setResolveQueueDragSource(dragResolver);

	// Plan 11 (step 2): persist deck queues when modified.
	deckGUI1.onQueueChanged = [this]() { saveDeckQueue(0); };
	deckGUI2.onQueueChanged = [this]() { saveDeckQueue(1); };

	// Plan 11 (H38): track session history for library badges.
	auto historyCb = [this](const juce::String&, const juce::String& fileHash) {
		if (fileHash.isNotEmpty())
			playedTrackHashes.insert(fileHash.toStdString());
		if (sidebar1 != nullptr)
			sidebar1->setSessionMarkers(deckGUI1.getCurrentTrackIdentity(),
			                            deckGUI2.getCurrentTrackIdentity(),
			                            playedTrackHashes);
		if (sidebar2 != nullptr)
			sidebar2->setSessionMarkers(deckGUI1.getCurrentTrackIdentity(),
			                            deckGUI2.getCurrentTrackIdentity(),
			                            playedTrackHashes);
	};
	deckGUI1.onTrackLoadedHistory = historyCb;
	deckGUI2.onTrackLoadedHistory = historyCb;

	// Plan 11 (H34): undo toast notification for library & hot cue deletes.
	undoToastLabel.setJustificationType(juce::Justification::centredLeft);
	undoToastLabel.setColour(juce::Label::backgroundColourId, UI::bgCard.brighter(0.15f));
	undoToastLabel.setColour(juce::Label::textColourId, juce::Colours::white);
	undoToastLabel.setFont(juce::Font(juce::FontOptions{ 12.5f }).boldened());
	undoToastLabel.setVisible(false);
	addChildComponent(undoToastLabel);

	undoToastBtn.setColour(juce::TextButton::buttonColourId, UI::deck1Accent.withAlpha(0.9f));
	undoToastBtn.setColour(juce::TextButton::textColourOffId, juce::Colours::black);
	undoToastBtn.setVisible(false);
	undoToastBtn.onClick = [this]() {
		if (lastUndoWasLibrary)
			library.undo();
		else
			(lastUndoDeckIndex == 1 ? deckGUI2 : deckGUI1).undoLastHotCueAction();
		undoToastLabel.setVisible(false);
		undoToastBtn.setVisible(false);
	};
	addChildComponent(undoToastBtn);

	library.onUndoNotification = [this](const juce::String& msg) {
		showUndoToast(msg, true, 0);
	};
	deckGUI1.onUndoNotification = [this](const juce::String& msg) {
		showUndoToast(msg, false, 0);
	};
	deckGUI2.onUndoNotification = [this](const juce::String& msg) {
		showUndoToast(msg, false, 1);
	};

	// Plan 11 (H38 / M15): report import result summary.
	library.onIngestFinished = [this](const Library::IngestSummary& summary) {
		if (summary.added == 0 && summary.skippedDuplicates == 0 && summary.unreadable == 0)
			return;
		juce::String msg = juce::String(summary.added) + " added, "
		                 + juce::String(summary.skippedDuplicates) + " already there, "
		                 + juce::String(summary.unreadable) + " unreadable";
		if (! summary.details.isEmpty())
		{
			msg += "\n\nUnreadable files:\n";
			for (const auto& d : summary.details)
				msg += " - " + d + "\n";
		}
		juce::AlertWindow::showMessageBoxAsync(
			summary.unreadable > 0 ? juce::MessageBoxIconType::WarningIcon
			                       : juce::MessageBoxIconType::InfoIcon,
			"Import complete",
			msg);
	};

	deckGUI1.onLoadButtonClicked = [this](int) { openSidebar(0); };
	deckGUI2.onLoadButtonClicked = [this](int) { openSidebar(1); };

	// Wire the headphone CUE buttons independently per deck (does NOT mute master).
	auto cueCb = [this](int deckIndex) { toggleCue(deckIndex); };
	deckGUI1.onCueButtonClicked = cueCb;
	deckGUI2.onCueButtonClicked = cueCb;

	deckGUI1.onHeadphoneSettingsRequested = [this]() { openSettings(); };
	deckGUI2.onHeadphoneSettingsRequested = [this]() { openSettings(); };

	deckGUI1.onCuePreviewStart = [this](int) { startCuePreview(0); };
	deckGUI1.onCuePreviewStop = [this](int) { stopCuePreview(0); };
	deckGUI2.onCuePreviewStart = [this](int) { startCuePreview(1); };
	deckGUI2.onCuePreviewStop = [this](int) { stopCuePreview(1); };

	// Headphone / cue output device manager (use returned error string; no dead try/catch).
	cueCallback.setEngine(&audioEngine);
	{
		auto savedState = AppSettings::loadHeadphoneDeviceState();
		juce::String err;
		if (savedState != nullptr)
		{
			err = cueDeviceManager.initialise(0, 2, savedState.get(), true);
			if (err.isNotEmpty())
			{
				DBG("Warning: Failed to restore headphone device state: " << err);
				err = cueDeviceManager.initialise(0, 2, nullptr, true);
				if (err.isNotEmpty())
					DBG("Warning: Failed to open default headphone output: " << err);
			}
		}
		else
		{
			err = cueDeviceManager.initialise(0, 2, nullptr, true);
			if (err.isNotEmpty())
				DBG("Warning: Failed to initialize headphone device manager: " << err);
		}
	}

	cueDeviceManager.addAudioCallback(&cueCallback);

	// Load persisted output gains & headphone routing settings.
	const float savedMasterGain = AppSettings::loadMasterGain();
	const float savedHeadphoneGain = AppSettings::loadHeadphoneGain();
	const float savedCueMix = AppSettings::loadCueMasterMix();
	const bool savedMuteOnCuePreview = AppSettings::loadMuteMasterOnCuePreview();
	const bool savedUseOutputs34 = AppSettings::loadUseOutputs34ForHeadphones();
	const int savedCrossfaderCurve = AppSettings::loadCrossfaderCurve();
	startAtFirstHotCueSetting = AppSettings::loadStartAtFirstHotCue();

	audioEngine.setMasterOutputGain(savedMasterGain);
	audioEngine.setHeadphoneOutputGain(savedHeadphoneGain);
	audioEngine.setCueMasterMix(savedCueMix);
	audioEngine.setMuteMasterOnCuePreview(savedMuteOnCuePreview);
	audioEngine.setUseOutputs34ForHeadphones(savedUseOutputs34);
	audioEngine.setCrossfaderCurve((AudioEngine::CrossfaderCurve) savedCrossfaderCurve);
	const bool savedLockPlayingDeck = AppSettings::loadLockPlayingDeck();
	const bool savedOverviewClickJumps = AppSettings::loadOverviewClickJumpsWhilePlaying();
	deckGUI1.setStartAtFirstHotCue(startAtFirstHotCueSetting);
	deckGUI2.setStartAtFirstHotCue(startAtFirstHotCueSetting);
	deckGUI1.setLockPlayingDeck(savedLockPlayingDeck);
	deckGUI2.setLockPlayingDeck(savedLockPlayingDeck);
	deckGUI1.setOverviewClickJumpsWhilePlaying(savedOverviewClickJumps);
	deckGUI2.setOverviewClickJumpsWhilePlaying(savedOverviewClickJumps);

	// Main mixer column headphone controls (volume & cue/master mix).
	cueMixSlider.setRange(0.0, 1.0, 0.0);
	cueMixSlider.setValue(savedCueMix, juce::dontSendNotification);
	cueMixSlider.setColour(juce::Slider::rotarySliderFillColourId, UI::deck2Accent);
	cueMixSlider.setColour(juce::Slider::thumbColourId, juce::Colours::white);
	cueMixSlider.setTooltip("Cue / Master headphone mix (left = cue, right = master)");
	cueMixSlider.onValueChange = [this]()
	{
		const float mix = (float) cueMixSlider.getValue();
		audioEngine.setCueMasterMix(mix);
		AppSettings::saveCueMasterMix(mix);
	};
	cueMixSlider.onDragEnd = [this]()
	{
		AppSettings::saveCueMasterMix((float) cueMixSlider.getValue());
	};
	addAndMakeVisible(cueMixSlider);

	cueMixLabel.setFont(juce::Font(juce::FontOptions{ 10.0f }).boldened());
	cueMixLabel.setColour(juce::Label::textColourId, UI::textSecondary);
	cueMixLabel.setJustificationType(juce::Justification::centred);
	addAndMakeVisible(cueMixLabel);

	hpVolSlider.setRange(0.0, 1.0, 0.0);
	hpVolSlider.setValue(savedHeadphoneGain, juce::dontSendNotification);
	hpVolSlider.setColour(juce::Slider::rotarySliderFillColourId, UI::deck2Accent);
	hpVolSlider.setColour(juce::Slider::thumbColourId, juce::Colours::white);
	hpVolSlider.setTooltip("Headphone output volume");
	hpVolSlider.onValueChange = [this]()
	{
		const float g = (float) hpVolSlider.getValue();
		audioEngine.setHeadphoneOutputGain(g);
		if (settingsPanel != nullptr)
			settingsPanel->setHeadphoneGainDisplay(g);
		AppSettings::saveHeadphoneGain(g);
	};
	hpVolSlider.onDragEnd = [this]()
	{
		AppSettings::saveHeadphoneGain((float) hpVolSlider.getValue());
	};
	addAndMakeVisible(hpVolSlider);

	hpVolLabel.setFont(juce::Font(juce::FontOptions{ 10.0f }).boldened());
	hpVolLabel.setColour(juce::Label::textColourId, UI::textSecondary);
	hpVolLabel.setJustificationType(juce::Justification::centred);
	addAndMakeVisible(hpVolLabel);

	midiMapper.setActionCallback([this](Midi::MidiActionTarget target, int value, bool isPress) {
		onMidiAction(target, value, isPress);
	});
	midiMapper.setJogCallback([this](int deck, double deltaSeconds, bool shiftFast) {
		Control::Action a;
		a.id       = Control::ActionId::Jog;
		a.deck     = deck;
		a.index    = shiftFast ? 1 : 0;
		a.value    = deltaSeconds;
		a.pressed  = true;
		a.relative = true;
		actionDispatcher.perform(a);
	});
	juce::String fileDeviceId;
	midiMapper.setMappings(MidiMappings::loadMappings(fileDeviceId));
	juce::String fileOutDeviceId;
	midiMapper.setOutputMappings(MidiMappings::loadOutputMappings(fileOutDeviceId));
	tryReconnectSavedMidiDevices();

	juce::Component::SafePointer<MainComponent> safeThis(this);
	midiDeviceListConnection = juce::MidiDeviceListConnection::make([safeThis]() {
		juce::MessageManager::callAsync([safeThis]() {
			if (auto* self = safeThis.getComponent())
				self->tryReconnectSavedMidiDevices();
		});
	});
	if (midiMapper.getActiveDeviceIdentifier().isEmpty()) {
		DBG("MidiMapper: no active MIDI input device (will auto-reconnect when available)");
	}

	// Settings panel (hidden off-screen until the gear button is pressed).
	// Provides callbacks for when the user adjusts the volume sliders.
	settingsPanel = std::make_unique<SettingsPanel>(
		deviceManager,
		cueDeviceManager,
		midiMapper,
		keyboardController,
		[this]() { closeSettings(); updateHeadphoneDeviceStatus(); },
		[this](float gain) { audioEngine.setMasterOutputGain(gain); },
		[this](float gain) {
			audioEngine.setHeadphoneOutputGain(gain);
			hpVolSlider.setValue(gain, juce::dontSendNotification);
		},
		[this](bool enabled) {
			startAtFirstHotCueSetting = enabled;
			AppSettings::saveStartAtFirstHotCue(enabled);
			deckGUI1.setStartAtFirstHotCue(enabled);
			deckGUI2.setStartAtFirstHotCue(enabled);
		},
		[this](bool mute) {
			audioEngine.setMuteMasterOnCuePreview(mute);
		},
		[this](bool use34) {
			audioEngine.setUseOutputs34ForHeadphones(use34);
			audioEngine.requestHeadphoneFifoReset();
			updateHeadphoneDeviceStatus();
		},
		[this](bool active) {
			cueCallback.setTestToneActive(active);
		},
		savedMasterGain,
		savedHeadphoneGain,
		startAtFirstHotCueSetting,
		savedMuteOnCuePreview,
		savedUseOutputs34);
	settingsPanel->onLockPlayingDeckChanged = [this](bool locked) {
		deckGUI1.setLockPlayingDeck(locked);
		deckGUI2.setLockPlayingDeck(locked);
	};
	settingsPanel->onOverviewClickJumpsChanged = [this](bool jump) {
		deckGUI1.setOverviewClickJumpsWhilePlaying(jump);
		deckGUI2.setOverviewClickJumpsWhilePlaying(jump);
	};
	settingsPanel->onTempoFaderInvertedChanged = [this](bool inverted) {
		deckGUI1.setTempoFaderInverted(inverted);
		deckGUI2.setTempoFaderInverted(inverted);
	};
	addChildComponent(*settingsPanel);

	// Plan 11 (step 2): offer to restore non-empty saved queues on next message tick.
	juce::Component::SafePointer<MainComponent> safeQueueInit(this);
	juce::MessageManager::callAsync([safeQueueInit]() {
		if (auto* self = safeQueueInit.getComponent())
			self->offerRestoreSavedQueues();
	});

	updateHeadphoneDeviceStatus();

	// Settings gear - DrawableButton with SVG icons (normal + hover).
	{
		auto normalImg = juce::Drawable::createFromImageData(BinaryData::iconSettings_svg, BinaryData::iconSettings_svgSize);
		auto overImg   = juce::Drawable::createFromImageData(BinaryData::iconSettingsHover_svg, BinaryData::iconSettingsHover_svgSize);
		if (normalImg != nullptr)
			normalImg->replaceColour(juce::Colours::white, juce::Colour::fromRGB(200, 200, 200));
		// Hover variant ships in white - keep it for the brighter hover state.
		settingsButton.setImages(normalImg.get(), overImg.get(), overImg.get(), nullptr,
		                         normalImg.get(), overImg.get(), overImg.get(), nullptr);
		settingsButton.setEdgeIndent(2);
	}
	settingsButton.setColour(juce::DrawableButton::backgroundColourId, juce::Colours::transparentBlack);
	settingsButton.setColour(juce::DrawableButton::backgroundOnColourId, juce::Colours::transparentBlack);
	settingsButton.setTooltip("Audio device settings");
	settingsButton.onClick = [this]() { openSettings(); };
	addAndMakeVisible(settingsButton);

	// Wire decks into the beat-sync manager and shared ActionDispatcher.
	beatSyncManager.setDeck(0, &audioEngine.getPlayer(0), &deckGUI1);
	beatSyncManager.setDeck(1, &audioEngine.getPlayer(1), &deckGUI2);
	deckGUI1.setActionDispatcher(&actionDispatcher);
	deckGUI2.setActionDispatcher(&actionDispatcher);

	// Plan 08 (H19): propagate background BPM analysis to both decks and
	// prioritise files loaded directly onto a deck (including drag-and-drop).
	library.onBpmAnalysisComplete = [this](const juce::String& fileHash, const BpmResult& result) {
		deckGUI1.onBpmAnalysisComplete(fileHash, result);
		deckGUI2.onBpmAnalysisComplete(fileHash, result);
	};
	deckGUI1.onRequestBpmAnalysis = [this](const juce::File& file, const juce::String& fileHash) {
		library.analyzeTrackFile(file, fileHash, true);
	};
	deckGUI2.onRequestBpmAnalysis = [this](const juce::File& file, const juce::String& fileHash) {
		library.analyzeTrackFile(file, fileHash, true);
	};

	// Mirror external/MIDI/linked changes back onto UI controls without re-triggering listeners.
	actionDispatcher.onActionPerformed = [this](const Control::Action& a) {
		switch (a.id) {
			case Control::ActionId::EqLow:
			case Control::ActionId::EqMid:
			case Control::ActionId::EqHigh: {
				const int band = (a.id == Control::ActionId::EqLow) ? 0
				               : (a.id == Control::ActionId::EqMid) ? 1 : 2;
				deckGUI1.setFilterValue(band, deckGUI1.getController().getEqValue(band));
				deckGUI2.setFilterValue(band, deckGUI2.getController().getEqValue(band));
				break;
			}
			case Control::ActionId::Volume:
				if (a.deck == 0)
					vol1Slider.setValue(actionDispatcher.getDeckVolume(0), juce::dontSendNotification);
				else if (a.deck == 1)
					vol2Slider.setValue(actionDispatcher.getDeckVolume(1), juce::dontSendNotification);
				break;
			case Control::ActionId::Crossfader:
				crossFader.setValue(actionDispatcher.getCrossfader(), juce::dontSendNotification);
				break;
			case Control::ActionId::Filter:
				if (a.deck == 0)
					filter1Slider.setValue(Control::normalizedToFilter(a.value), juce::dontSendNotification);
				else if (a.deck == 1)
					filter2Slider.setValue(Control::normalizedToFilter(a.value), juce::dontSendNotification);
				break;
			case Control::ActionId::Tempo:
			case Control::ActionId::TempoReset:
				if (a.deck == 0)
					deckGUI1.setSpeedSliderSilently(deckGUI1.getController().getTempoRatio());
				else if (a.deck == 1)
					deckGUI2.setSpeedSliderSilently(deckGUI2.getController().getTempoRatio());
				break;
			case Control::ActionId::Sync:
				if (a.deck == 0) deckGUI1.triggerSyncEngage();
				else if (a.deck == 1) deckGUI2.triggerSyncEngage();
				break;
			case Control::ActionId::Master:
				if (a.deck == 0) deckGUI1.triggerMaster();
				else if (a.deck == 1) deckGUI2.triggerMaster();
				break;
			case Control::ActionId::BeatFxOn:
				if (a.deck == 0) deckGUI1.triggerBeatFxOn();
				else if (a.deck == 1) deckGUI2.triggerBeatFxOn();
				break;
			case Control::ActionId::BeatFxWet:
				if (a.deck == 0) deckGUI1.setBeatFxWet(a.value);
				else if (a.deck == 1) deckGUI2.setBeatFxWet(a.value);
				break;
			default:
				break;
		}
	};

	// Wire chain lock button clicks to the shared ActionDispatcher EQ link.
	auto chainClickCb = [this](int band) {
		if (band < 0 || band > 2) return;
		const bool locked = actionDispatcher.toggleEqLink(band);
		deckGUI1.setChainButtonState(band, locked);
		deckGUI2.setChainButtonState(band, locked);
	};
	deckGUI1.onChainButtonClicked = chainClickCb;
	deckGUI2.onChainButtonClicked = chainClickCb;

	crossFader.setRange(-1, 1);
	crossFader.setValue(0);
	crossFader.addListener(this);
	crossFader.addMouseListener(this, false);
	crossFader.setColour(juce::Slider::backgroundColourId, juce::Colours::transparentBlack);

	// ── Mixer column: volume faders ───────────────────────────────────────────
	vol1Slider.setRange(0.0, 1.0);
	vol1Slider.setSkewFactorFromMidPoint(0.25);
	vol1Slider.setValue(1.0);
	vol1Slider.setColour(juce::Slider::thumbColourId, UI::deck1Accent);
	vol1Slider.addListener(this);
	addAndMakeVisible(vol1Slider);

	vol2Slider.setRange(0.0, 1.0);
	vol2Slider.setSkewFactorFromMidPoint(0.25);
	vol2Slider.setValue(1.0);
	vol2Slider.setColour(juce::Slider::thumbColourId, UI::deck2Accent);
	vol2Slider.addListener(this);
	addAndMakeVisible(vol2Slider);

	vol1Label.setText("VOL", juce::dontSendNotification);
	vol1Label.setJustificationType(juce::Justification::centred);
	vol1Label.setFont(juce::Font(juce::FontOptions(10.0f)));
	vol1Label.setColour(juce::Label::textColourId, juce::Colours::grey);
	addAndMakeVisible(vol1Label);

	vol2Label.setText("VOL", juce::dontSendNotification);
	vol2Label.setJustificationType(juce::Justification::centred);
	vol2Label.setFont(juce::Font(juce::FontOptions(10.0f)));
	vol2Label.setColour(juce::Label::textColourId, juce::Colours::grey);
	addAndMakeVisible(vol2Label);

	// ── Mixer column: filter knobs ────────────────────────────────────────────
	filter1Slider.setRange(-20000.0, 20000.0);
	filter1Slider.setValue(0.0);
	filter1Slider.setColour(juce::Slider::thumbColourId, UI::deck1Accent);
	filter1Slider.addListener(this);
	addAndMakeVisible(filter1Slider);

	filter2Slider.setRange(-20000.0, 20000.0);
	filter2Slider.setValue(0.0);
	filter2Slider.setColour(juce::Slider::thumbColourId, UI::deck2Accent);
	filter2Slider.addListener(this);
	addAndMakeVisible(filter2Slider);

	filter1Label.setText("FILTER", juce::dontSendNotification);
	filter1Label.setJustificationType(juce::Justification::centred);
	filter1Label.setFont(juce::Font(juce::FontOptions(10.0f)));
	filter1Label.setColour(juce::Label::textColourId, juce::Colours::grey);
	addAndMakeVisible(filter1Label);

	filter2Label.setText("FILTER", juce::dontSendNotification);
	filter2Label.setJustificationType(juce::Justification::centred);
	filter2Label.setFont(juce::Font(juce::FontOptions(10.0f)));
	filter2Label.setColour(juce::Label::textColourId, juce::Colours::grey);
	addAndMakeVisible(filter2Label);

	// Apply CustomLookAndFeel and per-deck accent colours to the mixer sliders.
	vol1Slider.setLookAndFeel(&customLookAndFeel);
	vol2Slider.setLookAndFeel(&customLookAndFeel);
	filter1Slider.setLookAndFeel(&customLookAndFeel);
	filter2Slider.setLookAndFeel(&customLookAndFeel);
	filter1Slider.setColour(juce::Slider::rotarySliderFillColourId, UI::deck1Accent);
	filter2Slider.setColour(juce::Slider::rotarySliderFillColourId, UI::deck2Accent);

	// Enable right-click reset on mixer sliders.
	vol1Slider.addMouseListener(this, false);
	vol2Slider.addMouseListener(this, false);
	filter1Slider.addMouseListener(this, false);
	filter2Slider.addMouseListener(this, false);

	// Tooltips for the central mixer column (updated dynamically with shortcuts below).
	vol1Slider.setTooltip("Deck 1 volume (right-click to reset to full)");
	vol2Slider.setTooltip("Deck 2 volume (right-click to reset to full)");
	filter1Slider.setTooltip("Deck 1 filter sweep - turn left for low-pass, right for high-pass (right-click to reset)");
	filter2Slider.setTooltip("Deck 2 filter sweep - turn left for low-pass, right for high-pass (right-click to reset)");

	// Prevent buttons and sliders from stealing Space / arrow key focus.
	crossFader.setWantsKeyboardFocus(false);
	vol1Slider.setWantsKeyboardFocus(false);
	vol2Slider.setWantsKeyboardFocus(false);
	filter1Slider.setWantsKeyboardFocus(false);
	filter2Slider.setWantsKeyboardFocus(false);
	cueMixSlider.setWantsKeyboardFocus(false);
	hpVolSlider.setWantsKeyboardFocus(false);
	settingsButton.setWantsKeyboardFocus(false);
	deckGUI1.disableChildControlFocus();
	deckGUI2.disableChildControlFocus();

	// Load saved keyboard shortcut overrides and wire handlers (Plan 06).
	keyboardController.loadFromFile();
	keyboardController.onAction = [this](const Control::Action& a) {
		if (a.id == Control::ActionId::LoadSelected)
		{
			const int openIdx = getOpenSidebarIndex();
			auto* sb = (openIdx == 1) ? sidebar2.get() : sidebar1.get();
			if (sb != nullptr)
			{
				track t;
				if (sb->getSelectedTrack(t))
				{
					if (a.deck == 0) { deckGUI1.loadTrack(t); closeSidebar(0); }
					else if (a.deck == 1) { deckGUI2.loadTrack(t); closeSidebar(1); }
				}
			}
			return;
		}
		actionDispatcher.perform(a);
	};
	keyboardController.onGlobalShortcut = [this](Control::ShortcutId id) {
		handleGlobalShortcut(id);
	};
	keyboardController.onBindingsChanged = [this]() {
		updateShortcutTooltips();
	};
	updateShortcutTooltips();

	startTimer(33); // ~30 fps repaint for volume meters

	formatManager.registerBasicFormats();

	getLookAndFeel().setColour(juce::ResizableWindow::backgroundColourId, UI::bgRoot);

	crossFader.setLookAndFeel(&customLookAndFeel);
	library.setLookAndFeel(&customLookAndFeel);
	addKeyListener(&keyboardListener);
	setWantsKeyboardFocus(true);
}

/**
 * Implementation of a destructor for MainComponent
 *
 * Shuts down the audio device and clears the audio source.
 */
MainComponent::~MainComponent()
{
	// Plan 10, Step 1 shutdown order:
	//   1. Stop keyboard & MIDI
	//   2. Stop audio
	//   3. Cancel analysis and import
	//   4. Write pending data
	//   5. Window closes
	removeKeyListener(&keyboardListener);
	keyboardController.releaseAllHeld();
	midiDeviceListConnection = {};
	midiMapper.sendAllFeedbackOff();
	midiMapper.closeDevice();
	midiMapper.closeOutputDevice();

	stopTimer();
	cueDeviceManager.removeAudioCallback(&cueCallback);
	shutdownAudio();

	library.cancelBackgroundJobs(1000);
	BackgroundJobs::instance().cancelAnalysis(1000);

	AppSettings::flushPendingSave();
	library.flushPendingSaveNow(5000);
	BackgroundJobs::instance().flushTrackData(5000);

	SafeFileWriter::setErrorHandler(nullptr);
}

//==============================================================================

/**
 * Implementation of prepareToPlay method for MainComponent
 *
 * Calls prepareToPlay methods on all AudioSource data members and adds audio sources
 * in the MainComponentLevel to the MixerAudioSource
 *
 */
void MainComponent::prepareToPlay(int samplesPerBlockExpected, double sampleRate)
{
	audioEngine.prepareToPlay(samplesPerBlockExpected, sampleRate);

	// Restore persisted FX settings once both decks' FxChains are prepared.
	// Subsequent prepareToPlay calls (device changes) won't re-load - guarded
	// by a static flag.
	static bool fxSettingsLoaded = false;
	if (! fxSettingsLoaded) {
		fxSettingsLoaded = true;
		FxSettings::loadInto(audioEngine.getPlayer(0).getFxChain(),
		                     audioEngine.getPlayer(1).getFxChain());
	}
}

/**
 * Implementation of getNextAudioBlock method for MainComponent
 *
 * Delegates to AudioEngine which owns the mixer + both players.
 *
 */
void MainComponent::getNextAudioBlock(const juce::AudioSourceChannelInfo& bufferToFill)
{
	audioEngine.getNextAudioBlock(bufferToFill);

	// Single-interface mode (Plan 04, step 5): write headphone mix to outputs 3/4 in the same callback.
	if (audioEngine.getUseOutputs34ForHeadphones()
	    && bufferToFill.buffer != nullptr
	    && bufferToFill.buffer->getNumChannels() >= 4)
	{
		const auto& hpBuf = audioEngine.getHeadphoneMixBuffer();
		const int len = juce::jmin(bufferToFill.numSamples, audioEngine.getHeadphoneMixNumSamples());
		const float gain = audioEngine.getHeadphoneOutputGain();
		const int start = bufferToFill.startSample;

		for (int ch = 0; ch < 2; ++ch)
		{
			float* dst = bufferToFill.buffer->getWritePointer(2 + ch, start);
			juce::FloatVectorOperations::copyWithMultiply(dst, hpBuf.getReadPointer(ch), gain, len);
			if (len < bufferToFill.numSamples)
				juce::FloatVectorOperations::clear(dst + len, bufferToFill.numSamples - len);
		}
	}
}

/**
 * Implementation of releaseResources method for MainComponent
 *
 * Delegates to AudioEngine.
 *
 */
void MainComponent::releaseResources()
{
	audioEngine.releaseResources();
}

//==============================================================================

/**
 * Implementation of paint method for MainComponent
 *
 * Sets global background
 */
void MainComponent::paint(juce::Graphics& g)
{
	g.fillAll(getLookAndFeel().findColour(juce::ResizableWindow::backgroundColourId));

	// Dedicated mixer card: a rounded card strip centred between the two decks.
	constexpr int kMixerW    = 200;
	constexpr int kDeckBaseY = 150;
	const int     deckY      = kDeckBaseY + getHeight() / 16;

	juce::Rectangle<float> mixCard(
		(float)(getWidth() / 2 - kMixerW / 2),
		(float)deckY,
		(float)kMixerW,
		(float)(getHeight() - deckY));
	CustomLookAndFeel::paintCardBackground(g, mixCard, UI::kCardRadius);

	// ── Volume meters (drawn beside each fader, updated at 50 fps via timer) ──
	auto drawMeter = [&](const juce::Slider& slider, DJAudioPlayer& player, bool rightSide)
	{
		const auto  sb      = slider.getBounds();
		constexpr float kMeterW = 8.0f;
		const float meterX  = rightSide ? (float)sb.getRight() + 3.0f
		                                 : (float)sb.getX() - kMeterW - 3.0f;
		const float meterTop = (float)sb.getY();
		const float meterH   = (float)sb.getHeight();

		// Map RMS (dB, −60→0) to a Y threshold: 0 dB = top, −60 dB = bottom.
		const float rms       = player.getRMSLevel();
		const float threshold = juce::jmap(rms, -60.0f, 0.0f,
		                                   meterTop + meterH, meterTop);

		constexpr int kSegments = 12;
		const float   segH      = meterH / kSegments;
		for (int i = 0; i < kSegments; ++i)
		{
			// i=0 = bottom segment (green), i=kSegments-1 = top (red)
			const float posY   = meterTop + meterH - (i + 1) * segH;
			const float frac   = (float)i / (float)(kSegments - 1);
			const float r      = frac * 255.0f;
			const juce::Colour seg(juce::uint8(r), juce::uint8(255.0f - r), juce::uint8(0));
			// Segment is active when its centre Y is below (larger than) the threshold.
			const bool  active = (posY + segH * 0.5f) > threshold;
			g.setColour(active ? seg.withAlpha(0.85f) : UI::bgRoot);
			g.fillRect(meterX, posY + 1.0f, kMeterW, segH - 2.0f);
		}
	};
	drawMeter(vol1Slider, audioEngine.getPlayer(0), true);
	drawMeter(vol2Slider, audioEngine.getPlayer(1), false);
}

/**
 * Implementation of resized method for MainComponent
 *
 * All juce::Component data members call it's setBounds method to achieve coherent space and sizing.
 *
 */
void MainComponent::resized()
{
	DBG("MainComponent::resized");

	// ── Shared layout constants ───────────────────────────────────────────────
	constexpr int kZoomBaseH       = 75;   // zoomed waveform base height
	constexpr int kZoomGrowDivisor = 32;   // grow zoom strip slowly with window height
	constexpr int kDeckBaseY       = 150;  // top of deck panel (below 2 zoom strips)
	constexpr int kDeckGrowDivisor = 16;
	constexpr int kMixerW          = 200;  // mixer column width (matches paint() card)
	constexpr int kCrossFaderW     = 160;
	constexpr int kCrossFaderH     = 37;
	constexpr int kSettingsBtnSize = 32;   // gear button (larger for better hit area)

	const int zoomH = kZoomBaseH + getHeight() / kZoomGrowDivisor;
	const int deckY = kDeckBaseY + getHeight() / kDeckGrowDivisor;
	const int deckH = getHeight() - deckY;

	// ── Waveform strips - full width, stacked directly on top of each other ───
	zoomedDisplay1.setBounds(0, 0,     getWidth(), zoomH);
	zoomedDisplay2.setBounds(0, zoomH, getWidth(), zoomH);

	// Shared phase meter (4 boxes per deck) centred on the divider edge.
	constexpr int kPhaseW = 84;
	constexpr int kPhaseH = 20;
	phaseMeter.setBounds(getWidth() / 2 - kPhaseW / 2, zoomH - kPhaseH / 2, kPhaseW, kPhaseH);
	phaseMeter.toFront(false);

	// Shared zoom buttons (- / +) anchored at the right side of the divider.
	constexpr int kZoomBtnW = 22;
	constexpr int kZoomBtnH = 18;
	zoomOutButton.setBounds(getWidth() - kZoomBtnW * 2 - 8, zoomH - kZoomBtnH / 2, kZoomBtnW, kZoomBtnH);
	zoomInButton.setBounds (getWidth() - kZoomBtnW - 4,     zoomH - kZoomBtnH / 2, kZoomBtnW, kZoomBtnH);
	zoomOutButton.toFront(false);
	zoomInButton.toFront(false);

	// ── Deck panels - carve out the centre mixer column ───────────────────────
	const int deckW = (getWidth() - kMixerW) / 2;
	deckGUI1.setBounds(0,              deckY, deckW, deckH);
	deckGUI2.setBounds(deckW + kMixerW, deckY, deckW, deckH);

	// ── Mixer column layout ───────────────────────────────────────────────────
	const int mixX    = getWidth() / 2 - kMixerW / 2;
	const int halfCol = kMixerW / 2;   // 100 px - left = Deck 1, right = Deck 2

	// Settings gear - centred at top of mixer column.
	settingsButton.setBounds(mixX + halfCol - kSettingsBtnSize / 2,
	                         deckY + 10,
	                         kSettingsBtnSize, kSettingsBtnSize);

	// Crossfader - bottom-anchored with generous gap above.
	const int kCrossFaderY = deckY + deckH - kCrossFaderH - 20;
	crossFader.setBounds(getWidth() / 2 - kCrossFaderW / 2, kCrossFaderY,
	                     kCrossFaderW, kCrossFaderH);

	// Vol faders + filter knobs fill the space between settings button and crossfader.
	constexpr int kSliderW   = 20;
	constexpr int kKnobSize  = 50;
	constexpr int kLabelH    = 14;

	const int volSliderTop = deckY + 10 + kSettingsBtnSize + 16;
	const int hpKnobSize   = 38;
	// Fixed height consumed below the vol slider: label + gap + filter knob + label + gap + HP/MIX knobs + label + padding.
	const int fixedBelow   = kLabelH + 8 + kKnobSize + kLabelH + 8 + hpKnobSize + kLabelH + 12;
	const int volSliderH   = std::max(kCrossFaderY - volSliderTop - fixedBelow, 40);
	const int volLabelY    = volSliderTop + volSliderH + 4;
	const int filterKnobY  = volLabelY + kLabelH + 8;
	const int filterLabelY = filterKnobY + kKnobSize + 4;
	const int hpKnobY      = filterLabelY + kLabelH + 6;
	const int hpLabelY     = hpKnobY + hpKnobSize + 2;

	// Deck 1 - left half of mixer (centre at mixX + halfCol/2).
	const int col1 = mixX + halfCol / 2;
	vol1Slider.setBounds   (col1 - kSliderW / 2,  volSliderTop, kSliderW,  volSliderH);
	vol1Label.setBounds    (col1 - 20,             volLabelY,    40,        kLabelH);
	filter1Slider.setBounds(col1 - kKnobSize / 2,  filterKnobY,  kKnobSize, kKnobSize);
	filter1Label.setBounds (col1 - kKnobSize / 2,  filterLabelY, kKnobSize, kLabelH);
	cueMixSlider.setBounds (col1 - hpKnobSize / 2, hpKnobY,      hpKnobSize, hpKnobSize);
	cueMixLabel.setBounds  (col1 - hpKnobSize / 2, hpLabelY,     hpKnobSize, kLabelH);

	// Deck 2 - right half of mixer (centre at mixX + halfCol + halfCol/2).
	const int col2 = mixX + halfCol + halfCol / 2;
	vol2Slider.setBounds   (col2 - kSliderW / 2,  volSliderTop, kSliderW,  volSliderH);
	vol2Label.setBounds    (col2 - 20,             volLabelY,    40,        kLabelH);
	filter2Slider.setBounds(col2 - kKnobSize / 2,  filterKnobY,  kKnobSize, kKnobSize);
	filter2Label.setBounds (col2 - kKnobSize / 2,  filterLabelY, kKnobSize, kLabelH);
	hpVolSlider.setBounds  (col2 - hpKnobSize / 2, hpKnobY,      hpKnobSize, hpKnobSize);
	hpVolLabel.setBounds   (col2 - hpKnobSize / 2, hpLabelY,     hpKnobSize, kLabelH);

	// ── Settings panel (full-width, slides from top) ──────────────────────────
	if (settingsPanel != nullptr)
	{
		if (settingsPanel->isVisible())
			settingsPanel->setBounds(settingsPanelOpenBounds());
		else
			settingsPanel->setBounds(settingsPanelClosedBounds());
	}

	// ── Sidebars ──────────────────────────────────────────────────────────────
	auto fitSidebar = [this](DeckLibrarySidebar* s, int idx)
	{
		if (s == nullptr) return;
		if (sidebarOpen[idx])
			s->setBounds(sidebarOpenBounds(idx));
		else
			s->setBounds(sidebarClosedBounds(idx));
	};
	fitSidebar(sidebar1.get(), 0);
	fitSidebar(sidebar2.get(), 1);

	// ── Undo toast bar (bottom centre) ────────────────────────────────────────
	const int toastW = juce::jmin(360, getWidth() - 40);
	const int toastH = 34;
	const int toastX = (getWidth() - toastW) / 2;
	const int toastY = getHeight() - toastH - 14;
	undoToastLabel.setBounds(toastX, toastY, toastW, toastH);
	undoToastBtn.setBounds(toastX + toastW - 72, toastY + 4, 66, toastH - 8);
}

//==============================================================================

juce::Rectangle<int> MainComponent::sidebarOpenBounds(int deckIndex) const
{
	// Plan 11 (H33): open over the target deck (deck 1 left, deck 2 right),
	// keeping the mixer column (200 px) and the opposite deck visible, starting
	// below the zoomed waveforms.
	constexpr int kZoomBaseH       = 75;
	constexpr int kZoomGrowDivisor = 32;
	constexpr int kDeckBaseY       = 150;
	constexpr int kDeckGrowDivisor = 16;
	constexpr int kMixerW          = 200;
	juce::ignoreUnused(kZoomBaseH, kZoomGrowDivisor);

	const int deckY = kDeckBaseY + getHeight() / kDeckGrowDivisor;
	const int w = juce::jmax(220, (getWidth() - kMixerW) / 2);
	const int h = juce::jmax(100, getHeight() - deckY);

	if (deckIndex == 0)
		return { 0, deckY, w, h };
	return { getWidth() - w, deckY, w, h };
}

juce::Rectangle<int> MainComponent::sidebarClosedBounds(int deckIndex) const
{
	constexpr int kDeckBaseY       = 150;
	constexpr int kDeckGrowDivisor = 16;
	constexpr int kMixerW          = 200;

	const int deckY = kDeckBaseY + getHeight() / kDeckGrowDivisor;
	const int w = juce::jmax(220, (getWidth() - kMixerW) / 2);
	const int h = juce::jmax(100, getHeight() - deckY);

	if (deckIndex == 0)
		return { -w, deckY, w, h };       // off-screen left
	return { getWidth(), deckY, w, h };   // off-screen right
}

void MainComponent::openSidebar(int deckIndex)
{
	if (deckIndex != 0 && deckIndex != 1) return;
	DeckLibrarySidebar* target = (deckIndex == 0 ? sidebar1.get() : sidebar2.get());
	DeckLibrarySidebar* other  = (deckIndex == 0 ? sidebar2.get() : sidebar1.get());
	if (target == nullptr) return;

	// Mutual exclusion: close the peer first.
	const int otherIdx = (deckIndex == 0) ? 1 : 0;
	if (other != nullptr && sidebarOpen[otherIdx])
		closeSidebar(otherIdx);

	sidebarOpen[deckIndex] = true;
	target->setBounds(sidebarClosedBounds(deckIndex));
	target->setVisible(true);
	target->toFront(false);
	juce::Desktop::getInstance().getAnimator().animateComponent(
		target, sidebarOpenBounds(deckIndex), 1.0f, 220, false, 1.0, 0.0);
}

void MainComponent::closeSidebar(int deckIndex)
{
	if (deckIndex != 0 && deckIndex != 1) return;
	DeckLibrarySidebar* target = (deckIndex == 0 ? sidebar1.get() : sidebar2.get());
	if (target == nullptr || ! sidebarOpen[deckIndex]) return;

	sidebarOpen[deckIndex] = false;
	juce::Desktop::getInstance().getAnimator().animateComponent(
		target, sidebarClosedBounds(deckIndex), 1.0f, 220, false, 1.0, 0.0);

	// Plan 11 (H33): check isOpen flag before hiding so rapid reopen never disappears.
	juce::Component::SafePointer<MainComponent> safeSelf(this);
	juce::Timer::callAfterDelay(240, [safeSelf, deckIndex]() {
		auto* self = safeSelf.getComponent();
		if (self == nullptr) return;
		if (self->sidebarOpen[deckIndex]) return;
		auto* s = (deckIndex == 0 ? self->sidebar1.get() : self->sidebar2.get());
		if (s != nullptr) s->setVisible(false);
	});
}

//==============================================================================
// Settings panel

juce::Rectangle<int> MainComponent::settingsPanelOpenBounds() const
{
	return { 0, 0, getWidth(), juce::jmin(getHeight(), 480) };
}

juce::Rectangle<int> MainComponent::settingsPanelClosedBounds() const
{
	return { 0, -480, getWidth(), 480 };
}

void MainComponent::openSettings()
{
	if (settingsPanel == nullptr) return;
	if (settingsOpen) return;

	settingsOpen = true;
	settingsPanel->setBounds(settingsPanelClosedBounds());
	settingsPanel->setVisible(true);
	settingsPanel->toFront(false);
	juce::Desktop::getInstance().getAnimator().animateComponent(
		settingsPanel.get(), settingsPanelOpenBounds(), 1.0f, 220, false, 1.0, 0.0);
}

void MainComponent::closeSettings()
{
	if (settingsPanel == nullptr || ! settingsOpen) return;

	settingsOpen = false;
	juce::Desktop::getInstance().getAnimator().animateComponent(
		settingsPanel.get(), settingsPanelClosedBounds(), 1.0f, 220, false, 1.0, 0.0);

	// Plan 11 (H33): check settingsOpen flag before hiding so rapid reopen never disappears.
	juce::Component::SafePointer<MainComponent> safeSelf(this);
	juce::Timer::callAfterDelay(240, [safeSelf]() {
		auto* self = safeSelf.getComponent();
		if (self == nullptr || self->settingsOpen) return;
		if (self->settingsPanel != nullptr) self->settingsPanel->setVisible(false);
	});
}

void MainComponent::toggleCue(int deckIndex)
{
	if (deckIndex != 0 && deckIndex != 1)
		return;

	audioEngine.toggleHeadphoneCue(deckIndex);
	deckGUI1.setCueActive(audioEngine.isDeckInHeadphones(0));
	deckGUI2.setCueActive(audioEngine.isDeckInHeadphones(1));
}

void MainComponent::startCuePreview(int deckIndex)
{
	if (deckIndex != 0 && deckIndex != 1)
		return;

	audioEngine.setCuePreview(deckIndex, true);
	deckGUI1.setCueActive(audioEngine.isDeckInHeadphones(0));
	deckGUI2.setCueActive(audioEngine.isDeckInHeadphones(1));
}

void MainComponent::stopCuePreview(int deckIndex)
{
	if (deckIndex != 0 && deckIndex != 1)
		return;

	audioEngine.setCuePreview(deckIndex, false);
	deckGUI1.setCueActive(audioEngine.isDeckInHeadphones(0));
	deckGUI2.setCueActive(audioEngine.isDeckInHeadphones(1));
}

void MainComponent::updateHeadphoneDeviceStatus()
{
	auto* masterDev = deviceManager.getCurrentAudioDevice();
	auto* hpDev     = cueDeviceManager.getCurrentAudioDevice();

	const bool use34 = audioEngine.getUseOutputs34ForHeadphones();
	const int masterOutCount = (masterDev != nullptr) ? masterDev->getActiveOutputChannels().countNumberOfSetBits() : 0;

	bool available = false;
	juce::String warning;

	if (use34)
	{
		available = (masterOutCount >= 4);
		if (! available)
			warning = "Master device has fewer than 4 active outputs. Enable outputs 3/4 or select a separate headphone device.";
	}
	else
	{
		available = (hpDev != nullptr && hpDev->getActiveOutputChannels().countNumberOfSetBits() > 0);
		if (! available)
		{
			warning = "No headphone output device selected.";
		}
		else if (masterDev != nullptr && masterDev->getName() == hpDev->getName()
		         && masterDev->getActiveOutputChannels().intersects(hpDev->getActiveOutputChannels()))
		{
			warning = "Warning: Headphones and Master share the same outputs. The audience will hear your cue!";
		}
	}

	deckGUI1.setHeadphoneDeviceAvailable(available);
	deckGUI2.setHeadphoneDeviceAvailable(available);
	deckGUI1.setCueActive(audioEngine.isDeckInHeadphones(0));
	deckGUI2.setCueActive(audioEngine.isDeckInHeadphones(1));

	if (settingsPanel != nullptr)
		settingsPanel->setHeadphoneWarning(warning);
}

void MainComponent::tryReconnectSavedMidiDevices()
{
	// Input device: check if active disappeared first, release held actions.
	const auto inDevices = juce::MidiInput::getAvailableDevices();
	const auto activeInId = midiMapper.getActiveDeviceIdentifier();
	if (activeInId.isNotEmpty())
	{
		bool stillPresent = false;
		for (const auto& d : inDevices)
			if (d.identifier == activeInId) { stillPresent = true; break; }
		if (! stillPresent)
		{
			midiMapper.closeDevice(); // releases held actions (CUE, Shift, etc.)
		}
	}

	if (midiMapper.getActiveDeviceIdentifier().isEmpty())
	{
		const auto savedId   = AppSettings::loadMidiDeviceId();
		const auto savedName = AppSettings::loadMidiDeviceName();
		juce::String matchId;
		for (const auto& d : inDevices)
			if (savedId.isNotEmpty() && d.identifier == savedId) { matchId = d.identifier; break; }
		if (matchId.isEmpty() && savedName.isNotEmpty())
		{
			for (const auto& d : inDevices)
				if (d.name == savedName) { matchId = d.identifier; break; }
		}
		if (matchId.isNotEmpty())
			midiMapper.openDevice(matchId);
	}

	// Output device: reconnect by ID first, then name.
	const auto outDevices = juce::MidiOutput::getAvailableDevices();
	const auto activeOutId = midiMapper.getActiveOutputDeviceIdentifier();
	if (activeOutId.isNotEmpty())
	{
		bool stillPresent = false;
		for (const auto& d : outDevices)
			if (d.identifier == activeOutId) { stillPresent = true; break; }
		if (! stillPresent)
			midiMapper.closeOutputDevice();
	}

	if (midiMapper.getActiveOutputDeviceIdentifier().isEmpty())
	{
		const auto savedId   = AppSettings::loadMidiOutputDeviceId();
		const auto savedName = AppSettings::loadMidiOutputDeviceName();
		juce::String matchId;
		for (const auto& d : outDevices)
			if (savedId.isNotEmpty() && d.identifier == savedId) { matchId = d.identifier; break; }
		if (matchId.isEmpty() && savedName.isNotEmpty())
		{
			for (const auto& d : outDevices)
				if (d.name == savedName) { matchId = d.identifier; break; }
		}
		if (matchId.isNotEmpty() && midiMapper.openOutputDevice(matchId))
			forceMidiFeedbackResend = true;
	}
}

void MainComponent::onMidiAction(Midi::MidiActionTarget target, int value, bool isPress)
{
	// Already dispatched onto the UI message thread by MidiMapper.
	// Table-driven conversion into the shared ActionDispatcher (no per-deck switch).
	Control::Action action;
	if (Control::ActionDispatcher::midiTargetToAction(target, value, isPress, action, midiMapper.isShiftHeld()))
		actionDispatcher.perform(action);
}

void MainComponent::timerCallback()
{
	// Release any held keyboard actions (CUE preview, nudge) if the app lost OS focus.
	if (! juce::Process::isForegroundProcess() && keyboardController.hasHeldActions())
		keyboardController.releaseAllHeld();

	// Flush any coalesced jog wheel ticks.
	midiMapper.flushPendingJog();

	const double nowMs = juce::Time::getMillisecondCounterHiRes();

	// Auto-hide undo toast bar after 8 seconds.
	if (undoToastLabel.isVisible() && nowMs >= undoToastExpireMs)
	{
		undoToastLabel.setVisible(false);
		undoToastBtn.setVisible(false);
	}

	// Plan 12 (H35): update shared 4-beat bar phase meter between zoomed waveforms.
	auto computeBarBeat = [](const DJAudioPlayer& p) -> int {
		if (! p.isLoaded()) return -1;
		const double bpm = p.getBeatGrid().bpm;
		if (bpm <= 0.0) return -1;
		const double posSecs = p.getCurrentPositionSeconds();
		const double beat = (posSecs - p.getBeatGrid().gridOffsetSecs) * (bpm / 60.0);
		if (! std::isfinite(beat)) return -1;
		const int bi = (int) std::floor(beat);
		return ((bi % 4) + 4) % 4;
	};
	phaseMeter.setBeats(computeBarBeat(audioEngine.getPlayer(0)),
	                    computeBarBeat(audioEngine.getPlayer(1)));

	// Keep covered-deck mini transport bars synced while a sidebar is open.
	if (sidebarOpen[0] && sidebar1 != nullptr)
	{
		auto& p0 = audioEngine.getPlayer(0);
		const double posSecs = p0.getPositionRelative() * p0.getLengthInSeconds();
		sidebar1->updateCoveredDeckStatus(p0.isPlaying(), juce::String(track::getLengthString(posSecs, false)));
	}
	if (sidebarOpen[1] && sidebar2 != nullptr)
	{
		auto& p1 = audioEngine.getPlayer(1);
		const double posSecs = p1.getPositionRelative() * p1.getLengthInSeconds();
		sidebar2->updateCoveredDeckStatus(p1.isPlaying(), juce::String(track::getLengthString(posSecs, false)));
	}
	const bool blinkOn = ((static_cast<int64_t>(nowMs) / 250) % 2) == 0; // ~2 Hz blink

	const auto activeOutputId = midiMapper.getActiveOutputDeviceIdentifier();
	bool forceSendAll = forceMidiFeedbackResend;
	forceMidiFeedbackResend = false;
	if (activeOutputId.isEmpty()) {
		lastMidiOutputDeviceIdentifier.clear();
	} else if (activeOutputId != lastMidiOutputDeviceIdentifier) {
		forceSendAll = true;
		lastMidiOutputDeviceIdentifier = activeOutputId;
	}

	const bool canSendVu = (nowMs - lastVuFeedbackTimeMs) >= 50.0; // max 20 Hz
	bool sentAnyVu = false;

	MidiFeedbackState currentState;

	for (int deck = 0; deck < 2; ++deck) {
		auto& player = audioEngine.getPlayer(deck);
		auto& gui = (deck == 0 ? deckGUI1 : deckGUI2);

		const double lenSecs = player.getLengthInSeconds();
		const double remSecs = (lenSecs > 0.0) ? (1.0 - player.getPositionRelative()) * lenSecs : 999.0;

		currentState.playing[deck]         = player.isPlaying();
		currentState.cueActive[deck]       = audioEngine.isDeckInHeadphones(deck);
		currentState.beatFxOn[deck]        = gui.isBeatFxOn();
		currentState.loopActive[deck]      = player.isLooping();
		currentState.quantizePending[deck] = gui.getController().hasPendingAction();
		currentState.endNear[deck]         = player.isPlaying() && remSecs <= 30.0;
		currentState.sync[deck]            = beatSyncManager.isSynced(deck);
		currentState.master[deck]          = beatSyncManager.isMaster(deck);
		for (int cueIndex = 0; cueIndex < 6; ++cueIndex)
			currentState.hotCues[deck][cueIndex] = gui.isHotCueSet(cueIndex);

		const float rms = player.getRMSLevel();
		const int mappedRms = juce::jlimit(0, 127,
			static_cast<int>(juce::jmap(rms, -60.0f, 0.0f, 0.0f, 127.0f)));
		currentState.vuValue[deck] = mappedRms;

		const bool playLed = currentState.endNear[deck]
			? (currentState.playing[deck] && blinkOn)
			: currentState.playing[deck];
		const bool prevPlayLed = midiFeedbackState.endNear[deck]
			? (midiFeedbackState.playing[deck] && !blinkOn)
			: midiFeedbackState.playing[deck];

		if (forceSendAll || playLed != prevPlayLed || currentState.endNear[deck])
			midiMapper.sendBoolFeedback(deck == 0 ? Midi::MidiActionTarget::Deck1_Play
				: Midi::MidiActionTarget::Deck2_Play, playLed);

		if (forceSendAll || currentState.cueActive[deck] != midiFeedbackState.cueActive[deck])
			midiMapper.sendBoolFeedback(deck == 0 ? Midi::MidiActionTarget::Deck1_HeadphoneCue
				: Midi::MidiActionTarget::Deck2_HeadphoneCue,
				currentState.cueActive[deck]);

		if (forceSendAll || currentState.beatFxOn[deck] != midiFeedbackState.beatFxOn[deck])
			midiMapper.sendBoolFeedback(deck == 0 ? Midi::MidiActionTarget::Deck1_BeatFxOn
				: Midi::MidiActionTarget::Deck2_BeatFxOn,
				currentState.beatFxOn[deck]);

		const bool loopLed = currentState.quantizePending[deck]
			? blinkOn
			: currentState.loopActive[deck];
		if (forceSendAll || currentState.loopActive[deck] != midiFeedbackState.loopActive[deck]
			|| currentState.quantizePending[deck])
			midiMapper.sendBoolFeedback(deck == 0 ? Midi::MidiActionTarget::Deck1_Reloop
				: Midi::MidiActionTarget::Deck2_Reloop, loopLed);

		if (forceSendAll || currentState.sync[deck] != midiFeedbackState.sync[deck])
			midiMapper.sendBoolFeedback(deck == 0 ? Midi::MidiActionTarget::Deck1_Sync
				: Midi::MidiActionTarget::Deck2_Sync,
				currentState.sync[deck]);

		if (forceSendAll || currentState.master[deck] != midiFeedbackState.master[deck])
			midiMapper.sendBoolFeedback(deck == 0 ? Midi::MidiActionTarget::Deck1_Master
				: Midi::MidiActionTarget::Deck2_Master,
				currentState.master[deck]);

		for (int cueIndex = 0; cueIndex < 6; ++cueIndex) {
			if (forceSendAll || currentState.hotCues[deck][cueIndex] != midiFeedbackState.hotCues[deck][cueIndex]) {
				const bool set = currentState.hotCues[deck][cueIndex];
				const int baseUnified = deck == 0
					? static_cast<int>(Midi::MidiActionTarget::Deck1_HotCue_1)
					: static_cast<int>(Midi::MidiActionTarget::Deck2_HotCue_1);
				const int baseSet = deck == 0
					? static_cast<int>(Midi::MidiActionTarget::Deck1_HotCueSet_1)
					: static_cast<int>(Midi::MidiActionTarget::Deck2_HotCueSet_1);
				const int baseJump = deck == 0
					? static_cast<int>(Midi::MidiActionTarget::Deck1_HotCueJump_1)
					: static_cast<int>(Midi::MidiActionTarget::Deck2_HotCueJump_1);
				midiMapper.sendBoolFeedback(static_cast<Midi::MidiActionTarget>(baseUnified + cueIndex), set);
				midiMapper.sendBoolFeedback(static_cast<Midi::MidiActionTarget>(baseSet + cueIndex), set);
				midiMapper.sendBoolFeedback(static_cast<Midi::MidiActionTarget>(baseJump + cueIndex), set);
			}
		}

		if (forceSendAll || (canSendVu && currentState.vuValue[deck] != midiFeedbackState.vuValue[deck])) {
			midiMapper.sendValueFeedback(deck == 0 ? Midi::MidiActionTarget::Deck1_VuMeter
				: Midi::MidiActionTarget::Deck2_VuMeter,
				mappedRms);
			sentAnyVu = true;
		} else {
			currentState.vuValue[deck] = midiFeedbackState.vuValue[deck];
		}
	}

	if (sentAnyVu)
		lastVuFeedbackTimeMs = nowMs;

	midiFeedbackState = currentState;

	// Repaint only the mixer column when the displayed RMS values change.
	const float rms1 = audioEngine.getPlayer(0).getRMSLevel();
	const float rms2 = audioEngine.getPlayer(1).getRMSLevel();
	if (std::abs(rms1 - lastRms1) > 0.4f || std::abs(rms2 - lastRms2) > 0.4f) {
		lastRms1 = rms1;
		lastRms2 = rms2;
		constexpr int kMixerW    = 200;
		constexpr int kDeckBaseY = 150;
		const int     deckY      = kDeckBaseY + getHeight() / 16;
		repaint(getWidth() / 2 - kMixerW / 2, deckY, kMixerW, getHeight() - deckY);
	}
}

//==============================================================================

/**
 * Implementation of sliderValueChanged method for MainComponent
 *
 * juce::Slider cross fader is compared to the triggered juce::Slider pointer.
 * If the cross fader called this function, calls a setGain method in the
 * DJAudioPlayer instances. The gain set is inversely proportional to the distance
 * of the knob from the deck.
 *
 */
void MainComponent::mouseDown(const juce::MouseEvent& event)
{
	if (!event.mods.isPopupMenu()) return;

	if (event.eventComponent == &crossFader) {
		juce::PopupMenu menu;
		menu.addItem(1, "Reset to centre");
		menu.showMenuAsync(juce::PopupMenu::Options(),
			[this](int result) {
				if (result == 1)
					crossFader.setValue(0.0, juce::sendNotification);
			});
	}

	if (event.eventComponent == &vol1Slider) {
		juce::PopupMenu menu;
		menu.addItem(1, "Reset to maximum");
		menu.showMenuAsync(juce::PopupMenu::Options(),
			[this](int result) {
				if (result == 1)
					vol1Slider.setValue(1.0, juce::sendNotification);
			});
	}

	if (event.eventComponent == &vol2Slider) {
		juce::PopupMenu menu;
		menu.addItem(1, "Reset to maximum");
		menu.showMenuAsync(juce::PopupMenu::Options(),
			[this](int result) {
				if (result == 1)
					vol2Slider.setValue(1.0, juce::sendNotification);
			});
	}

	if (event.eventComponent == &filter1Slider) {
		juce::PopupMenu menu;
		menu.addItem(1, "Reset to centre");
		menu.showMenuAsync(juce::PopupMenu::Options(),
			[this](int result) {
				if (result == 1)
					filter1Slider.setValue(0.0, juce::sendNotification);
			});
	}

	if (event.eventComponent == &filter2Slider) {
		juce::PopupMenu menu;
		menu.addItem(1, "Reset to centre");
		menu.showMenuAsync(juce::PopupMenu::Options(),
			[this](int result) {
				if (result == 1)
					filter2Slider.setValue(0.0, juce::sendNotification);
			});
	}
}

void MainComponent::sliderValueChanged(juce::Slider* slider) {
	Control::Action a;
	if (slider == &crossFader) {
		a.id    = Control::ActionId::Crossfader;
		a.value = Control::crossfaderToNormalized(crossFader.getValue());
		actionDispatcher.perform(a);
	}
	else if (slider == &vol1Slider) {
		a.id    = Control::ActionId::Volume;
		a.deck  = 0;
		a.value = slider->getValue();
		actionDispatcher.perform(a);
	}
	else if (slider == &vol2Slider) {
		a.id    = Control::ActionId::Volume;
		a.deck  = 1;
		a.value = slider->getValue();
		actionDispatcher.perform(a);
	}
	else if (slider == &filter1Slider) {
		a.id    = Control::ActionId::Filter;
		a.deck  = 0;
		a.value = Control::filterToNormalized(slider->getValue());
		actionDispatcher.perform(a);
	}
	else if (slider == &filter2Slider) {
		a.id    = Control::ActionId::Filter;
		a.deck  = 1;
		a.value = Control::filterToNormalized(slider->getValue());
		actionDispatcher.perform(a);
	}
}

//==============================================================================

void MainComponent::focusLost(FocusChangeType)
{
	keyboardController.releaseAllHeld();
}

int MainComponent::getOpenSidebarIndex() const noexcept
{
	if (sidebarOpen[0]) return 0;
	if (sidebarOpen[1]) return 1;
	return -1;
}

bool MainComponent::isAnyDeckPlaying() const noexcept
{
	return deckGUI1.isDeckPlaying() || deckGUI2.isDeckPlaying();
}

void MainComponent::showUndoToast(const juce::String& message, bool isLibrary, int deckIdx)
{
	lastUndoWasLibrary = isLibrary;
	lastUndoDeckIndex = deckIdx;
	undoToastLabel.setText("  " + message + " \u2013 Undo", juce::dontSendNotification);
	undoToastLabel.setVisible(true);
	undoToastBtn.setVisible(true);
	undoToastLabel.toFront(false);
	undoToastBtn.toFront(false);
	undoToastExpireMs = juce::Time::getMillisecondCounterHiRes() + 8000.0;
}

track MainComponent::resolveLibraryDragSource(const juce::var& description) const
{
	const juce::String desc = description.toString();
	if (desc.isEmpty())
		return {};

	const auto parts = juce::StringArray::fromTokens(desc, "|", "");
	if (parts.size() >= 3)
	{
		const juce::String identity = parts[2];
		if (identity.isNotEmpty())
		{
			track found = library.findTrackByIdentity(identity);
			if (found.identity.isNotEmpty())
				return found;
		}
		const int folderIdx = parts[0].getIntValue();
		const int trackIdx  = parts[1].getIntValue();
		return library.getTrack(folderIdx, trackIdx);
	}
	return {};
}

void MainComponent::saveDeckQueue(int deckIndex)
{
	const auto tracks = (deckIndex == 0) ? deckGUI1.getQueueTracks() : deckGUI2.getQueueTracks();
	juce::StringArray ids, urls, titles, hashes;
	juce::Array<double> lengths, bpms;
	for (const auto& t : tracks)
	{
		ids.add(t.identity);
		urls.add(t.url.toString(false));
		titles.add(t.title);
		lengths.add(t.lengthInSeconds);
		hashes.add(t.fileHash);
		bpms.add(t.bpm);
	}
	AppSettings::saveQueueState(deckIndex, ids, urls, titles, lengths, hashes, bpms);
}

void MainComponent::offerRestoreSavedQueues()
{
	std::vector<track> q0, q1;
	auto loadOne = [](int idx, std::vector<track>& out) {
		juce::StringArray ids, urls, titles, hashes;
		juce::Array<double> lengths, bpms;
		const int n = AppSettings::loadQueueState(idx, ids, urls, titles, lengths, hashes, bpms);
		for (int i = 0; i < n; ++i)
		{
			track t;
			t.identity = ids[i];
			t.url = juce::URL(urls[i]);
			t.title = titles[i];
			t.lengthInSeconds = lengths[i];
			t.fileHash = hashes[i];
			t.bpm = bpms[i];
			out.push_back(std::move(t));
		}
	};
	loadOne(0, q0);
	loadOne(1, q1);
	if (q0.empty() && q1.empty())
		return;

	const int total = (int) (q0.size() + q1.size());
	juce::Component::SafePointer<MainComponent> safe(this);
	juce::AlertWindow::showOkCancelBox(
		juce::AlertWindow::QuestionIcon,
		"Restore queue",
		"Restore " + juce::String(total) + " queued track" + (total == 1 ? "" : "s")
		    + " from your last session?",
		"Restore",
		"Clear",
		this,
		juce::ModalCallbackFunction::create([safe, q0 = std::move(q0), q1 = std::move(q1)](int result) {
			auto* self = safe.getComponent();
			if (self == nullptr)
				return;
			if (result == 1)
			{
				self->deckGUI1.setQueueTracks(q0);
				self->deckGUI2.setQueueTracks(q1);
			}
			else
			{
				self->saveDeckQueue(0);
				self->saveDeckQueue(1);
			}
		}));
}

void MainComponent::updateShortcutTooltips()
{
	using S = Control::ShortcutId;
	crossFader.setTooltip(
		"Crossfader - left = Deck 1 only, centre = equal mix, right = Deck 2 only (right-click to reset) ("
		+ keyboardController.getDisplayKey(S::Global_CrossfaderLeft) + " / "
		+ keyboardController.getDisplayKey(S::Global_CrossfaderRight) + ")");
	settingsButton.setTooltip(
		keyboardController.formatTooltip(S::Global_OpenSettings, "Audio & app settings"));
	deckGUI1.updateShortcutTooltips(keyboardController);
	deckGUI2.updateShortcutTooltips(keyboardController);
}

void MainComponent::handleGlobalShortcut(Control::ShortcutId id)
{
	using S = Control::ShortcutId;
	switch (id)
	{
		case S::Global_ToggleLibrary:
		{
			const int openIdx = getOpenSidebarIndex();
			if (openIdx >= 0) closeSidebar(openIdx);
			else openSidebar(0);
			break;
		}
		case S::Global_BrowseUp:
		case S::Global_BrowseDown:
		{
			int openIdx = getOpenSidebarIndex();
			if (openIdx < 0) { openSidebar(0); openIdx = 0; }
			auto* sb = (openIdx == 1) ? sidebar2.get() : sidebar1.get();
			if (sb != nullptr)
				sb->moveSelection(id == S::Global_BrowseUp ? -1 : 1);
			break;
		}
		case S::Global_Search:
		{
			int openIdx = getOpenSidebarIndex();
			if (openIdx < 0) { openSidebar(0); openIdx = 0; }
			auto* sb = (openIdx == 1) ? sidebar2.get() : sidebar1.get();
			if (sb != nullptr)
				sb->focusSearch();
			break;
		}
		case S::Global_CrossfaderLeft:
		case S::Global_CrossfaderRight:
		{
			const double step = (id == S::Global_CrossfaderLeft)
				? -Control::KeyboardController::kCrossfaderStep
				:  Control::KeyboardController::kCrossfaderStep;
			const double next = juce::jlimit(-1.0, 1.0, actionDispatcher.getCrossfader() + step);
			Control::Action a;
			a.id    = Control::ActionId::Crossfader;
			a.value = Control::crossfaderToNormalized(next);
			actionDispatcher.perform(a);
			break;
		}
		case S::Global_RemoveTrack:
		{
			const int openIdx = getOpenSidebarIndex();
			auto* sb = (openIdx == 1) ? sidebar2.get() : (openIdx == 0 ? sidebar1.get() : nullptr);
			if (sb != nullptr)
				sb->removeSelectedTrackWithConfirm();
			break;
		}
		case S::Global_ClosePanel:
		{
			if (settingsOpen)
				closeSettings();
			else
			{
				const int openIdx = getOpenSidebarIndex();
				if (openIdx >= 0) closeSidebar(openIdx);
			}
			grabKeyboardFocus();
			break;
		}
		case S::Global_OpenSettings:
		{
			if (settingsOpen)
				closeSettings();
			else
				openSettings();
			break;
		}
		case S::Global_ShowShortcuts:
			KeyboardMappingsPanel::showShortcutsOverview(keyboardController, this);
			break;
		default:
			break;
	}
}

void MainComponent::applySharedZoom(double windowSeconds)
{
	const double clamped = juce::jlimit(ZoomedWaveform::kMinWindowSeconds,
	                                    ZoomedWaveform::kMaxWindowSeconds,
	                                    windowSeconds);
	zoomedDisplay1.setWindowSeconds(clamped);
	zoomedDisplay2.setWindowSeconds(clamped);
}

//==============================================================================



