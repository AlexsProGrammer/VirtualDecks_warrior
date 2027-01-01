#include "MainComponent.h"
#include "core/effects/FxSettings.h"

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
	addAndMakeVisible(crossFader);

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

	addChildComponent(*sidebar1);
	addChildComponent(*sidebar2);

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
	deckGUI1.setStartAtFirstHotCue(startAtFirstHotCueSetting);
	deckGUI2.setStartAtFirstHotCue(startAtFirstHotCueSetting);

	// Main mixer column headphone controls (volume & cue/master mix).
	cueMixSlider.setRange(0.0, 1.0, 0.0);
	cueMixSlider.setValue(savedCueMix, juce::dontSendNotification);
	cueMixSlider.setColour(juce::Slider::rotarySliderFillColourId, UI::deck2Accent);
	cueMixSlider.setColour(juce::Slider::thumbColourId, juce::Colours::white);
	cueMixSlider.setTooltip("Cue / Master headphone mix (left = cue, right = master)");
	cueMixSlider.onValueChange = [this]()
	{
		audioEngine.setCueMasterMix((float) cueMixSlider.getValue());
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
	juce::String savedDevice = AppSettings::loadMidiDeviceId();
	juce::String fileDeviceId;
	midiMapper.setMappings(MidiMappings::loadMappings(fileDeviceId));
	if (savedDevice.isNotEmpty()) {
		bool opened = midiMapper.openDevice(savedDevice);
		DBG("MidiMapper opened saved device: " << (opened ? juce::String("yes (") + savedDevice + ")"
			    : "NO — device not found"));
		if (!opened)
			AppSettings::saveMidiDeviceId({});
	}
	if (midiMapper.getActiveDeviceIdentifier().isEmpty()) {
		DBG("MidiMapper: no active MIDI input device");
	}

	// Settings panel (hidden off-screen until the gear button is pressed).
	// Provides callbacks for when the user adjusts the volume sliders.
	settingsPanel = std::make_unique<SettingsPanel>(
		deviceManager,
		cueDeviceManager,
		midiMapper,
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
	addChildComponent(*settingsPanel);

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

	// Wire decks into the beat-sync manager (decks already know about it via
	// constructor injection in MainComponent.h).
	beatSyncManager.setDeck(0, &audioEngine.getPlayer(0), &deckGUI1);
	beatSyncManager.setDeck(1, &audioEngine.getPlayer(1), &deckGUI2);

	// Wire EQ filter chain lock callbacks: when one deck's knob changes and a band
	// is locked, mirror the value to the other deck using delta-based movement.
	// When chain is locked, moving one knob by a delta from its baseline causes the
	// other knob to move by the same delta (in opposite direction) from its baseline.
	// This preserves the relative offset between knobs regardless of their absolute values.
	auto filterChangedCb = [this](int deckIdx, int band, double value) {
		if (band < 0 || band > 2 || !filterChainLocked[band]) return;
		
		// Calculate delta from baseline for the moving deck
		double delta = value - chainBaseline[deckIdx][band];
		
		// Apply inverse delta to the other deck
		int otherIdx = deckIdx == 0 ? 1 : 0;
		double mirrorVal = chainBaseline[otherIdx][band] - delta;
		
		// Clamp to valid range and apply
		mirrorVal = juce::jlimit(0.01, 2.0, mirrorVal);
		(deckIdx == 0 ? deckGUI2 : deckGUI1).setFilterValue(band, mirrorVal);
	};
	deckGUI1.onFilterValueChanged = [filterChangedCb](int b, double v) { filterChangedCb(0, b, v); };
	deckGUI2.onFilterValueChanged = [filterChangedCb](int b, double v) { filterChangedCb(1, b, v); };

	// Wire chain lock button clicks: toggle the shared lock state, capture baselines, and update visuals.
	// When a chain is locked, store the current position of both knobs so delta-based mirroring works correctly.
	auto chainClickCb = [this](int band) {
		if (band < 0 || band > 2) return;
		
		// Toggle lock state
		filterChainLocked[band] = !filterChainLocked[band];
		
		// If just locked, capture current baseline values from both decks
		if (filterChainLocked[band]) {
			chainBaseline[0][band] = deckGUI1.getFilterValue(band);
			chainBaseline[1][band] = deckGUI2.getFilterValue(band);
		}
		
		// Update both decks' button visuals
		deckGUI1.setChainButtonState(band, filterChainLocked[band]);
		deckGUI2.setChainButtonState(band, filterChainLocked[band]);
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

	// Tooltips for the central mixer column.
	crossFader.setTooltip("Crossfader - left = Deck 1 only, centre = equal mix, right = Deck 2 only (right-click to reset)");
	vol1Slider.setTooltip("Deck 1 volume (right-click to reset to full)");
	vol2Slider.setTooltip("Deck 2 volume (right-click to reset to full)");
	filter1Slider.setTooltip("Deck 1 filter sweep - turn left for low-pass, right for high-pass (right-click to reset)");
	filter2Slider.setTooltip("Deck 2 filter sweep - turn left for low-pass, right for high-pass (right-click to reset)");
	settingsButton.setTooltip("Audio settings - configure master and headphone output devices");

	startTimer(33); // ~30 fps repaint for volume meters

	formatManager.registerBasicFormats();

	getLookAndFeel().setColour(juce::ResizableWindow::backgroundColourId, UI::bgRoot);

	crossFader.setLookAndFeel(&customLookAndFeel);
	library.setLookAndFeel(&customLookAndFeel);
	library.addKeyListener(this);
	addKeyListener(this);
	setWantsKeyboardFocus(true);
}

/**
 * Implementation of a destructor for MainComponent
 *
 * Shuts down the audio device and clears the audio source.
 */
MainComponent::~MainComponent()
{
	stopTimer();
	cueDeviceManager.removeAudioCallback(&cueCallback);
	midiMapper.closeDevice();
	shutdownAudio();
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

	// ── Waveform strips - full width ──────────────────────────────────────────
	zoomedDisplay1.setBounds(0, 0,     getWidth(), zoomH);
	zoomedDisplay2.setBounds(0, zoomH, getWidth(), zoomH);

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
		if (s->isVisible())
			s->setBounds(sidebarOpenBounds(idx));
		else
			s->setBounds(sidebarClosedBounds(idx));
	};
	fitSidebar(sidebar1.get(), 0);
	fitSidebar(sidebar2.get(), 1);
}

//==============================================================================

juce::Rectangle<int> MainComponent::sidebarOpenBounds(int deckIndex) const
{
	const int w = getWidth() / 2;
	const int h = getHeight();
	// Deck 0 (left) → sidebar opens on the RIGHT half. Deck 1 (right) → LEFT half.
	if (deckIndex == 0)
		return { getWidth() - w, 0, w, h };
	return { 0, 0, w, h };
}

juce::Rectangle<int> MainComponent::sidebarClosedBounds(int deckIndex) const
{
	const int w = getWidth() / 2;
	const int h = getHeight();
	if (deckIndex == 0)
		return { getWidth(), 0, w, h };   // off-screen right
	return { -w, 0, w, h };               // off-screen left
}

void MainComponent::openSidebar(int deckIndex)
{
	DeckLibrarySidebar* target = (deckIndex == 0 ? sidebar1.get() : sidebar2.get());
	DeckLibrarySidebar* other  = (deckIndex == 0 ? sidebar2.get() : sidebar1.get());
	if (target == nullptr) return;

	// Mutual exclusion: close the peer first.
	if (other != nullptr && other->isVisible())
		closeSidebar(deckIndex == 0 ? 1 : 0);

	target->setBounds(sidebarClosedBounds(deckIndex));
	target->setVisible(true);
	target->toFront(false);
	juce::Desktop::getInstance().getAnimator().animateComponent(
		target, sidebarOpenBounds(deckIndex), 1.0f, 220, false, 1.0, 0.0);
}

void MainComponent::closeSidebar(int deckIndex)
{
	DeckLibrarySidebar* target = (deckIndex == 0 ? sidebar1.get() : sidebar2.get());
	if (target == nullptr || ! target->isVisible()) return;

	juce::Desktop::getInstance().getAnimator().animateComponent(
		target, sidebarClosedBounds(deckIndex), 1.0f, 220, false, 1.0, 0.0);

	// Defer hiding until the slide-out finishes.
	juce::Component::SafePointer<DeckLibrarySidebar> safe(target);
	juce::Timer::callAfterDelay(240, [safe]() {
		if (auto* s = safe.getComponent()) s->setVisible(false);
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
	if (settingsPanel->isVisible()) return;

	settingsPanel->setBounds(settingsPanelClosedBounds());
	settingsPanel->setVisible(true);
	settingsPanel->toFront(false);
	juce::Desktop::getInstance().getAnimator().animateComponent(
		settingsPanel.get(), settingsPanelOpenBounds(), 1.0f, 220, false, 1.0, 0.0);
}

void MainComponent::closeSettings()
{
	if (settingsPanel == nullptr || !settingsPanel->isVisible()) return;

	juce::Desktop::getInstance().getAnimator().animateComponent(
		settingsPanel.get(), settingsPanelClosedBounds(), 1.0f, 220, false, 1.0, 0.0);

	juce::Component::SafePointer<SettingsPanel> safe(settingsPanel.get());
	juce::Timer::callAfterDelay(240, [safe]() {
		if (auto* p = safe.getComponent()) p->setVisible(false);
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

void MainComponent::onMidiAction(Midi::MidiActionTarget target, int value, bool isPress)
{
	// Already dispatched onto the UI message thread by MidiMapper.
	const double normalized = juce::jlimit(0.0, 1.0, value / 127.0);
	const double cross = juce::jlimit(-1.0, 1.0, value / 127.0 * 2.0 - 1.0);
	const double filterValue = juce::jlimit(-20000.0, 20000.0, value / 127.0 * 40000.0 - 20000.0);
	const double speedValue = juce::jlimit(0.5, 1.5, value / 127.0 * 1.0 + 0.5);

	switch (target)
		{
			case Midi::MidiActionTarget::Deck1_Play:
				deckGUI1.triggerPlayStop();
				break;
			case Midi::MidiActionTarget::Deck2_Play:
				deckGUI2.triggerPlayStop();
				break;
			case Midi::MidiActionTarget::Deck1_HeadphoneCue:
				toggleCue(0);
				break;
			case Midi::MidiActionTarget::Deck2_HeadphoneCue:
				toggleCue(1);
				break;
			case Midi::MidiActionTarget::Deck1_Cue:
				if (isPress)
					deckGUI1.handleTransportCuePress();
				else
					deckGUI1.handleTransportCueRelease();
				break;
			case Midi::MidiActionTarget::Deck2_Cue:
				if (isPress)
					deckGUI2.handleTransportCuePress();
				else
					deckGUI2.handleTransportCueRelease();
				break;
			case Midi::MidiActionTarget::Deck1_HotCueSet_1:
				deckGUI1.setHotCue(0);
				break;
			case Midi::MidiActionTarget::Deck1_HotCueSet_2:
				deckGUI1.setHotCue(1);
				break;
			case Midi::MidiActionTarget::Deck1_HotCueSet_3:
				deckGUI1.setHotCue(2);
				break;
			case Midi::MidiActionTarget::Deck1_HotCueSet_4:
				deckGUI1.setHotCue(3);
				break;
			case Midi::MidiActionTarget::Deck1_HotCueSet_5:
				deckGUI1.setHotCue(4);
				break;
			case Midi::MidiActionTarget::Deck1_HotCueSet_6:
				deckGUI1.setHotCue(5);
				break;
			case Midi::MidiActionTarget::Deck1_HotCueJump_1:
				deckGUI1.jumpToHotCue(0);
				break;
			case Midi::MidiActionTarget::Deck1_HotCueJump_2:
				deckGUI1.jumpToHotCue(1);
				break;
			case Midi::MidiActionTarget::Deck1_HotCueJump_3:
				deckGUI1.jumpToHotCue(2);
				break;
			case Midi::MidiActionTarget::Deck1_HotCueJump_4:
				deckGUI1.jumpToHotCue(3);
				break;
			case Midi::MidiActionTarget::Deck1_HotCueJump_5:
				deckGUI1.jumpToHotCue(4);
				break;
			case Midi::MidiActionTarget::Deck1_HotCueJump_6:
				deckGUI1.jumpToHotCue(5);
				break;
			case Midi::MidiActionTarget::Deck2_HotCueSet_1:
				deckGUI2.setHotCue(0);
				break;
			case Midi::MidiActionTarget::Deck2_HotCueSet_2:
				deckGUI2.setHotCue(1);
				break;
			case Midi::MidiActionTarget::Deck2_HotCueSet_3:
				deckGUI2.setHotCue(2);
				break;
			case Midi::MidiActionTarget::Deck2_HotCueSet_4:
				deckGUI2.setHotCue(3);
				break;
			case Midi::MidiActionTarget::Deck2_HotCueSet_5:
				deckGUI2.setHotCue(4);
				break;
			case Midi::MidiActionTarget::Deck2_HotCueSet_6:
				deckGUI2.setHotCue(5);
				break;
			case Midi::MidiActionTarget::Deck2_HotCueJump_1:
				deckGUI2.jumpToHotCue(0);
				break;
			case Midi::MidiActionTarget::Deck2_HotCueJump_2:
				deckGUI2.jumpToHotCue(1);
				break;
			case Midi::MidiActionTarget::Deck2_HotCueJump_3:
				deckGUI2.jumpToHotCue(2);
				break;
			case Midi::MidiActionTarget::Deck2_HotCueJump_4:
				deckGUI2.jumpToHotCue(3);
				break;
			case Midi::MidiActionTarget::Deck2_HotCueJump_5:
				deckGUI2.jumpToHotCue(4);
				break;
			case Midi::MidiActionTarget::Deck2_HotCueJump_6:
				deckGUI2.jumpToHotCue(5);
				break;
			case Midi::MidiActionTarget::Deck1_Volume:
				vol1Slider.setValue(normalized, juce::sendNotification);
				break;
			case Midi::MidiActionTarget::Deck2_Volume:
				vol2Slider.setValue(normalized, juce::sendNotification);
				break;
			case Midi::MidiActionTarget::Deck1_Filter:
				filter1Slider.setValue(filterValue, juce::sendNotification);
				break;
			case Midi::MidiActionTarget::Deck2_Filter:
				filter2Slider.setValue(filterValue, juce::sendNotification);
				break;
			case Midi::MidiActionTarget::Deck1_EqLow:
				deckGUI1.setFilterValue(0, juce::jlimit(0.0, 2.0, normalized * 2.0));
				break;
			case Midi::MidiActionTarget::Deck1_EqMid:
				deckGUI1.setFilterValue(1, juce::jlimit(0.0, 2.0, normalized * 2.0));
				break;
			case Midi::MidiActionTarget::Deck1_EqHigh:
				deckGUI1.setFilterValue(2, juce::jlimit(0.0, 2.0, normalized * 2.0));
				break;
			case Midi::MidiActionTarget::Deck1_JogWheel:
			{
				double current = audioEngine.getPlayer(0).getPositionRelative();
				double delta = (value - 64) * 0.001;
				audioEngine.getPlayer(0).setPositionRelative(juce::jlimit(0.0, 1.0, current + delta));
				break;
			}
			case Midi::MidiActionTarget::Deck1_BeatFxOn:
				if (value > 0)
					deckGUI1.triggerBeatFxOn();
				break;
			case Midi::MidiActionTarget::Deck1_BeatFxWet:
				deckGUI1.setBeatFxWet(normalized);
				break;
			case Midi::MidiActionTarget::Deck1_LoopIn:
				if (value > 0)
					deckGUI1.triggerLoopIn();
				break;
			case Midi::MidiActionTarget::Deck1_LoopOut:
				if (value > 0)
					deckGUI1.triggerLoopOut();
				break;
			case Midi::MidiActionTarget::Deck1_Reloop:
				if (value > 0)
					deckGUI1.triggerReloop();
				break;
			case Midi::MidiActionTarget::Deck1_Sync:
				if (value > 0)
					deckGUI1.triggerSyncEngage();
				break;
			case Midi::MidiActionTarget::Deck1_Master:
				if (value > 0)
					deckGUI1.triggerMaster();
				break;
			case Midi::MidiActionTarget::Deck2_EqLow:
				deckGUI2.setFilterValue(0, juce::jlimit(0.0, 2.0, normalized * 2.0));
				break;
			case Midi::MidiActionTarget::Deck2_EqMid:
				deckGUI2.setFilterValue(1, juce::jlimit(0.0, 2.0, normalized * 2.0));
				break;
			case Midi::MidiActionTarget::Deck2_EqHigh:
				deckGUI2.setFilterValue(2, juce::jlimit(0.0, 2.0, normalized * 2.0));
				break;
			case Midi::MidiActionTarget::Deck2_JogWheel:
			{
				double current = audioEngine.getPlayer(1).getPositionRelative();
				double delta = (value - 64) * 0.001;
				audioEngine.getPlayer(1).setPositionRelative(juce::jlimit(0.0, 1.0, current + delta));
				break;
			}
			case Midi::MidiActionTarget::Deck2_BeatFxOn:
				if (value > 0)
					deckGUI2.triggerBeatFxOn();
				break;
			case Midi::MidiActionTarget::Deck2_BeatFxWet:
				deckGUI2.setBeatFxWet(normalized);
				break;
			case Midi::MidiActionTarget::Deck2_LoopIn:
				if (value > 0)
					deckGUI2.triggerLoopIn();
				break;
			case Midi::MidiActionTarget::Deck2_LoopOut:
				if (value > 0)
					deckGUI2.triggerLoopOut();
				break;
			case Midi::MidiActionTarget::Deck2_Reloop:
				if (value > 0)
					deckGUI2.triggerReloop();
				break;
			case Midi::MidiActionTarget::Deck2_Sync:
				if (value > 0)
					deckGUI2.triggerSyncEngage();
				break;
			case Midi::MidiActionTarget::Deck2_Master:
				if (value > 0)
					deckGUI2.triggerMaster();
				break;
			case Midi::MidiActionTarget::Crossfader:
				crossFader.setValue(cross, juce::sendNotification);
				break;
			case Midi::MidiActionTarget::Deck1_SpeedRel:
				audioEngine.getPlayer(0).setSpeed(speedValue);
				break;
			case Midi::MidiActionTarget::Deck2_SpeedRel:
				audioEngine.getPlayer(1).setSpeed(speedValue);
				break;
		case Midi::MidiActionTarget::None:
		default:
			break;
	}
}

void MainComponent::timerCallback()
{
	const auto activeOutputId = midiMapper.getActiveOutputDeviceIdentifier();
	bool forceSendAll = false;
	if (activeOutputId.isEmpty()) {
		lastMidiOutputDeviceIdentifier.clear();
	} else if (activeOutputId != lastMidiOutputDeviceIdentifier) {
		forceSendAll = true;
		lastMidiOutputDeviceIdentifier = activeOutputId;
	}

	MidiFeedbackState currentState;

	for (int deck = 0; deck < 2; ++deck) {
		auto& player = audioEngine.getPlayer(deck);
		auto& gui = (deck == 0 ? deckGUI1 : deckGUI2);

		currentState.playing[deck] = player.isPlaying();
		currentState.cueActive[deck] = audioEngine.isDeckInHeadphones(deck);
		currentState.beatFxOn[deck] = gui.isBeatFxOn();
		currentState.loopActive[deck] = player.isLooping();
		currentState.sync[deck] = beatSyncManager.isSynced(deck);
		currentState.master[deck] = beatSyncManager.isMaster(deck);
		for (int cueIndex = 0; cueIndex < 6; ++cueIndex)
			currentState.hotCues[deck][cueIndex] = gui.isHotCueSet(cueIndex);

		const float rms = player.getRMSLevel();
		const int mappedRms = juce::jlimit(0, 127,
			static_cast<int>(juce::jmap(rms, -60.0f, 0.0f, 0.0f, 127.0f)));
		currentState.vuValue[deck] = static_cast<float>(mappedRms);

		if (forceSendAll || currentState.playing[deck] != midiFeedbackState.playing[deck])
			midiMapper.sendBoolFeedback(deck == 0 ? Midi::MidiActionTarget::Deck1_Play
				: Midi::MidiActionTarget::Deck2_Play,
				currentState.playing[deck]);

		if (forceSendAll || currentState.cueActive[deck] != midiFeedbackState.cueActive[deck])
			midiMapper.sendBoolFeedback(deck == 0 ? Midi::MidiActionTarget::Deck1_HeadphoneCue
				: Midi::MidiActionTarget::Deck2_HeadphoneCue,
				currentState.cueActive[deck]);

		if (forceSendAll || currentState.beatFxOn[deck] != midiFeedbackState.beatFxOn[deck])
			midiMapper.sendBoolFeedback(deck == 0 ? Midi::MidiActionTarget::Deck1_BeatFxOn
				: Midi::MidiActionTarget::Deck2_BeatFxOn,
				currentState.beatFxOn[deck]);

		if (forceSendAll || currentState.loopActive[deck] != midiFeedbackState.loopActive[deck])
			midiMapper.sendBoolFeedback(deck == 0 ? Midi::MidiActionTarget::Deck1_Reloop
				: Midi::MidiActionTarget::Deck2_Reloop,
				currentState.loopActive[deck]);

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
				const int base = deck == 0
					? static_cast<int>(Midi::MidiActionTarget::Deck1_HotCueSet_1)
					: static_cast<int>(Midi::MidiActionTarget::Deck2_HotCueSet_1);
				midiMapper.sendBoolFeedback(
					static_cast<Midi::MidiActionTarget>(base + cueIndex),
					currentState.hotCues[deck][cueIndex]);
			}
		}

		midiMapper.sendValueFeedback(deck == 0 ? Midi::MidiActionTarget::Deck1_VuMeter
			: Midi::MidiActionTarget::Deck2_VuMeter,
			mappedRms);
	}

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
	if (slider == &crossFader) {
		double leftG = 1.0, rightG = 1.0;
		AudioEngine::computeCrossfaderGains(crossFader.getValue(), audioEngine.getCrossfaderCurve(), leftG, rightG);
		audioEngine.getPlayer(0).setGain(leftG, false);
		audioEngine.getPlayer(1).setGain(rightG, false);
	}
	else if (slider == &vol1Slider) {
		audioEngine.getPlayer(0).setGain(slider->getValue());
	}
	else if (slider == &vol2Slider) {
		audioEngine.getPlayer(1).setGain(slider->getValue());
	}
	else if (slider == &filter1Slider) {
		audioEngine.getPlayer(0).setFilter(slider->getValue());
	}
	else if (slider == &filter2Slider) {
		audioEngine.getPlayer(1).setFilter(slider->getValue());
	}
}

//==============================================================================

/**
 * Implementation of keyPressed method for MainComponent
 *
 * Checks if the key pressed is the 'd' key.
 * If so calls on the library to delete an item.
 *
 */
bool MainComponent::keyPressed(const juce::KeyPress& key, juce::Component* originatingComponent) {
	juce::ignoreUnused(key, originatingComponent);
	return false;
};

//==============================================================================



