
#include "DeckGUI.h"
#include "../../core/data/AppSettings.h"
#include "../../core/data/FileHasher.h"
#include "../../core/effects/FxFactory.h"
#include "../../core/effects/FxChain.h"
#include "../../core/effects/FxProcessor.h"
#include "../settings/FxParameterModal.h"
#include "../../core/effects/FxSettings.h"
#include "../../core/audio/AudioEngine.h"
#include "../../core/analysis/WaveformBandAnalyzer.h"

//============================================================================================================================================================

/**
 * Implementation of a constructor for DeckGUI
 *
 * In the constructor, binary data of svg assets are parsed in xml elements
 * and further parse into juce::Drawable members to define the appearance of
 * button components. Private data members are being initialized with hard values
 * or passed in references. Initial component configurations are performed here as
 * well
 *
 */
DeckGUI::DeckGUI(DJAudioPlayer* _player, juce::AudioFormatManager& formatManagerToUse, ZoomedWaveform* _zoomedDisplay, Library& _library, juce::Colour _colour, BeatSyncManager* _syncManager, int _deckIndex, AudioEngine* _audioEngine) : player(_player), audioEngine(_audioEngine), waveformDisplay(_colour), zoomedDisplay(_zoomedDisplay), jogWheel(_colour), library(&_library), theme(_colour), syncManager(_syncManager), deckIndex(_deckIndex)
{
	if (audioEngine != nullptr)
		audioEngine->addListener(this);

	// Wire non-UI DeckController callbacks.
	deckController.onSaveHotCues = [this]() {
		scheduleSaveHotCues();
	};
	deckController.onHotCuesChanged = [this]() {
		const auto& hc = deckController.getHotCues();
		waveformDisplay.setCuePoints(hc);
		if (zoomedDisplay != nullptr)
			zoomedDisplay->setCuePoints(hc);
		updateCueButtons();
	};
	deckController.onCuePointChanged = [this]() {
		transportCuePos = deckController.getTransportCuePos();
		transportCuePreviewing = deckController.isCuePreviewing();
		transportCuePreviewActive = transportCuePreviewing;
		updateCuePointBtn();
		updateTransportCueDisplays();
	};
	deckController.queryIsSynced = [this]() {
		return syncManager != nullptr && syncManager->isSynced(deckIndex);
	};
	deckController.queryIsMaster = [this]() {
		return syncManager != nullptr && syncManager->isMaster(deckIndex);
	};
	deckController.onDisengageSync = [this]() {
		if (syncManager != nullptr && syncManager->isSynced(deckIndex))
			syncManager->disengageSync(deckIndex);
	};
	deckController.onAfterJump = [this]() {
		if (syncManager != nullptr)
			syncManager->onAfterJump(deckIndex);
	};
	deckController.onRequestPhaseAlign = [this]() {
		if (syncManager != nullptr)
			syncManager->realignIfSynced(deckIndex);
	};
	deckController.onNudgePhaseOffsetBeats = [this](double deltaBeats) {
		if (syncManager != nullptr)
			syncManager->nudgePhaseOffsetBeats(deckIndex, deltaBeats);
	};
	deckController.onTempoChanged = [this](int, double ratio) {
		setSpeedSliderSilently(ratio);
		const BeatGrid& grid = player->getBeatGrid();
		for (auto* display : displays)
			display->setBeatGrid(grid.bpm, grid.gridOffsetSecs, ratio);
	};
	deckController.hasQueuedTrack = [this]() {
		return queueWidget != nullptr && ! queueWidget->isEmpty();
	};
	deckController.onAutoAdvance = [this]() {
		if (queueWidget != nullptr && ! queueWidget->isEmpty()) {
			auto next = queueWidget->popFront();
			if (next.url.toString(false).isNotEmpty())
				loadDeck(next);
		}
	};

	formatManager = &formatManagerToUse;

	// Phase 2 - Register structural layout containers. Bounds are set in Phase 3 (resized()).
	addAndMakeVisible(topHeaderContainer);
	addAndMakeVisible(waveformContainer);
	addAndMakeVisible(jogWheelContainer);
	addAndMakeVisible(transportContainer);
	addAndMakeVisible(mixerContainer);
	addAndMakeVisible(sidebarContainer);

	// "Loading..." overlay (centred over the waveform area, hidden by default).
	loadingLabel.setJustificationType(juce::Justification::centred);
	loadingLabel.setFont(juce::Font(juce::FontOptions(18.0f)).boldened());
	loadingLabel.setColour(juce::Label::textColourId, theme);
	loadingLabel.setColour(juce::Label::backgroundColourId, UI::bgRoot.withAlpha(0.86f));
	loadingLabel.setVisible(false);
	waveformContainer.addAndMakeVisible(loadingLabel);
	for (auto* label : { &speedLabel, &lbLabel, &mbLabel, &hbLabel }) {
		label->setEditable(false);
		label->setJustificationType(juce::Justification::centred);
	}
	jogWheelContainer.addAndMakeVisible(speedLabel);
	jogWheelContainer.addAndMakeVisible(lbLabel);
	jogWheelContainer.addAndMakeVisible(mbLabel);
	jogWheelContainer.addAndMakeVisible(hbLabel);

	// BPM value and percent labels - live beside the jog wheel, not in the top header.
	bpmValueLabel.setEditable(false);
	bpmValueLabel.setJustificationType(juce::Justification::centred);
	bpmValueLabel.setFont(juce::Font(juce::FontOptions(UI::kFontNormal)).boldened());
	bpmValueLabel.setColour(juce::Label::textColourId, theme);
	bpmValueLabel.setTooltip("Current BPM - click to type a target tempo");
	bpmClickListener.onClick = [this]() { promptTargetBpm(); };
	bpmValueLabel.addMouseListener(&bpmClickListener, false);
	jogWheelContainer.addAndMakeVisible(bpmValueLabel);

	// Plan 13 (M22): large remaining/elapsed time display (click to swap).
	showRemainingTime = AppSettings::loadDeckShowRemainingTime(deckIndex);
	timeClickListener.onClick = [this]() { toggleTimeDisplayMode(); };

	timePrimaryLabel.setEditable(false);
	timePrimaryLabel.setJustificationType(juce::Justification::centred);
	timePrimaryLabel.setFont(juce::Font(juce::FontOptions(UI::kFontNumber)).boldened());
	timePrimaryLabel.setColour(juce::Label::textColourId, UI::textPrimary);
	timePrimaryLabel.setTooltip("Click to switch between remaining and elapsed time");
	timePrimaryLabel.addMouseListener(&timeClickListener, false);
	jogWheelContainer.addAndMakeVisible(timePrimaryLabel);

	timeSecondaryLabel.setEditable(false);
	timeSecondaryLabel.setJustificationType(juce::Justification::centred);
	timeSecondaryLabel.setFont(juce::Font(juce::FontOptions(UI::kFontSmall)));
	timeSecondaryLabel.setColour(juce::Label::textColourId, UI::textSecondary);
	timeSecondaryLabel.setTooltip("Click to switch between remaining and elapsed time");
	timeSecondaryLabel.addMouseListener(&timeClickListener, false);
	jogWheelContainer.addAndMakeVisible(timeSecondaryLabel);

	// Plan 13 (H39): tempo range, key lock, and momentary ±2% nudge buttons.
	tempoRangePercent  = AppSettings::loadTempoRangePercent(deckIndex);
	tempoFaderInverted = AppSettings::loadTempoFaderInverted();

	tempoRangeBtn.setColour(juce::TextButton::buttonColourId, UI::bgCard);
	tempoRangeBtn.setColour(juce::TextButton::textColourOffId, UI::textPrimary);
	tempoRangeBtn.setTooltip("Tempo slider range (±6 / ±10 / ±16 / ±50 %)");
	tempoRangeBtn.addListener(this);
	jogWheelContainer.addAndMakeVisible(tempoRangeBtn);

	keyLockBtn.setColour(juce::TextButton::buttonColourId, UI::bgCard);
	keyLockBtn.setColour(juce::TextButton::buttonOnColourId, theme.withAlpha(0.85f));
	keyLockBtn.setColour(juce::TextButton::textColourOffId, UI::textPrimary);
	keyLockBtn.setColour(juce::TextButton::textColourOnId, UI::bgRoot);
	keyLockBtn.setTooltip("Key Lock - keep musical pitch unchanged when shifting tempo");
	keyLockBtn.addListener(this);
	jogWheelContainer.addAndMakeVisible(keyLockBtn);
	updateKeyLockButtonVisual();

	nudgeMinusListener.owner = this;
	nudgeMinusListener.delta = -0.02;
	tempoNudgeMinusBtn.setColour(juce::TextButton::buttonColourId, UI::bgCard);
	tempoNudgeMinusBtn.setColour(juce::TextButton::textColourOffId, UI::textPrimary);
	tempoNudgeMinusBtn.setTooltip("Nudge tempo -2% while held");
	tempoNudgeMinusBtn.addMouseListener(&nudgeMinusListener, false);
	jogWheelContainer.addAndMakeVisible(tempoNudgeMinusBtn);

	nudgePlusListener.owner = this;
	nudgePlusListener.delta = +0.02;
	tempoNudgePlusBtn.setColour(juce::TextButton::buttonColourId, UI::bgCard);
	tempoNudgePlusBtn.setColour(juce::TextButton::textColourOffId, UI::textPrimary);
	tempoNudgePlusBtn.setTooltip("Nudge tempo +2% while held");
	tempoNudgePlusBtn.addMouseListener(&nudgePlusListener, false);
	jogWheelContainer.addAndMakeVisible(tempoNudgePlusBtn);

	jogWheelContainer.addAndMakeVisible(playButton);
	jogWheelContainer.addAndMakeVisible(speedSlider);

	// Speed deviation label - static strip above the speed slider.
	bpmPercentLabel.setEditable(false);
	bpmPercentLabel.setJustificationType(juce::Justification::centred);
	bpmPercentLabel.setFont(juce::Font(juce::FontOptions(UI::kFontSmall)).boldened());
	bpmPercentLabel.setColour(juce::Label::textColourId, UI::textPrimary);
	bpmPercentLabel.setColour(juce::Label::backgroundColourId, juce::Colours::transparentBlack);
	bpmPercentLabel.setVisible(false);
	jogWheelContainer.addAndMakeVisible(bpmPercentLabel);
	jogWheelContainer.addAndMakeVisible(loadButton);
	waveformContainer.addAndMakeVisible(waveformDisplay);
	jogWheelContainer.addAndMakeVisible(jogWheel);
	jogWheelContainer.addAndMakeVisible(lowBandFilter);
	jogWheelContainer.addAndMakeVisible(midBandFilter);
	jogWheelContainer.addAndMakeVisible(highBandFilter);

	cueButtonImage = juce::Drawable::createFromImageData(BinaryData::iconHeadphone_svg, (size_t)BinaryData::iconHeadphone_svgSize);
	cueButtonImageActive = CustomLookAndFeel::loadIcon(BinaryData::iconHeadphone_svg, theme);
	cueButtonImageHover = CustomLookAndFeel::loadIcon(BinaryData::iconHeadphone_svg, juce::Colours::lightgrey);
	cueButton.setImages(cueButtonImage.get(), cueButtonImageHover.get(), nullptr, nullptr, cueButtonImageActive.get());
	cueButton.setColour(juce::DrawableButton::backgroundColourId,   juce::Colours::transparentBlack);
	cueButton.setColour(juce::DrawableButton::backgroundOnColourId, theme.withAlpha(0.85f));
	cueButton.setClickingTogglesState(false);
	cueButton.addListener(this);
	jogWheelContainer.addAndMakeVisible(cueButton);

	// Transport CUE button - holds to preview from cue point
	cuePointBtn.setColour(juce::TextButton::buttonColourId, juce::Colours::white);
	cuePointBtn.setColour(juce::TextButton::buttonOnColourId, juce::Colours::white.darker(0.2f));
	cuePointBtn.setColour(juce::TextButton::textColourOffId, juce::Colours::black);
	cuePointBtn.setColour(juce::TextButton::textColourOnId, juce::Colours::black);
	cuePointBtn.setClickingTogglesState(false);
	cuePointBtn.getProperties().set("circularOutline", true);
	cuePointBtn.getProperties().set("noRing", true);
	cuePointBtn.getProperties().set("deckThemeColour", (juce::int64) theme.getARGB());
	cuePointBtn.getProperties().set("forceBoldText", true);
	cuePointBtn.setLookAndFeel(&customLookAndFeel);
	cuePointBtn.setTooltip("CUE - press to set/recall cue point; hold to preview from cue");
	cuePointGuard.owner = this;
	cuePointBtn.addMouseListener(&cuePointGuard, false);
	jogWheelContainer.addAndMakeVisible(cuePointBtn);

	// Per-deck queue widget. Double-click or Enter loads and removes the entry.
	queueWidget = std::make_unique<DeckQueue>(theme, [this](const track& t) { loadDeck(t); });
	queueWidget->onQueueChanged = [this]() {
		if (onQueueChanged)
			onQueueChanged();
	};
	mixerContainer.addAndMakeVisible(*queueWidget);

	applyTempoRange(tempoRangePercent, false);
	// Transparent track background so the deck panel shows through (no dark pill fill).
	speedSlider.setColour(juce::Slider::backgroundColourId, juce::Colours::transparentBlack);
	lowBandFilter.setRange(0.0, 2.0);
	midBandFilter.setRange(0.0, 2.0);
	highBandFilter.setRange(0.0, 2.0);
	waveformDisplay.setRange(0, 1);
	if (zoomedDisplay != nullptr)
		zoomedDisplay->setRange(0, 1);
	jogWheel.setRange(0, 1);

	// Plan 12 (H36): direct mouse callbacks (no timer polling for dragging/scratching).
	waveformDisplay.onDragStart = [this]() {
		if (syncManager != nullptr && syncManager->isSynced(deckIndex))
			syncManager->disengageSync(deckIndex);
	};
	waveformDisplay.onSeekRelative = [this](double relPos) {
		player->setPositionRelative(relPos);
	};
	waveformDisplay.onDragEnd = [this]() {
		if (deckController.getState().isPlaying())
			player->start();
	};

	auto wireScratchCallbacks = [this](ZoomedWaveform* wf) {
		if (wf == nullptr) return;
		wf->onDragStart = [this]() {
			if (syncManager != nullptr && syncManager->isSynced(deckIndex))
				syncManager->disengageSync(deckIndex);
			player->setScratchSpeed(0.0);
		};
		wf->onScratchSpeed = [this](double speed) {
			player->setScratchSpeed(speed);
		};
		wf->onDragEnd = [this]() {
			player->stopScratch();
			if (deckController.getState().isPlaying())
				player->start();
		};
	};
	wireScratchCallbacks(zoomedDisplay);
	wireScratchCallbacks(&jogWheel);
	jogWheel.onPitchBend = [this](double bendDelta) {
		player->setPitchBendDelta(bendDelta);
	};

	if (zoomedDisplay != nullptr)
	{
		zoomedDisplay->setPlaybackSnapshotProvider([this]() {
			ZoomedWaveform::PlaybackSnapshot snap;
			if (player != nullptr)
			{
				snap.positionSecs = player->getCurrentPositionSeconds();
				snap.lengthSecs   = player->getLengthInSeconds();
				snap.speedRatio   = player->getSpeedRatio();
				snap.isPlaying    = player->isPlaying();
			}
			return snap;
		});
	}

	lowBandFilter.setValue(1);
	midBandFilter.setValue(1);
	highBandFilter.setValue(1);
	speedSlider.setValue(0.0, juce::dontSendNotification);

	playButton.addListener(this);
	loadButton.addListener(this);
	speedSlider.addListener(this);
	speedSlider.addMouseListener(this, false);

	lowBandFilter.addListener(this);
	lowBandFilter.addMouseListener(this, false);
	midBandFilter.addListener(this);
	midBandFilter.addMouseListener(this, false);
	highBandFilter.addListener(this);
	highBandFilter.addMouseListener(this, false);

	startTimer(33); // 30 fps is imperceptible for waveform updates; halving from 50 Hz reduces render work

	// Initialize transport CUE button visual state (cue is unset at startup)
	updateCuePointBtn();

	for (auto i = 0; i < 6; ++i) {
		cues.push_back(new juce::TextButton());
	}
	for (auto& cue : cues) {
		transportContainer.addAndMakeVisible(cue);
		cue->addListener(this);
		cue->addMouseListener(this, false);
		cue->setLookAndFeel(&customLookAndFeel);
	}

	// Tab buttons for cue/grid/jump/loop/sync switching - these live in the
	// full-height sidebar rail, NOT in the transport content panel.
	sidebarContainer.addAndMakeVisible(cueTabButton);
	sidebarContainer.addAndMakeVisible(gridTabButton);
	sidebarContainer.addAndMakeVisible(jumpTabButton);
	sidebarContainer.addAndMakeVisible(loopTabButton);
	sidebarContainer.addAndMakeVisible(syncTabButton);
	cueTabButton.addListener(this);
	gridTabButton.addListener(this);
	jumpTabButton.addListener(this);
	loopTabButton.addListener(this);
	syncTabButton.addListener(this);
	cueTabButton.setColour(juce::TextButton::buttonColourId, theme.withAlpha(0.8f));
	gridTabButton.setColour(juce::TextButton::buttonColourId, UI::bgRoot);
	jumpTabButton.setColour(juce::TextButton::buttonColourId, UI::bgRoot);
	loopTabButton.setColour(juce::TextButton::buttonColourId, UI::bgRoot);
	syncTabButton.setColour(juce::TextButton::buttonColourId, UI::bgRoot);

	// FX tab buttons (P.FX / B.FX / R.FX) - registered here so the row is built
	// in tab-order. Their colour follows the same pattern as the other tabs.
	sidebarContainer.addAndMakeVisible(padFxTabButton);
	sidebarContainer.addAndMakeVisible(beatFxTabButton);
	sidebarContainer.addAndMakeVisible(releaseFxTabButton);
	padFxTabButton.addListener(this);
	beatFxTabButton.addListener(this);
	releaseFxTabButton.addListener(this);
	padFxTabButton    .setColour(juce::TextButton::buttonColourId, UI::bgRoot);
	beatFxTabButton   .setColour(juce::TextButton::buttonColourId, UI::bgRoot);
	releaseFxTabButton.setColour(juce::TextButton::buttonColourId, UI::bgRoot);

	// Sync tab controls (initially hidden until SYNC tab selected).
	masterToggleBtn.setClickingTogglesState(true);
	masterToggleBtn.addListener(this);
	masterToggleBtn.setColour(juce::TextButton::buttonColourId, UI::bgRoot);
	masterToggleBtn.setColour(juce::TextButton::buttonOnColourId, UI::accentWarning.withAlpha(0.8f));
	masterToggleBtn.setColour(juce::TextButton::textColourOffId, juce::Colours::white);
	masterToggleBtn.setColour(juce::TextButton::textColourOnId, juce::Colours::white);
	masterToggleBtn.setLookAndFeel(&customLookAndFeel);
	transportContainer.addChildComponent(masterToggleBtn);

	syncEngageBtn.setClickingTogglesState(true);
	syncEngageBtn.addListener(this);
	syncEngageBtn.setColour(juce::TextButton::buttonColourId, UI::bgRoot);
	syncEngageBtn.setColour(juce::TextButton::buttonOnColourId, UI::accentPositive.withAlpha(0.85f));
	syncEngageBtn.setColour(juce::TextButton::textColourOffId, juce::Colours::white);
	syncEngageBtn.setColour(juce::TextButton::textColourOnId, juce::Colours::white);
	syncEngageBtn.setLookAndFeel(&customLookAndFeel);
	transportContainer.addChildComponent(syncEngageBtn);

	for (auto* btn : { &multHalfBtn, &multOneBtn, &multTwoBtn }) {
		btn->addListener(this);
		btn->setColour(juce::TextButton::buttonColourId, UI::bgRoot);
		btn->setColour(juce::TextButton::textColourOffId, juce::Colours::white);
		btn->setLookAndFeel(&customLookAndFeel);
		transportContainer.addChildComponent(*btn);
	}

	targetBpmLabel.setEditable(false);
	targetBpmLabel.setJustificationType(juce::Justification::centred);
	targetBpmLabel.setColour(juce::Label::textColourId, theme);
	targetBpmLabel.setFont(juce::Font(juce::FontOptions(12.0f)).boldened());
	transportContainer.addChildComponent(targetBpmLabel);

	syncStatusLabel.setEditable(false);
	syncStatusLabel.setJustificationType(juce::Justification::centred);
	syncStatusLabel.setColour(juce::Label::textColourId, juce::Colours::lightgrey);
	syncStatusLabel.setFont(juce::Font(juce::FontOptions(10.0f)));
	transportContainer.addChildComponent(syncStatusLabel);

	// Fast-sync compact button (always visible near play/load).
	fastSyncBtnImage = juce::Drawable::createFromImageData(BinaryData::iconSyncBolt_svg, (size_t)BinaryData::iconSyncBolt_svgSize);
	fastSyncBtnImageActive = CustomLookAndFeel::loadIcon(BinaryData::iconSyncBolt_svg, UI::accentPositive);
	fastSyncBtnImageHover = CustomLookAndFeel::loadIcon(BinaryData::iconSyncBolt_svg, juce::Colours::lightgrey);
	fastSyncBtn.setImages(fastSyncBtnImage.get(), fastSyncBtnImageHover.get(), nullptr, nullptr, fastSyncBtnImageActive.get());
	fastSyncBtn.setColour(juce::DrawableButton::backgroundColourId,   juce::Colours::transparentBlack);
	fastSyncBtn.setColour(juce::DrawableButton::backgroundOnColourId, UI::accentPositive.withAlpha(0.85f));
	fastSyncBtn.setClickingTogglesState(true);
	fastSyncBtn.addListener(this);
	jogWheelContainer.addAndMakeVisible(fastSyncBtn);

	// Right-click guards: prevent right-click from triggering the 4 jog-wheel buttons.
	// fastSyncGuard also shows a context menu for the sync-reset action.
	playBtnGuard.init(playButton);
	loadBtnGuard.init(loadButton);
	cueBtnGuard .init(cueButton);
	fastSyncGuard.init(fastSyncBtn, [this]()
	{
		if (syncManager == nullptr) return;
		juce::PopupMenu menu;
		menu.addItem(1, "Reset sync (disengage + restore speed)");
		menu.showMenuAsync(juce::PopupMenu::Options{}.withTargetComponent(fastSyncBtn),
			[this](int result)
			{
				if (result == 1)
				{
					syncManager->disengageSync(deckIndex);
					if (syncManager->isMaster(deckIndex))
						syncManager->setMaster(BeatSyncManager::MasterDeck::None);
					syncManager->setSlaveMultiplier(deckIndex, 1.0);
					speedSlider.setValue(0.0, juce::sendNotification);
				}
			});
	});

	// Snap-quantisation combo for sync (1 BAR / 1/2 / 1/4).
	snapBox.addItem("1 BAR",   1);
	snapBox.addItem("1/2 BAR", 2);
	snapBox.addItem("1/4 BAR", 3);
	snapBox.setSelectedId(1, juce::dontSendNotification);
	snapBox.setColour(juce::ComboBox::backgroundColourId, UI::bgRoot);
	snapBox.setColour(juce::ComboBox::textColourId, juce::Colours::white);
	snapBox.setColour(juce::ComboBox::outlineColourId, theme.withAlpha(0.5f));
	snapBox.setLookAndFeel(&customLookAndFeel);
	snapBox.onChange = [this]() {
		if (syncManager == nullptr) return;
		switch (snapBox.getSelectedId()) {
			case 1: syncManager->setSnapBeats(4); break; // 1 bar
			case 2: syncManager->setSnapBeats(2); break; // 1/2 bar
			case 3: syncManager->setSnapBeats(1); break; // 1/4 bar
		}
	};
	transportContainer.addChildComponent(snapBox);

	// Reset button: clears master, disengages sync, restores speed to 1.0.
	syncResetBtn.addListener(this);
	syncResetBtn.setColour(juce::TextButton::buttonColourId, UI::bgRoot);
	syncResetBtn.setColour(juce::TextButton::textColourOffId, juce::Colours::white);
	syncResetBtn.setLookAndFeel(&customLookAndFeel);
	transportContainer.addChildComponent(syncResetBtn);

	// Quantize tab button and controls
	sidebarContainer.addAndMakeVisible(quantizeTabButton);
	quantizeTabButton.addListener(this);
	quantizeTabButton.setColour(juce::TextButton::buttonColourId, UI::bgRoot);

	quantizeLabel.setEditable(false);
	quantizeLabel.setJustificationType(juce::Justification::centredLeft);
	quantizeLabel.setColour(juce::Label::textColourId, juce::Colours::white);
	transportContainer.addChildComponent(quantizeLabel);

	// Plan 09 (H22): simplified 7-item quantize division list named in beats.
	for (int id = 1; id <= 7; ++id)
		quantizeComboBox.addItem(BeatMath::quantizeComboIdToLabel(id), id);
	quantizeComboBox.setSelectedId(1, juce::dontSendNotification);
	quantizeComboBox.setColour(juce::ComboBox::backgroundColourId, UI::bgRoot);
	quantizeComboBox.setColour(juce::ComboBox::textColourId, juce::Colours::white);
	quantizeComboBox.setColour(juce::ComboBox::outlineColourId, theme.withAlpha(0.5f));
	quantizeComboBox.setLookAndFeel(&customLookAndFeel);
	transportContainer.addChildComponent(quantizeComboBox);

	// Beat grid controls
	gridBpmLabel.setEditable(false);
	gridBpmLabel.setJustificationType(juce::Justification::centredLeft);
	gridBpmLabel.setColour(juce::Label::textColourId, juce::Colours::white);
	transportContainer.addChildComponent(gridBpmLabel);

	gridBpmEditor.setJustification(juce::Justification::centred);
	gridBpmEditor.setInputRestrictions(7, "0123456789.");
	gridBpmEditor.setColour(juce::TextEditor::backgroundColourId, UI::bgRoot);
	gridBpmEditor.setColour(juce::TextEditor::textColourId, juce::Colours::white);
	gridBpmEditor.setColour(juce::TextEditor::outlineColourId, theme.withAlpha(0.5f));
	gridBpmEditor.setLookAndFeel(&customLookAndFeel);
	auto applyBpmFromEditor = [this]() {
		if (!gridBpmEditorDirty)
			return;
		gridBpmEditorDirty = false;
		double newBpm = gridBpmEditor.getText().getDoubleValue();
		if (isPlausibleBpm(newBpm)) {
			BeatGrid grid = player->getBeatGrid();
			grid.bpm = std::round(newBpm * 100.0) / 100.0;
			grid.isManualBpm = true;
			player->setBeatGrid(grid);
			if (beatSyncManager != nullptr)
				beatSyncManager->onBpmUpdated(deckIndex);
			updateGridBpmDisplay();
			saveTrackData(grid);
		}
		else {
			updateGridBpmDisplay();
		}
	};
	gridBpmEditor.onTextChange = [this]() { gridBpmEditorDirty = true; };
	gridBpmEditor.onReturnKey = applyBpmFromEditor;
	gridBpmEditor.onFocusLost = applyBpmFromEditor;
	transportContainer.addChildComponent(gridBpmEditor);

	gridNudgeLeftBtn.addListener(this);
	gridNudgeRightBtn.addListener(this);
	tapTempoBtn.addListener(this);
	gridResetBtn.addListener(this);
	gridBeat1Btn.addListener(this);
	gridDoubleBtn.addListener(this);
	gridHalveBtn.addListener(this);
	gridNudgeLeftBtn.setColour(juce::TextButton::buttonColourId, UI::bgRoot);
	gridNudgeLeftBtn.setLookAndFeel(&customLookAndFeel);
	gridNudgeRightBtn.setColour(juce::TextButton::buttonColourId, UI::bgRoot);
	gridNudgeRightBtn.setLookAndFeel(&customLookAndFeel);
	tapTempoBtn.setColour(juce::TextButton::buttonColourId, UI::bgRoot);
	tapTempoBtn.setLookAndFeel(&customLookAndFeel);
	gridResetBtn.setColour(juce::TextButton::buttonColourId, UI::bgRoot);
	gridResetBtn.setLookAndFeel(&customLookAndFeel);
	gridBeat1Btn.setColour(juce::TextButton::buttonColourId, UI::bgRoot);
	gridBeat1Btn.setLookAndFeel(&customLookAndFeel);
	gridDoubleBtn.setColour(juce::TextButton::buttonColourId, UI::bgRoot);
	gridDoubleBtn.setLookAndFeel(&customLookAndFeel);
	gridHalveBtn.setColour(juce::TextButton::buttonColourId, UI::bgRoot);
	gridHalveBtn.setLookAndFeel(&customLookAndFeel);
	transportContainer.addChildComponent(gridNudgeLeftBtn);
	transportContainer.addChildComponent(gridNudgeRightBtn);
	transportContainer.addChildComponent(gridOffsetLabel);
	transportContainer.addChildComponent(tapTempoBtn);
	transportContainer.addChildComponent(gridResetBtn);
	transportContainer.addChildComponent(gridBeat1Btn);
	transportContainer.addChildComponent(gridDoubleBtn);
	transportContainer.addChildComponent(gridHalveBtn);

	gridOffsetLabel.setEditable(false);
	gridOffsetLabel.setJustificationType(juce::Justification::centred);
	gridOffsetLabel.setColour(juce::Label::textColourId, juce::Colours::lightgrey);
	gridOffsetLabel.setFont(juce::Font(juce::FontOptions(10.0f)));

	// Beat jump controls
	std::vector<juce::TextButton*> jumpBtns{
		&jumpBackward16Btn, &jumpBackward8Btn, &jumpBackward4Btn, &jumpBackward1Btn,
		&jumpForward1Btn, &jumpForward4Btn, &jumpForward8Btn, &jumpForward16Btn
	};
	for (auto* btn : jumpBtns) {
		btn->addListener(this);
		btn->setColour(juce::TextButton::buttonColourId, UI::bgRoot);
		btn->setColour(juce::TextButton::textColourOffId, juce::Colours::white);
		btn->setLookAndFeel(&customLookAndFeel);
		transportContainer.addChildComponent(*btn);
	}

	jumpLabel.setEditable(false);
	jumpLabel.setJustificationType(juce::Justification::centred);
	jumpLabel.setColour(juce::Label::textColourId, juce::Colours::lightgrey);
	jumpLabel.setFont(juce::Font(juce::FontOptions(10.0f)));
	transportContainer.addChildComponent(jumpLabel);

	// Loop controls
	std::vector<juce::TextButton*> loopBtns{
		&loopInBtn, &loopOutBtn, &reloopBtn, &loopHalveBtn, &loopDoubleBtn, &loopClearBtn
	};
	for (auto* btn : loopBtns) {
		btn->addListener(this);
		btn->setColour(juce::TextButton::buttonColourId, UI::bgRoot);
		btn->setColour(juce::TextButton::textColourOffId, juce::Colours::white);
		btn->setLookAndFeel(&customLookAndFeel);
		transportContainer.addChildComponent(*btn);
	}

	const std::unique_ptr<juce::XmlElement> playButton_xml(juce::XmlDocument::parse(BinaryData::playButton_svg));
	const std::unique_ptr<juce::XmlElement> playButtonHover_xml(juce::XmlDocument::parse(BinaryData::playButtonHover_svg));
	const std::unique_ptr<juce::XmlElement> stopButton_xml(juce::XmlDocument::parse(BinaryData::pauseButton_svg));
	const std::unique_ptr<juce::XmlElement> stopButtonHover_xml(juce::XmlDocument::parse(BinaryData::pauseButtonHover_svg));
	const std::unique_ptr<juce::XmlElement> loadButton_xml(juce::XmlDocument::parse(BinaryData::loadButton_svg));
	const std::unique_ptr<juce::XmlElement> loadButtonHover_xml(juce::XmlDocument::parse(BinaryData::loadButtonHover_svg));
	playButtonImage = juce::Drawable::createFromSVG(*playButton_xml);
	playButtonHoverImage = juce::Drawable::createFromSVG(*playButtonHover_xml);
	stopButtonImage = juce::Drawable::createFromSVG(*stopButton_xml);
	stopButtonHoverImage = juce::Drawable::createFromSVG(*stopButtonHover_xml);
	loadButtonImage = juce::Drawable::createFromSVG(*loadButton_xml);
	loadButtonHoverImage = juce::Drawable::createFromSVG(*loadButtonHover_xml);

	playButton.setImages(playButtonImage.get(),
		playButtonHoverImage.get(),
		nullptr,
		nullptr,
		stopButtonImage.get(),
		stopButtonHoverImage.get(),
		nullptr,
		nullptr);
	loadButton.setImages(loadButtonImage.get(), loadButtonHoverImage.get());
	playButton.setClickingTogglesState(true);
	playButton.setEdgeIndent(0);
	loadButton.setEdgeIndent(0);
	playButton.setColour(juce::DrawableButton::backgroundColourId,   juce::Colours::transparentBlack);
	playButton.setColour(juce::DrawableButton::backgroundOnColourId, juce::Colours::transparentBlack);
	loadButton.setColour(juce::DrawableButton::backgroundColourId,   juce::Colours::transparentBlack);
	loadButton.setColour(juce::DrawableButton::backgroundOnColourId, juce::Colours::transparentBlack);

	// Library button - placeholder icon (iconSync) until a dedicated asset is added in Phase 4.
	libraryButtonImage = juce::Drawable::createFromImageData(BinaryData::iconSync_svg, (size_t)BinaryData::iconSync_svgSize);
	libraryButton.setImages(libraryButtonImage.get());
	libraryButton.setColour(juce::DrawableButton::backgroundColourId,   juce::Colours::transparentBlack);
	libraryButton.setColour(juce::DrawableButton::backgroundOnColourId, theme.withAlpha(0.85f));
	libraryButton.setEdgeIndent(0);
	libraryButton.addListener(this);
	jogWheelContainer.addAndMakeVisible(libraryButton);
	libraryButton.setVisible(false); // redundant with loadButton in the new wireframe layout

	// Phase 4 - Mark the four jog-wheel corner buttons so the LookAndFeel
	// renders them as a unified set (matching circular outline + hover ring).
	for (auto* b : { (juce::Button*) &loadButton, (juce::Button*) &playButton,
	                 (juce::Button*) &cueButton,  (juce::Button*) &fastSyncBtn })
		b->getProperties().set("circularOutline", true);

	playButton.setLookAndFeel(&customLookAndFeel);
	loadButton.setLookAndFeel(&customLookAndFeel);
	cueButton.setLookAndFeel(&customLookAndFeel);
	fastSyncBtn.setLookAndFeel(&customLookAndFeel);
	libraryButton.setLookAndFeel(&customLookAndFeel);
	cueTabButton.setLookAndFeel(&customLookAndFeel);
	gridTabButton.setLookAndFeel(&customLookAndFeel);
	jumpTabButton.setLookAndFeel(&customLookAndFeel);
	loopTabButton.setLookAndFeel(&customLookAndFeel);
	syncTabButton.setLookAndFeel(&customLookAndFeel);
	quantizeTabButton.setLookAndFeel(&customLookAndFeel);
	padFxTabButton.setLookAndFeel(&customLookAndFeel);
	beatFxTabButton.setLookAndFeel(&customLookAndFeel);
	releaseFxTabButton.setLookAndFeel(&customLookAndFeel);
	speedSlider.setLookAndFeel(&customLookAndFeel);
	lowBandFilter.setLookAndFeel(&customLookAndFeel);
	midBandFilter.setLookAndFeel(&customLookAndFeel);
	highBandFilter.setLookAndFeel(&customLookAndFeel);

	// Per-deck rotary accent colour: deck 2 uses pink-red, deck 1 uses blue.
	{
		const juce::Colour knobAccent = (deckIndex == 1) ? UI::deck2Accent : UI::deck1Accent;
		for (auto* s : { &lowBandFilter, &midBandFilter, &highBandFilter })
			s->setColour(juce::Slider::rotarySliderFillColourId, knobAccent);
	}

	// =========================================================================
	// Chain lock buttons for EQ filter bands
	// =========================================================================
	
	// Load chain icon SVGs
	chainOpenImage = juce::Drawable::createFromImageData(BinaryData::iconChainOpen_svg, (size_t)BinaryData::iconChainOpen_svgSize);
	chainClosedImage = juce::Drawable::createFromImageData(BinaryData::iconChainClosed_svg, (size_t)BinaryData::iconChainClosed_svgSize);

	// Configure chain buttons: open = normal state, closed = toggled/on state
	for (auto* btn : { &lowChainBtn, &midChainBtn, &highChainBtn })
	{
		btn->setImages(chainOpenImage.get(), nullptr, nullptr, nullptr, chainClosedImage.get());
		// Normal state: transparent background (icon shows white)
		btn->setColour(juce::DrawableButton::backgroundColourId, juce::Colours::transparentBlack);
		// Active/locked state: themed highlight with icon tinted to theme
		btn->setColour(juce::DrawableButton::backgroundOnColourId, theme.withAlpha(0.75f));
		btn->setClickingTogglesState(false); // Toggle state managed externally by MainComponent
		btn->addListener(this);
		btn->setLookAndFeel(&customLookAndFeel);
		jogWheelContainer.addAndMakeVisible(*btn);
	}

	// =========================================================================
	// Tooltips - set on every interactive control so hovering shows a hint.
	// =========================================================================

	// Jog-wheel corner buttons
	playButton  .setTooltip("Play / Pause");
	loadButton  .setTooltip("Open library to load a track");
	cueButton   .setTooltip("Headphone cue - monitor this deck through your cue output");
	fastSyncBtn .setTooltip("Beat sync - left-click to engage, right-click to reset speed");

	// EQ knobs and chain buttons
	speedSlider  .setTooltip("Speed - drag to adjust playback rate (right-click to reset to 1.0x)");
	lowBandFilter .setTooltip("Low EQ - boost or cut bass frequencies (right-click to reset)");
	lowChainBtn    .setTooltip("Lock Low EQ across both decks - mirrored movement");
	midBandFilter .setTooltip("Mid EQ - boost or cut mid frequencies (right-click to reset)");
	midChainBtn    .setTooltip("Lock Mid EQ across both decks - mirrored movement");
	highBandFilter.setTooltip("High EQ - boost or cut treble frequencies (right-click to reset)");
	highChainBtn   .setTooltip("Lock High EQ across both decks - mirrored movement");

	// Tab rail
	cueTabButton      .setTooltip("Hot Cues - set and jump to up to 6 cue points");
	gridTabButton     .setTooltip("Beat Grid - edit BPM, tap tempo, nudge grid offset");
	jumpTabButton     .setTooltip("Beat Jump - jump backward or forward by a fixed number of beats");
	loopTabButton     .setTooltip("Loop - set in/out points and control loop length");
	quantizeTabButton .setTooltip("Quantize - snap performance actions to the beat grid");
	syncTabButton     .setTooltip("Sync - lock this deck's tempo to the master deck");
	padFxTabButton    .setTooltip("Pad FX - momentary effects: hold to engage, release to disengage");
	beatFxTabButton   .setTooltip("Beat FX - latched effects: click to toggle on or off");
	releaseFxTabButton.setTooltip("Release FX - effects triggered on button release");

	// Beat Grid tab
	gridBpmEditor    .setTooltip("Type a BPM value and press Enter to override the detected tempo");
	gridNudgeLeftBtn .setTooltip("Nudge beat grid earlier (1 ms; hold Shift for 10 ms)");
	gridNudgeRightBtn.setTooltip("Nudge beat grid later (1 ms; hold Shift for 10 ms)");
	tapTempoBtn      .setTooltip("Tap Tempo - sets BPM (median interval) and aligns beat position");
	gridResetBtn     .setTooltip("Reset beat grid to auto-detected values");
	gridBeat1Btn     .setTooltip("Set beat 1 at the current playhead position");
	gridDoubleBtn    .setTooltip("Double the beat-grid BPM");
	gridHalveBtn     .setTooltip("Halve the beat-grid BPM");

	// Beat Jump tab
	jumpBackward16Btn.setTooltip("Jump back 16 beats");
	jumpBackward8Btn .setTooltip("Jump back 8 beats");
	jumpBackward4Btn .setTooltip("Jump back 4 beats");
	jumpBackward1Btn .setTooltip("Jump back 1 beat");
	jumpForward1Btn  .setTooltip("Jump forward 1 beat");
	jumpForward4Btn  .setTooltip("Jump forward 4 beats");
	jumpForward8Btn  .setTooltip("Jump forward 8 beats");
	jumpForward16Btn .setTooltip("Jump forward 16 beats");

	// Loop tab
	loopInBtn    .setTooltip("Set loop-in point at current playhead position");
	loopOutBtn   .setTooltip("Set loop-out point at current playhead position");
	reloopBtn    .setTooltip("Re-enable or disable the active loop");
	loopHalveBtn .setTooltip("Halve loop length");
	loopDoubleBtn.setTooltip("Double loop length");
	loopClearBtn .setTooltip("Clear all loop points");

	// Quantize tab
	quantizeComboBox.setTooltip("Select the beat subdivision to snap actions to (None = off)");

	// Sync tab
	masterToggleBtn.setTooltip("Set this deck as the sync master");
	syncEngageBtn  .setTooltip("Engage beat sync - lock this deck's tempo to the master");
	multHalfBtn    .setTooltip("Play at half the master's tempo (x 0.5)");
	multOneBtn     .setTooltip("Match the master's tempo exactly (x 1)");
	multTwoBtn     .setTooltip("Play at double the master's tempo (x 2)");
	syncResetBtn   .setTooltip("Disengage sync, clear master, and restore speed to 1.0x");
	snapBox        .setTooltip("Phase-snap granularity: how many beats to align on sync engage");

	// Build Pad / Beat / Release FX panels (initially hidden - HotCues is the
	// default tab). Must run after `player` is bound because tile callbacks
	// post FxSelect / FxSetEngaged commands through `player->postCommand()`.
	buildFxPanels();

	// Plan 13 (M26): restore persisted deck sub-panel tab (0=Effects, 1=Beat jump, 2=Grid).
	const int savedTab = AppSettings::loadDeckActiveTab(deckIndex);
	if (savedTab == 1)
		buttonClicked(&jumpTabButton);
	else if (savedTab == 2)
		buttonClicked(&gridTabButton);
	else
		buttonClicked(&beatFxTabButton);
}

/**
 * Implementation of a destructor for DeckGUI
 *
 * DeckGUI instance calls it's timer to stop and free dynamically allocated juce::TextButton objects in cues
 *
 */
DeckGUI::~DeckGUI()
{
	if (audioEngine != nullptr)
		audioEngine->removeListener(this);
	stopTimer();
	for (auto& cue : cues) {
		delete cue;
	}
}

//============================================================================== 

/**
 * Implementation of paint method for DeckGUI
 *
 * Cue button colours are being set and the volume meter is drawn based on the volRMS value.
 *
 */
void DeckGUI::paint(juce::Graphics& g)
{
	// Modern rounded panel background with subtle vertical gradient.
	auto r = getLocalBounds().toFloat().reduced(2.0f);
	CustomLookAndFeel::paintPanelBackground(g, r, true, UI::kPanelRadius);
	// Theme accent strip on the deck's INNER edge (toward crossfader)
	{
		const float stripW = 3.0f;
		float stripX = (deckIndex == 0) ? r.getRight() - stripW : r.getX();
		g.setColour(theme.withAlpha(0.85f));
		g.fillRect(juce::Rectangle<float>(stripX, r.getY() + 6.0f, stripW, r.getHeight() - 12.0f));
	}

}

/**
 * Implementation of resized method for DeckGUI
 *
 * All juce::Component data members call it's setBounds method to achieve uniform space and sizing.
 *
 */
void DeckGUI::resized()
{
	const bool isDeck2 = (deckIndex == 1);
	const int  gap     = UI::kComponentPadding; // 6 px

	// =========================================================================
	// Phase 1 - Slice the full-height sidebar (icon-tab rail) FIRST so it
	// reaches the absolute top and bottom edges of the deck panel.
	// =========================================================================
	auto deckBounds = getLocalBounds().reduced(UI::kDeckMargin);

	const int sidebarW = UI::kRailWidth;
	auto sidebarBounds = isDeck2 ? deckBounds.removeFromRight(sidebarW)
	                             : deckBounds.removeFromLeft(sidebarW);
	sidebarContainer.setBounds(sidebarBounds);

	// Small breathing room between sidebar and the rest of the deck.
	if (isDeck2) deckBounds.removeFromRight(gap);
	else         deckBounds.removeFromLeft(gap);

	// =========================================================================
	// Phase 2 - Top-to-bottom stacking inside the remaining content column.
	// Top header (BPM)  →  Waveform  →  Tab content  →  ... center ...  →  Queue
	// =========================================================================
	topHeaderContainer.setBounds(juce::Rectangle<int>()); // zero size - BPM moved to jogWheelContainer

	waveformContainer.setBounds(deckBounds.removeFromTop(UI::kWaveformHeight + 30));
	deckBounds.removeFromTop(gap);

	transportContainer.setBounds(deckBounds.removeFromTop(80));
	deckBounds.removeFromTop(gap);

	// Queue at the bottom - noticeably taller than before.
	const int queueH = 150;
	mixerContainer.setBounds(deckBounds.removeFromBottom(queueH));
	deckBounds.removeFromBottom(gap);

	// =========================================================================
	// Phase 3 - Central deck area: jog wheel, 4 corner buttons, BPM, speed
	//           slider, and Low/Mid/High EQ knobs.
	// =========================================================================
	jogWheelContainer.setBounds(deckBounds);

	// =========================================================================
	// Sub-layout: sidebarContainer - 9 IconTabButtons stacked top-to-bottom.
	// =========================================================================
	{
		auto sb = sidebarContainer.getLocalBounds();
		const int tabCount = 9;
		const int tabGap   = 2;
		const int tabSlot  = juce::jmax(28, (sb.getHeight() - (tabCount - 1) * tabGap) / tabCount);
		auto setTab = [&](juce::Component& c, int row) {
			c.setBounds(sb.getX(),
			            sb.getY() + row * (tabSlot + tabGap),
			            sb.getWidth(), tabSlot);
		};
		setTab(cueTabButton,       0);
		setTab(gridTabButton,      1);
		setTab(jumpTabButton,      2);
		setTab(loopTabButton,      3);
		setTab(quantizeTabButton,  4);
		setTab(syncTabButton,      5);
		setTab(padFxTabButton,     6);
		setTab(beatFxTabButton,    7);
		setTab(releaseFxTabButton, 8);
	}

	// =========================================================================
	// Sub-layout: topHeaderContainer (BPM block moved to jogWheelContainer).
	// =========================================================================
	// bpmValueLabel and bpmPercentLabel are now children of jogWheelContainer;
	// their bounds are set inside the jogWheelContainer sub-layout below.

	// =========================================================================
	// Sub-layout: waveformContainer.
	// =========================================================================
	{
		const auto wb = waveformContainer.getLocalBounds();
		waveformDisplay.setBounds(wb);
		loadingLabel.setBounds(wb);
	}

	// =========================================================================
	// Sub-layout: mixerContainer (now: queue only, full inner width).
	// =========================================================================
	if (queueWidget)
		queueWidget->setBounds(mixerContainer.getLocalBounds().reduced(gap, 4));

	// =========================================================================
	// Sub-layout: jogWheelContainer
	//   - JogWheel: large centred square in the upper portion
	//   - 4 corner buttons positioned relative to the jog-wheel rect
	//   - Speed slider: vertical strip on the inner edge
	//   - BPM-side label: opposite edge of speed
	//   - Low / Mid / High knobs: equal columns under the jog wheel
	// =========================================================================
	{
		auto jb = jogWheelContainer.getLocalBounds().reduced(gap);

		// Reserve the bottom strip for the EQ knob row.
		const int eqRowH = UI::kKnobSize + UI::kKnobLabelHeight + gap;
		auto eqRow      = jb.removeFromBottom(eqRowH);
		jb.removeFromBottom(gap);

		// Speed slider lives on the INNER edge of the deck (toward crossfader).
		const int speedColW = juce::jmax(52, jb.getWidth() / 6);
		auto speedCol = isDeck2 ? jb.removeFromLeft(speedColW)
		                        : jb.removeFromRight(speedColW);
		keyLockBtn.setBounds(speedCol.removeFromTop(UI::kMinControlHeight));
		speedCol.removeFromTop(2);
		tempoRangeBtn.setBounds(speedCol.removeFromTop(24));
		speedCol.removeFromTop(2);
		bpmPercentLabel.setBounds(speedCol.removeFromTop(16));
		auto nudgeRow = speedCol.removeFromBottom(24);
		tempoNudgeMinusBtn.setBounds(nudgeRow.removeFromLeft(nudgeRow.getWidth() / 2 - 1));
		nudgeRow.removeFromLeft(2);
		tempoNudgePlusBtn.setBounds(nudgeRow);
		speedLabel.setBounds(speedCol.removeFromBottom(UI::kKnobLabelHeight + 2));
		speedSlider.setBounds(speedCol);

		// Centre the jog wheel as the largest square fitting the remaining area,
		// leaving room for the four corner buttons.
		const int btnSz   = juce::jmin(48, juce::jmax(34, juce::jmin(jb.getWidth(), jb.getHeight()) / 5));
		const int wheelMax = juce::jmin(jb.getWidth() - btnSz - gap * 2,
		                                jb.getHeight() - btnSz - gap * 2);
		const int jogSz   = juce::jmax(80, wheelMax);
		auto jogRect = jb.withSizeKeepingCentre(jogSz, jogSz);
		jogWheel.setBounds(jogRect);

		// Phase 3 - Place the 4 corner buttons relative to the jog wheel.
		// TL = load (+), TR = cue (headphones), BL = play, BR = fast-sync.
		loadButton .setBounds(jogRect.getX() - btnSz - gap,    jogRect.getY(),                       btnSz, btnSz);
		cueButton  .setBounds(jogRect.getRight() + gap,        jogRect.getY(),                       btnSz, btnSz);
		playButton .setBounds(jogRect.getX() - btnSz - gap,    jogRect.getBottom() - btnSz,          btnSz, btnSz);
		fastSyncBtn.setBounds(jogRect.getRight() + gap,        jogRect.getBottom() - btnSz,          btnSz, btnSz);

		// Transport CUE button: centre it vertically on the left column between load/play
		const int verticalGap = playButton.getY() - loadButton.getBottom() - gap * 2 - btnSz;
		const int cuePtY      = loadButton.getBottom() + gap + verticalGap / 2;
		cuePointBtn.setBounds(jogRect.getX() - btnSz - gap,    cuePtY,                               btnSz, btnSz);

		// BPM and time block: centred in the vertical strip between top and bottom corner
		// buttons, always on the right-side jog wheel column.
		const int bpmH    = 18;
		const int timeH   = 28;
		const int subTimeH = 14;
		const int blockH  = bpmH + timeH + subTimeH;
		const int bpmColX = cueButton.getX() - 12;
		const int bpmColW = cueButton.getWidth() + 24;
		const int midTop  = cueButton.getBottom();
		const int midBot  = fastSyncBtn.getY();
		const int blockY  = midTop + juce::jmax(0, (midBot - midTop - blockH) / 2);
		bpmValueLabel.setBounds(bpmColX, blockY, bpmColW, bpmH);
		timePrimaryLabel.setBounds(bpmColX, blockY + bpmH, bpmColW, timeH);
		timeSecondaryLabel.setBounds(bpmColX, blockY + bpmH + timeH, bpmColW, subTimeH);

		// Low / Mid / High knobs: 3 equal columns spanning the EQ row.
		const int eqColW = eqRow.getWidth() / 3;
		auto placeKnob = [&](juce::Slider& knob, juce::Label& lbl, int col) {
			auto cell = eqRow.withX(eqRow.getX() + col * eqColW).withWidth(eqColW);
			knob.setBounds(cell.removeFromTop(UI::kKnobSize)
			                   .withSizeKeepingCentre(UI::kKnobSize, UI::kKnobSize));
			lbl .setBounds(cell.removeFromTop(UI::kKnobLabelHeight));
		};
		placeKnob(lowBandFilter,  lbLabel, 0);
		placeKnob(midBandFilter,  mbLabel, 1);
		placeKnob(highBandFilter, hbLabel, 2);

		// Chain lock buttons: positioned at the top-right corner of each EQ knob
		// Buttons overlap slightly with the knob for a tight, integrated look
		const int chainBtnSz = 18;
		const int knobSize = UI::kKnobSize;  // 50px
		
		for (int col = 0; col < 3; ++col)
		{
			// Column bounds for this EQ section
			auto colBounds = eqRow.withX(eqRow.getX() + col * eqColW).withWidth(eqColW);
			
			// Knob is centered in the column at the top
			// Calculate knob bounds: centered horizontally in column, at top of row
			int knobCentreX = colBounds.getCentreX();
			int knobRight = knobCentreX + knobSize / 2;
			int knobTop = colBounds.getY();
			
			// Position chain button at knob's top-right, with slight overlap for integration
			int chainX = knobRight - chainBtnSz + 15;  // Overlap slightly with knob
			int chainY = knobTop;
			
			auto chainBtnBounds = juce::Rectangle<int>(chainX, chainY, chainBtnSz, chainBtnSz);
			
			if (col == 0)      lowChainBtn .setBounds(chainBtnBounds);
			else if (col == 1) midChainBtn .setBounds(chainBtnBounds);
			else               highChainBtn.setBounds(chainBtnBounds);
		}
	}

	// =========================================================================
	// Sub-layout: transportContainer (tab CONTENT only - rail moved to sidebar).
	// =========================================================================
	{
		auto tb = transportContainer.getLocalBounds();

		const auto ca    = tb.reduced(gap);
		const int  xOff  = ca.getX();
		const int  yOff  = ca.getY();
		const int  totalW = ca.getWidth();
		const int  totalH = ca.getHeight();
		const int  cellW  = juce::jmax(1, totalW / 3);
		const int  cellH  = juce::jmax(20, totalH / 2);
		const int  ctrlW  = cellW - 4;

		// -- Cue buttons: 3 columns × 2 rows --
		for (int i = 0; i < 3; ++i)
			for (int j = 0; j < 2; ++j)
				cues[i * 2 + j]->setBounds(xOff + i * cellW, yOff + j * cellH, cellW - 4, cellH - 4);

		// -- Beat grid controls --
		gridBpmLabel    .setBounds(xOff,                        yOff, ctrlW * 4 / 10, cellH - 4);
		gridBpmEditor   .setBounds(xOff + ctrlW * 4 / 10,       yOff, ctrlW * 6 / 10, cellH - 4);
		gridOffsetLabel .setBounds(xOff + cellW,                yOff,        ctrlW,      14);
		gridNudgeLeftBtn .setBounds(xOff + cellW,               yOff + 14, ctrlW / 2 - 2, cellH - 18);
		gridNudgeRightBtn.setBounds(xOff + cellW + ctrlW / 2,   yOff + 14, ctrlW / 2 - 2, cellH - 18);
		tapTempoBtn     .setBounds(xOff + cellW * 2,            yOff,        ctrlW,      cellH - 4);
		gridResetBtn    .setBounds(xOff,                        yOff + cellH, ctrlW,     cellH - 4);
		gridBeat1Btn    .setBounds(xOff + cellW,                yOff + cellH, ctrlW,     cellH - 4);
		gridHalveBtn    .setBounds(xOff + cellW * 2,            yOff + cellH, ctrlW / 2 - 2, cellH - 4);
		gridDoubleBtn   .setBounds(xOff + cellW * 2 + ctrlW / 2, yOff + cellH, ctrlW / 2 - 2, cellH - 4);

		// -- Beat jump: 4×2 grid --
		{
			const int jumpBtnW = juce::jmax(1, (totalW - 4) / 4 - 3);
			jumpLabel.setBounds(xOff, juce::jmax(0, yOff - 14), totalW - 4, 14);
			juce::TextButton* row1[] = { &jumpBackward16Btn, &jumpBackward8Btn,  &jumpBackward4Btn,  &jumpBackward1Btn };
			juce::TextButton* row2[] = { &jumpForward1Btn,   &jumpForward4Btn,   &jumpForward8Btn,   &jumpForward16Btn };
			for (int i = 0; i < 4; ++i)
			{
				const int bx = xOff + i * (jumpBtnW + 4);
				row1[i]->setBounds(bx, yOff,         jumpBtnW, cellH - 4);
				row2[i]->setBounds(bx, yOff + cellH, jumpBtnW, cellH - 4);
			}
		}

		// -- Loop: 3×2 grid --
		{
			const int loopBtnW = juce::jmax(1, (totalW - 4) / 3 - 3);
			juce::TextButton* row1[] = { &loopInBtn,    &loopOutBtn,    &reloopBtn    };
			juce::TextButton* row2[] = { &loopHalveBtn, &loopDoubleBtn, &loopClearBtn };
			for (int i = 0; i < 3; ++i)
			{
				const int lx = xOff + i * (loopBtnW + 4);
				row1[i]->setBounds(lx, yOff,         loopBtnW, cellH - 4);
				row2[i]->setBounds(lx, yOff + cellH, loopBtnW, cellH - 4);
			}
		}

		// -- Quantize --
		quantizeLabel   .setBounds(xOff, yOff,      totalW - 4, 20);
		quantizeComboBox.setBounds(xOff, yOff + 22, totalW - 4, 28);

		// -- Sync --
		{
			const int syncTotalW = totalW - 4;
			const int syncColW   = juce::jmax(1, (syncTotalW - 4 * 3) / 4);
			masterToggleBtn.setBounds(xOff + (syncColW + 4) * 0, yOff, syncColW, cellH - 4);
			syncEngageBtn  .setBounds(xOff + (syncColW + 4) * 1, yOff, syncColW, cellH - 4);
			targetBpmLabel .setBounds(xOff + (syncColW + 4) * 2, yOff, syncColW, cellH - 4);
			syncResetBtn   .setBounds(xOff + (syncColW + 4) * 3, yOff, syncColW, cellH - 4);

			const int multBtnW = syncTotalW * 16 / 100;
			const int snapBoxW = syncTotalW * 28 / 100;
			const int statusW  = juce::jmax(0, syncTotalW - multBtnW * 3 - snapBoxW - 16);
			int cx = xOff;
			multHalfBtn    .setBounds(cx, yOff + cellH, multBtnW, cellH - 4); cx += multBtnW + 4;
			multOneBtn     .setBounds(cx, yOff + cellH, multBtnW, cellH - 4); cx += multBtnW + 4;
			multTwoBtn     .setBounds(cx, yOff + cellH, multBtnW, cellH - 4); cx += multBtnW + 4;
			snapBox        .setBounds(cx, yOff + cellH, snapBoxW, cellH - 4); cx += snapBoxW + 4;
			syncStatusLabel.setBounds(cx, yOff + cellH, statusW,  cellH - 4);
		}

		// -- Pad FX: 4×2 tile grid --
		{
			const int padCellW = juce::jmax(1, totalW / 4);
			const int padCellH = juce::jmax(1, totalH / 2);
			for (int idx = 0; idx < (int) padFxTiles.size(); ++idx)
				padFxTiles[idx]->setBounds(
					xOff + (idx % 4) * padCellW,
					yOff + (idx / 4) * padCellH,
					padCellW - 4, padCellH - 4);
		}

		// -- Beat FX --
		{
			const int bfxTotalW = totalW - 4;
			const int bfxColW   = juce::jmax(1, (bfxTotalW - 8) / 3);
			beatFxSelector   .setBounds(xOff,                     yOff, bfxColW, cellH - 4);
			beatFxDivisionBox.setBounds(xOff + bfxColW + 4,       yOff, bfxColW, cellH - 4);
			beatFxOnButton   .setBounds(xOff + (bfxColW + 4) * 2, yOff, bfxColW, cellH - 4);

			const int labelW = 36;
			const int editW  = bfxColW;
			const int wetW   = juce::jmax(40, bfxTotalW - labelW - editW - 8);
			beatFxWetLabel  .setBounds(xOff,                            yOff + cellH, labelW, cellH - 4);
			beatFxWetSlider .setBounds(xOff + labelW + 4,               yOff + cellH, wetW,   cellH - 4);
			beatFxEditButton.setBounds(xOff + labelW + 4 + wetW + 4,    yOff + cellH, editW,  cellH - 4);
		}

		// -- Release FX: 3 full-height tiles --
		{
			const int rfxCellW = juce::jmax(1, (totalW - 4) / 3);
			for (int idx = 0; idx < (int) releaseFxTiles.size(); ++idx)
				releaseFxTiles[idx]->setBounds(
					xOff + idx * rfxCellW, yOff,
					rfxCellW - 4, totalH - 4);
		}
	}
}

//============================================================================== 

/**
 * Implementation of buttonClicked method for DeckGUI
 *
 * All juce::Button data members are compared to the triggered juce::Button pointer.
 * Based on which juce::Button data member it is, calls either a specific method in
 * the DJAudioPlayer instance, its own methods or component methods.
 *
 */
void DeckGUI::buttonClicked(juce::Button* button) {

	// Chain lock button clicks - dispatch to MainComponent callback
	if (button == &lowChainBtn  && onChainButtonClicked) { onChainButtonClicked(0); return; }
	if (button == &midChainBtn  && onChainButtonClicked) { onChainButtonClicked(1); return; }
	if (button == &highChainBtn && onChainButtonClicked) { onChainButtonClicked(2); return; }

	if (button == &playButton) {
		Control::Action a;
		a.id = Control::ActionId::PlayPause;
		a.deck = deckIndex;
		dispatchAction(a);
		const auto state = deckController.getState();
		playButton.setToggleState(state.shouldShowPlaying(), juce::NotificationType::dontSendNotification);
		return;
	}

	if (button == &loadButton) {
		// Open the per-deck library sidebar (wired by MainComponent). Falls
		// back to the legacy "load currently selected library row" behaviour
		// only when no host has installed a callback (e.g. unit tests).
		if (onLoadButtonClicked)
			onLoadButtonClicked(deckIndex);
		else if (library != nullptr && library->selectionIsValid())
			loadDeck(library->getSelectedTrack());
	}

	if (button == &libraryButton) {
		if (onLoadButtonClicked)
			onLoadButtonClicked(deckIndex);
	}

	if (button == &cueButton)
	{
		if (! headphoneDeviceAvailable && onHeadphoneSettingsRequested)
			onHeadphoneSettingsRequested();
		else if (onCueButtonClicked)
			onCueButtonClicked(deckIndex);
	}

	// Tab switching
	if (button == &cueTabButton) {
		cueGridMode = CueGridMode::HotCues;
		cueTabButton.setColour(juce::TextButton::buttonColourId, theme.withAlpha(0.8f));
		gridTabButton.setColour(juce::TextButton::buttonColourId, UI::bgRoot);
		jumpTabButton.setColour(juce::TextButton::buttonColourId, UI::bgRoot);
		loopTabButton.setColour(juce::TextButton::buttonColourId, UI::bgRoot);
		quantizeTabButton.setColour(juce::TextButton::buttonColourId, UI::bgRoot);
		syncTabButton.setColour(juce::TextButton::buttonColourId, UI::bgRoot);
		padFxTabButton    .setColour(juce::TextButton::buttonColourId, UI::bgRoot);
		beatFxTabButton   .setColour(juce::TextButton::buttonColourId, UI::bgRoot);
		releaseFxTabButton.setColour(juce::TextButton::buttonColourId, UI::bgRoot);
		setCueButtonsVisible(true);
		setGridControlsVisible(false);
		setBeatJumpControlsVisible(false);
		setLoopControlsVisible(false);
		setQuantizeControlsVisible(false);
		setSyncControlsVisible(false);
		setPadFxControlsVisible(false);
		setBeatFxControlsVisible(false);
		setReleaseFxControlsVisible(false);
	}

	if (button == &gridTabButton) {
		cueGridMode = CueGridMode::BeatGrid;
		gridTabButton.setColour(juce::TextButton::buttonColourId, theme.withAlpha(0.8f));
		cueTabButton.setColour(juce::TextButton::buttonColourId, UI::bgRoot);
		jumpTabButton.setColour(juce::TextButton::buttonColourId, UI::bgRoot);
		loopTabButton.setColour(juce::TextButton::buttonColourId, UI::bgRoot);
		quantizeTabButton.setColour(juce::TextButton::buttonColourId, UI::bgRoot);
		syncTabButton.setColour(juce::TextButton::buttonColourId, UI::bgRoot);
		padFxTabButton    .setColour(juce::TextButton::buttonColourId, UI::bgRoot);
		beatFxTabButton   .setColour(juce::TextButton::buttonColourId, UI::bgRoot);
		releaseFxTabButton.setColour(juce::TextButton::buttonColourId, UI::bgRoot);
		setCueButtonsVisible(false);
		setGridControlsVisible(true);
		setBeatJumpControlsVisible(false);
		setLoopControlsVisible(false);
		setQuantizeControlsVisible(false);
		setSyncControlsVisible(false);
		setPadFxControlsVisible(false);
		setBeatFxControlsVisible(false);
		setReleaseFxControlsVisible(false);
		updateGridBpmDisplay();
		AppSettings::saveDeckActiveTab(deckIndex, 2);
	}

	if (button == &jumpTabButton) {
		cueGridMode = CueGridMode::BeatJump;
		jumpTabButton.setColour(juce::TextButton::buttonColourId, theme.withAlpha(0.8f));
		cueTabButton.setColour(juce::TextButton::buttonColourId, UI::bgRoot);
		gridTabButton.setColour(juce::TextButton::buttonColourId, UI::bgRoot);
		loopTabButton.setColour(juce::TextButton::buttonColourId, UI::bgRoot);
		quantizeTabButton.setColour(juce::TextButton::buttonColourId, UI::bgRoot);
		syncTabButton.setColour(juce::TextButton::buttonColourId, UI::bgRoot);
		padFxTabButton    .setColour(juce::TextButton::buttonColourId, UI::bgRoot);
		beatFxTabButton   .setColour(juce::TextButton::buttonColourId, UI::bgRoot);
		releaseFxTabButton.setColour(juce::TextButton::buttonColourId, UI::bgRoot);
		setCueButtonsVisible(false);
		setGridControlsVisible(false);
		setBeatJumpControlsVisible(true);
		setLoopControlsVisible(false);
		setQuantizeControlsVisible(false);
		setSyncControlsVisible(false);
		setPadFxControlsVisible(false);
		setBeatFxControlsVisible(false);
		setReleaseFxControlsVisible(false);
		AppSettings::saveDeckActiveTab(deckIndex, 1);
	}

	if (button == &loopTabButton) {
		cueGridMode = CueGridMode::Loop;
		loopTabButton.setColour(juce::TextButton::buttonColourId, theme.withAlpha(0.8f));
		cueTabButton.setColour(juce::TextButton::buttonColourId, UI::bgRoot);
		gridTabButton.setColour(juce::TextButton::buttonColourId, UI::bgRoot);
		jumpTabButton.setColour(juce::TextButton::buttonColourId, UI::bgRoot);
		quantizeTabButton.setColour(juce::TextButton::buttonColourId, UI::bgRoot);
		syncTabButton.setColour(juce::TextButton::buttonColourId, UI::bgRoot);
		padFxTabButton    .setColour(juce::TextButton::buttonColourId, UI::bgRoot);
		beatFxTabButton   .setColour(juce::TextButton::buttonColourId, UI::bgRoot);
		releaseFxTabButton.setColour(juce::TextButton::buttonColourId, UI::bgRoot);
		setCueButtonsVisible(false);
		setGridControlsVisible(false);
		setBeatJumpControlsVisible(false);
		setLoopControlsVisible(true);
		setQuantizeControlsVisible(false);
		setSyncControlsVisible(false);
		setPadFxControlsVisible(false);
		setBeatFxControlsVisible(false);
		setReleaseFxControlsVisible(false);
	}

	if (button == &quantizeTabButton) {
		cueGridMode = CueGridMode::Quantize;
		quantizeTabButton.setColour(juce::TextButton::buttonColourId, theme.withAlpha(0.8f));
		cueTabButton.setColour(juce::TextButton::buttonColourId, UI::bgRoot);
		gridTabButton.setColour(juce::TextButton::buttonColourId, UI::bgRoot);
		jumpTabButton.setColour(juce::TextButton::buttonColourId, UI::bgRoot);
		loopTabButton.setColour(juce::TextButton::buttonColourId, UI::bgRoot);
		syncTabButton.setColour(juce::TextButton::buttonColourId, UI::bgRoot);
		padFxTabButton    .setColour(juce::TextButton::buttonColourId, UI::bgRoot);
		beatFxTabButton   .setColour(juce::TextButton::buttonColourId, UI::bgRoot);
		releaseFxTabButton.setColour(juce::TextButton::buttonColourId, UI::bgRoot);
		setCueButtonsVisible(false);
		setGridControlsVisible(false);
		setBeatJumpControlsVisible(false);
		setLoopControlsVisible(false);
		setQuantizeControlsVisible(true);
		setSyncControlsVisible(false);
		setPadFxControlsVisible(false);
		setBeatFxControlsVisible(false);
		setReleaseFxControlsVisible(false);
	}

	if (button == &syncTabButton) {
		cueGridMode = CueGridMode::Sync;
		syncTabButton.setColour(juce::TextButton::buttonColourId, theme.withAlpha(0.8f));
		cueTabButton.setColour(juce::TextButton::buttonColourId, UI::bgRoot);
		gridTabButton.setColour(juce::TextButton::buttonColourId, UI::bgRoot);
		jumpTabButton.setColour(juce::TextButton::buttonColourId, UI::bgRoot);
		loopTabButton.setColour(juce::TextButton::buttonColourId, UI::bgRoot);
		quantizeTabButton.setColour(juce::TextButton::buttonColourId, UI::bgRoot);
		padFxTabButton    .setColour(juce::TextButton::buttonColourId, UI::bgRoot);
		beatFxTabButton   .setColour(juce::TextButton::buttonColourId, UI::bgRoot);
		releaseFxTabButton.setColour(juce::TextButton::buttonColourId, UI::bgRoot);
		setCueButtonsVisible(false);
		setGridControlsVisible(false);
		setBeatJumpControlsVisible(false);
		setLoopControlsVisible(false);
		setQuantizeControlsVisible(false);
		setSyncControlsVisible(true);
		setPadFxControlsVisible(false);
		setBeatFxControlsVisible(false);
		setReleaseFxControlsVisible(false);
		syncStateChanged();
	}

	// FX tab handlers ----------------------------------------------------------
	auto dimAllNonFxTabs = [this]() {
		cueTabButton     .setColour(juce::TextButton::buttonColourId, UI::bgRoot);
		gridTabButton    .setColour(juce::TextButton::buttonColourId, UI::bgRoot);
		jumpTabButton    .setColour(juce::TextButton::buttonColourId, UI::bgRoot);
		loopTabButton    .setColour(juce::TextButton::buttonColourId, UI::bgRoot);
		quantizeTabButton.setColour(juce::TextButton::buttonColourId, UI::bgRoot);
		syncTabButton    .setColour(juce::TextButton::buttonColourId, UI::bgRoot);
	};
	auto hideAllPanels = [this]() {
		setCueButtonsVisible(false);
		setGridControlsVisible(false);
		setBeatJumpControlsVisible(false);
		setLoopControlsVisible(false);
		setQuantizeControlsVisible(false);
		setSyncControlsVisible(false);
		setPadFxControlsVisible(false);
		setBeatFxControlsVisible(false);
		setReleaseFxControlsVisible(false);
	};

	if (button == &padFxTabButton) {
		cueGridMode = CueGridMode::PadFx;
		dimAllNonFxTabs();
		padFxTabButton    .setColour(juce::TextButton::buttonColourId, theme.withAlpha(0.8f));
		beatFxTabButton   .setColour(juce::TextButton::buttonColourId, UI::bgRoot);
		releaseFxTabButton.setColour(juce::TextButton::buttonColourId, UI::bgRoot);
		hideAllPanels();
		setPadFxControlsVisible(true);
		refreshFxUi();
		AppSettings::saveDeckActiveTab(deckIndex, 0);
	}

	if (button == &beatFxTabButton) {
		cueGridMode = CueGridMode::BeatFx;
		dimAllNonFxTabs();
		padFxTabButton    .setColour(juce::TextButton::buttonColourId, UI::bgRoot);
		beatFxTabButton   .setColour(juce::TextButton::buttonColourId, theme.withAlpha(0.8f));
		releaseFxTabButton.setColour(juce::TextButton::buttonColourId, UI::bgRoot);
		hideAllPanels();
		setBeatFxControlsVisible(true);
		refreshFxUi();
		AppSettings::saveDeckActiveTab(deckIndex, 0);
	}

	if (button == &releaseFxTabButton) {
		cueGridMode = CueGridMode::ReleaseFx;
		dimAllNonFxTabs();
		padFxTabButton    .setColour(juce::TextButton::buttonColourId, UI::bgRoot);
		beatFxTabButton   .setColour(juce::TextButton::buttonColourId, UI::bgRoot);
		releaseFxTabButton.setColour(juce::TextButton::buttonColourId, theme.withAlpha(0.8f));
		hideAllPanels();
		setReleaseFxControlsVisible(true);
		refreshFxUi();
		AppSettings::saveDeckActiveTab(deckIndex, 0);
	}

	if (button == &keyLockBtn) {
		Control::Action a;
		a.id   = Control::ActionId::KeyLock;
		a.deck = deckIndex;
		dispatchAction(a);
		updateKeyLockButtonVisual();
	}

	if (button == &tempoRangeBtn) {
		juce::PopupMenu menu;
		menu.addItem(6,  juce::String::fromUTF8("\xc2\xb1" "6%"),  true, tempoRangePercent == 6);
		menu.addItem(10, juce::String::fromUTF8("\xc2\xb1" "10%"), true, tempoRangePercent == 10);
		menu.addItem(16, juce::String::fromUTF8("\xc2\xb1" "16%"), true, tempoRangePercent == 16);
		menu.addItem(50, juce::String::fromUTF8("\xc2\xb1" "50%"), true, tempoRangePercent == 50);
		menu.showMenuAsync(juce::PopupMenu::Options{}.withTargetComponent(tempoRangeBtn),
			[this](int result) {
				if (result == 6 || result == 10 || result == 16 || result == 50)
					applyTempoRange(result, true);
			});
	}

	if (button == &beatFxOnButton) {
		const int selectedComboId = beatFxSelector.getSelectedId();
		const FxId selectedId = selectedComboId > 0 ? (FxId) (selectedComboId - 1) : FxId::None;
		postFxSelectAndEngage(FxCategory::Beat, selectedId, beatFxOnButton.getToggleState());
		refreshFxUiFor(selectedId);
	}

	if (button == &beatFxEditButton) {
		const int selectedComboId = beatFxSelector.getSelectedId();
		const FxId selectedId = selectedComboId > 0 ? (FxId) (selectedComboId - 1) : FxId::None;
		showFxParameterModal(FxCategory::Beat, selectedId, &beatFxEditButton);
	}

	// Sync controls
	if (syncManager != nullptr) {
		if (button == &masterToggleBtn) {
			if (masterToggleBtn.getToggleState())
				syncManager->setMaster(deckIndex == 0 ? BeatSyncManager::MasterDeck::Deck1 : BeatSyncManager::MasterDeck::Deck2);
			else
				syncManager->setMaster(BeatSyncManager::MasterDeck::None);
		}
		if (button == &syncEngageBtn) {
			if (syncEngageBtn.getToggleState()) {
				if (!syncManager->engageSync(deckIndex))
					syncEngageBtn.setToggleState(false, juce::dontSendNotification);
			}
			else {
				syncManager->disengageSync(deckIndex);
			}
		}
		if (button == &fastSyncBtn) {
			if (fastSyncBtn.getToggleState()) {
				if (!syncManager->engageSync(deckIndex))
					fastSyncBtn.setToggleState(false, juce::dontSendNotification);
			}
			else {
				syncManager->disengageSync(deckIndex);
			}
		}
		if (button == &multHalfBtn) syncManager->setSlaveMultiplier(deckIndex, 0.5);
		if (button == &multOneBtn)  syncManager->setSlaveMultiplier(deckIndex, 1.0);
		if (button == &multTwoBtn)  syncManager->setSlaveMultiplier(deckIndex, 2.0);
		if (button == &syncResetBtn) {
			// Restore everything to default: disengage sync, clear master if
			// this deck was master, reset multiplier, and slam speed to 1.0.
			syncManager->disengageSync(deckIndex);
			if (syncManager->isMaster(deckIndex))
				syncManager->setMaster(BeatSyncManager::MasterDeck::None);
			syncManager->setSlaveMultiplier(deckIndex, 1.0);
			speedSlider.setValue(0.0, juce::sendNotification);
		}
	}

	// Beat jump buttons (quantized through DeckController)
	auto dispatchJump = [this](int beats) {
		Control::Action a;
		a.id = Control::ActionId::BeatJump;
		a.deck = deckIndex;
		a.index = beats;
		dispatchAction(a);
	};
	if (button == &jumpBackward16Btn) dispatchJump(-16);
	if (button == &jumpBackward8Btn)  dispatchJump(-8);
	if (button == &jumpBackward4Btn)  dispatchJump(-4);
	if (button == &jumpBackward1Btn)  dispatchJump(-1);
	if (button == &jumpForward1Btn)   dispatchJump(1);
	if (button == &jumpForward4Btn)   dispatchJump(4);
	if (button == &jumpForward8Btn)   dispatchJump(8);
	if (button == &jumpForward16Btn)  dispatchJump(16);

	// Loop buttons (routed through shared ActionDispatcher / DeckController)
	auto dispatchSimple = [this](Control::ActionId id) {
		Control::Action a;
		a.id = id;
		a.deck = deckIndex;
		dispatchAction(a);
	};
	if (button == &loopInBtn)     dispatchSimple(Control::ActionId::LoopIn);
	if (button == &loopOutBtn)    dispatchSimple(Control::ActionId::LoopOut);
	if (button == &reloopBtn)     dispatchSimple(Control::ActionId::Reloop);
	if (button == &loopHalveBtn)  dispatchSimple(Control::ActionId::LoopHalve);
	if (button == &loopDoubleBtn) dispatchSimple(Control::ActionId::LoopDouble);
	if (button == &loopClearBtn)  dispatchSimple(Control::ActionId::LoopClear);

	// Grid control buttons (Plan 08)
	const bool shiftHeld = juce::ModifierKeys::currentModifiers.isShiftDown();
	const double nudgeStepSecs = shiftHeld ? 0.010 : 0.001;

	if (button == &gridNudgeLeftBtn) {
		BeatGrid grid = player->getBeatGrid();
		grid.gridOffsetSecs -= nudgeStepSecs;
		grid.isManualOffset = true;
		player->setBeatGrid(grid);
		saveTrackData(grid);
	}

	if (button == &gridNudgeRightBtn) {
		BeatGrid grid = player->getBeatGrid();
		grid.gridOffsetSecs += nudgeStepSecs;
		grid.isManualOffset = true;
		player->setBeatGrid(grid);
		saveTrackData(grid);
	}

	if (button == &gridBeat1Btn) {
		if (player->isLoaded()) {
			const double len = player->getLengthInSeconds();
			if (len > 0.0) {
				BeatGrid grid = player->getBeatGrid();
				const double playheadSecs = player->getPositionRelative() * len;
				if (grid.bpm > 0.0) {
					const double beatPeriod = 60.0 / grid.bpm;
					double offset = std::fmod(playheadSecs, beatPeriod);
					if (offset < 0.0) offset += beatPeriod;
					grid.gridOffsetSecs = offset;
				}
				else {
					grid.gridOffsetSecs = playheadSecs;
				}
				grid.isManualOffset = true;
				grid.downbeatUncertain = false;
				player->setBeatGrid(grid);
				saveTrackData(grid);
			}
		}
	}

	if (button == &gridDoubleBtn || button == &gridHalveBtn) {
		BeatGrid grid = player->getBeatGrid();
		if (grid.bpm > 0.0) {
			const double factor = (button == &gridDoubleBtn) ? 2.0 : 0.5;
			const double newBpm = grid.bpm * factor;
			if (isPlausibleBpm(newBpm)) {
				grid.bpm = std::round(newBpm * 100.0) / 100.0;
				grid.isManualBpm = true;
				player->setBeatGrid(grid);
				if (beatSyncManager != nullptr)
					beatSyncManager->onBpmUpdated(deckIndex);
				updateGridBpmDisplay();
				saveTrackData(grid);
			}
		}
	}

	if (button == &tapTempoBtn) {
		const double now = juce::Time::getMillisecondCounterHiRes() / 1000.0;
		if (!tapTimes.empty() && (now - tapTimes.back()) > 3.0)
			tapTimes.clear(); // Reset if too long between taps

		tapTimes.push_back(now);
		if (tapTimes.size() > 16)
			tapTimes.erase(tapTimes.begin());

		// Compute median interval so one late/early tap does not skew BPM.
		if (tapTimes.size() >= 2) {
			std::vector<double> intervals;
			intervals.reserve(tapTimes.size() - 1);
			for (size_t k = 1; k < tapTimes.size(); ++k)
				intervals.push_back(tapTimes[k] - tapTimes[k - 1]);
			std::sort(intervals.begin(), intervals.end());
			const size_t mid = intervals.size() / 2;
			const double medianInterval = (intervals.size() % 2 == 1)
				? intervals[mid]
				: 0.5 * (intervals[mid - 1] + intervals[mid]);

			const double tapBpm = (medianInterval > 0.0) ? (60.0 / medianInterval) : 0.0;
			if (isPlausibleBpm(tapBpm)) {
				BeatGrid grid = player->getBeatGrid();
				grid.bpm = std::round(tapBpm * 100.0) / 100.0;
				grid.isManualBpm = true;

				// Also align the grid offset to the current playhead on tap.
				const double len = player->getLengthInSeconds();
				if (player->isLoaded() && len > 0.0) {
					const double beatPeriod = 60.0 / grid.bpm;
					const double playheadSecs = player->getPositionRelative() * len;
					double offset = std::fmod(playheadSecs, beatPeriod);
					if (offset < 0.0) offset += beatPeriod;
					grid.gridOffsetSecs = offset;
					grid.isManualOffset = true;
				}

				player->setBeatGrid(grid);
				if (beatSyncManager != nullptr)
					beatSyncManager->onBpmUpdated(deckIndex);
				updateGridBpmDisplay();
				saveTrackData(grid);
			}
		}
	}

	if (button == &gridResetBtn) {
		resetManualBeatGrid();
	}

	// Hot cue buttons (quantized for set and jump).
	// Plan 11 (H34): removed the 14x14 "x" click zone; delete via Shift+click or right-click menu.
	if (player->isLoaded()) {
		const bool shiftHeld = juce::ModifierKeys::currentModifiers.isShiftDown();
		for (int i = 0; i < (int) cues.size() && i < Control::DeckController::kNumHotCues; ++i) {
			if (button == cues[(size_t) i]) {
				const bool hasCue = deckController.getHotCues()[(size_t) i].isSet();
				if (shiftHeld && hasCue) {
					clearHotCue(i);
				} else {
					Control::Action a;
					a.deck  = deckIndex;
					a.index = i;
					a.id    = Control::ActionId::HotCue;
					dispatchAction(a);
				}
				break;
			}
		}
	}
};

//============================================================================== 

/**
 * Implementation of mouseDown method for DeckGUI
 *
 * Handles right-click context menu on cue buttons for set/jump/remove actions.
 */
void DeckGUI::mouseDown(const juce::MouseEvent& event) {
	if (!event.mods.isPopupMenu())
		return;

	auto* source = event.eventComponent;

	if (source == &speedSlider) {
		juce::PopupMenu menu;
		menu.addItem(1, "Reset to 0%");
		menu.showMenuAsync(juce::PopupMenu::Options(),
			[this](int result) {
				if (result == 1)
					speedSlider.setValue(0.0, juce::sendNotification);
			});
		return;
	}

	if (source == &lowBandFilter) {
		juce::PopupMenu menu;
		menu.addItem(1, "Reset to unity gain");
		menu.showMenuAsync(juce::PopupMenu::Options(),
			[this](int result) {
				if (result == 1)
					lowBandFilter.setValue(1.0, juce::sendNotification);
			});
		return;
	}

	if (source == &midBandFilter) {
		juce::PopupMenu menu;
		menu.addItem(1, "Reset to unity gain");
		menu.showMenuAsync(juce::PopupMenu::Options(),
			[this](int result) {
				if (result == 1)
					midBandFilter.setValue(1.0, juce::sendNotification);
			});
		return;
	}

	if (source == &highBandFilter) {
		juce::PopupMenu menu;
		menu.addItem(1, "Reset to unity gain");
		menu.showMenuAsync(juce::PopupMenu::Options(),
			[this](int result) {
				if (result == 1)
					highBandFilter.setValue(1.0, juce::sendNotification);
			});
		return;
	}

	if (!player->isLoaded())
		return;

	for (int i = 0; i < (int)cues.size() && i < Control::DeckController::kNumHotCues; ++i) {
		if (source == cues[i]) {
			const bool hasCue = deckController.getHotCues()[i].isSet();

			juce::PopupMenu menu;
			menu.addItem(1, "Set Cue Here");
			menu.addItem(2, "Jump to Cue", hasCue);
			menu.addItem(3, "Remove Cue", hasCue);

			menu.showMenuAsync(juce::PopupMenu::Options(),
				[this, i](int result) {
					if (result == 1) {
						const float hue = static_cast<float>(rand()) / static_cast<float>(RAND_MAX);
						deckController.setHotCueValue(i, player->getPositionRelative(), hue);
						saveHotCuesToCache();
					}
					else if (result == 2) {
						Control::Action a;
						a.id = Control::ActionId::HotCue;
						a.deck = deckIndex;
						a.index = i;
						dispatchAction(a);
					}
					else if (result == 3) {
						Control::Action a;
						a.id = Control::ActionId::HotCueClear;
						a.deck = deckIndex;
						a.index = i;
						dispatchAction(a);
					}
				});
			break;
		}
	}
}

//============================================================================== 

/**
 * Implementation of sliderValueChanged method for DeckGUI
 *
 * All juce::Slider data members are compared to the triggered juce::Slider pointer.
 * Based on which juce::Slider data member it is, calls a specific method in the
 * DJAudioPlayer instance.
 *
 */
void DeckGUI::sliderValueChanged(juce::Slider* slider) {

	if (slider == &speedSlider) {
		const double ratio = speedSliderValToRatio(slider->getValue());
		Control::Action a;
		a.id    = Control::ActionId::Tempo;
		a.deck  = deckIndex;
		a.value = Control::tempoToNormalized(ratio);
		dispatchAction(a);
	}

	if (slider == &lowBandFilter) {
		Control::Action a;
		a.id    = Control::ActionId::EqLow;
		a.deck  = deckIndex;
		a.value = Control::eqToNormalized(slider->getValue());
		dispatchAction(a);
		if (!suppressChainCallback && onFilterValueChanged)
			onFilterValueChanged(0, slider->getValue());
	}

	if (slider == &midBandFilter) {
		Control::Action a;
		a.id    = Control::ActionId::EqMid;
		a.deck  = deckIndex;
		a.value = Control::eqToNormalized(slider->getValue());
		dispatchAction(a);
		if (!suppressChainCallback && onFilterValueChanged)
			onFilterValueChanged(1, slider->getValue());
	}

	if (slider == &highBandFilter) {
		Control::Action a;
		a.id    = Control::ActionId::EqHigh;
		a.deck  = deckIndex;
		a.value = Control::eqToNormalized(slider->getValue());
		dispatchAction(a);
		if (!suppressChainCallback && onFilterValueChanged)
			onFilterValueChanged(2, slider->getValue());
	}
};

//============================================================================== 

/**
 * Implementation of isInterestedInFileDrag method for DeckGUI
 *
 * returns true
 *
 */
bool DeckGUI::isInterestedInFileDrag(const juce::StringArray& files) {
	return true;
};


/**
 * Implementation of filesDropped method for DeckGUI
 *
 * Checks if the files array is of size 1. Converts the files element
 * into a juce::File object, into a track object before loading the deck
 * with the track object.
 *
 */
void DeckGUI::filesDropped(const juce::StringArray& files, int x, int y) {
	DBG("DeckGUI::filesDropped");
	if (files.size() == 1 && x < getWidth() && y < getHeight()) {
		juce::File file = juce::File{ files[0] };
		// Hash on a worker thread to avoid blocking the message thread on disk I/O.
		juce::Component::SafePointer<DeckGUI> safeSelf(this);
		FileHasher::computeHashAsync(file, [safeSelf, file](juce::String hash) {
			if (auto* self = safeSelf.getComponent()) {
				track track{ file.getFileNameWithoutExtension(), 0, juce::URL{ file } };
				track.fileHash = hash;
				self->loadDeck(track);
			}
		});
	}
};

//============================================================================== 

/**
 * Implementation of timerCallback method for DeckGUI
 *
 * Continuously update any WaveformDisplay objects from the player's position.
 * Check if any WaveformDisplay objects' playback control is triggered, and setting
 * the DJAudioPlayer instance's playback with the triggered playback control value.
 * This is also where the DJAudioPlayer instance's root mean square value is updated.
 *
 */
void DeckGUI::timerCallback() {
	player->reclaimRetiredBuffers();
	waveformDisplay.setPlayingState(player->isPlaying());

	if (player->getLoadingState() == DJAudioPlayer::LoadingState::Loading) {
		const float prog = (audioEngine != nullptr) ? audioEngine->getLoadProgress(deckIndex) : 0.0f;
		const int pct = juce::jlimit(0, 100, (int) std::round(prog * 100.0f));
		loadingLabel.setText("Loading... " + juce::String(pct) + "%", juce::dontSendNotification);
		loadingLabel.setVisible(true);
		loadingLabel.toFront(false);
	}
	else if (loadFailedUntilMs > 0 && juce::Time::currentTimeMillis() >= loadFailedUntilMs) {
		loadFailedUntilMs = 0;
		loadingLabel.setVisible(false);
	}

	counter++;
	if (counter % 10 == 0) {
		flash = !flash;
		updateCueButtons();
	}

	// Plan 12: drag/scratch events are handled directly via callbacks.
	// Here we only keep non-dragged displays in sync with the audio engine.
	const double liveRelPos = player->getPositionRelative();
	for (auto* disp : displays) {
		if (disp != nullptr && disp->isFileLoaded() && !disp->isSliderDragged()) {
			disp->setPositionRelative(liveRelPos);
		}
	}

	volRMS = player->getRMSLevel(); // cached for external readers; DeckGUI doesn't draw meters

	// Update BPM display
	double currentBpm = player->getCurrentBpm();
	if (currentBpm > 0.0) {
		bpmValueLabel.setText(juce::String(currentBpm, 2), juce::dontSendNotification);
	}
	else if (bpmAnalyzing) {
		bpmValueLabel.setText(juce::String::fromUTF8("analysing\xe2\x80\xa6"), juce::dontSendNotification);
	}
	else {
		bpmValueLabel.setText("---", juce::dontSendNotification);
	}

	// Push BPM into the FX chain (drives beat-synced effect timings).
	// Only post when it actually changes to avoid spamming the FIFO.
	if (std::abs(currentBpm - lastFxBpmPushed) > 0.05) {
		AudioCommand bpmCmd;
		bpmCmd.tag = AudioCommand::Tag::FxSetBpm;
		bpmCmd.doublePayload = currentBpm;
		if (player->postCommand(bpmCmd))
			lastFxBpmPushed = currentBpm;
	}

	double speedRatio = player->getSpeedRatio();
	{
		const double pct = (speedRatio - 1.0) * 100.0;
		const bool nonZero = std::abs(pct) >= 0.005;
		const bool outOfRange = std::abs(pct) > (double) tempoRangePercent + 0.001;
		tempoOutOfRange = outOfRange;
		speedSlider.setColour(juce::Slider::trackColourId,
			outOfRange ? UI::accentWarning : UI::borderStrong);

		if (nonZero)
		{
			juce::String sign = pct > 0.0 ? "+" : "";
			bpmPercentLabel.setText(sign + juce::String(pct, 2) + "%", juce::dontSendNotification);
			const auto textCol = outOfRange ? UI::accentWarning
			                   : (pct > 0.0 ? juce::Colour(0x66, 0xff, 0x88)
			                                : juce::Colour(0xff, 0x66, 0x66));
			bpmPercentLabel.setColour(juce::Label::textColourId, textCol);
			bpmPercentLabel.setVisible(true);
		}
		else
		{
			bpmPercentLabel.setVisible(false);
		}
	}

	// Plan 13 (M22): update large remaining/elapsed time display with tempo-adjusted remaining.
	{
		const double lenSecs = player->getLengthInSeconds();
		const double elapsedSecs = juce::jlimit(0.0, lenSecs, player->getPositionRelative() * lenSecs);
		const double safeRate = juce::jmax(0.05, speedRatio);
		const double remainingSecs = lenSecs > 0.0 ? juce::jmax(0.0, (lenSecs - elapsedSecs) / safeRate) : 0.0;

		remainingWarningActive  = (lenSecs > 0.0 && remainingSecs <= 30.0);
		remainingCriticalActive = (lenSecs > 0.0 && remainingSecs <= 10.0);

		if (++blinkTickCounter >= 8)
		{
			blinkTickCounter = 0;
			blinkPhaseOn = ! blinkPhaseOn;
		}

		const juce::String elapsedStr   = formatTime(elapsedSecs);
		const juce::String remainingStr = "-" + formatTime(remainingSecs);

		timePrimaryLabel.setText(showRemainingTime ? remainingStr : elapsedStr, juce::dontSendNotification);
		timeSecondaryLabel.setText(showRemainingTime ? elapsedStr : remainingStr, juce::dontSendNotification);

		juce::Colour mainCol = UI::textPrimary;
		if (remainingCriticalActive)
			mainCol = blinkPhaseOn ? UI::accentWarning : UI::accentWarning.withAlpha(0.25f);
		else if (remainingWarningActive)
			mainCol = UI::accentWarning;
		timePrimaryLabel.setColour(juce::Label::textColourId, mainCol);
	}

	updateKeyLockButtonVisual();

	// Update beat grid data on waveform displays
	const BeatGrid& grid = player->getBeatGrid();
	for (auto* display : displays) {
		display->setBeatGrid(grid.bpm, grid.gridOffsetSecs, speedRatio);
		display->setLoopRegion(player->getLoopInRelative(), player->getLoopOutRelative(), player->isLooping());
	}

	// Update loop button highlights
	bool inSet = player->getLoopInRelative() >= 0.0;
	bool loopOn = player->isLooping();
	if (!pendingAction.isValid() || pendingAction.srcButton != &loopInBtn)
		loopInBtn.setColour(juce::TextButton::buttonColourId,
			inSet ? juce::Colours::blue.withAlpha(0.7f) : UI::bgRoot);
	reloopBtn.setColour(juce::TextButton::buttonColourId,
		loopOn ? juce::Colours::limegreen.withAlpha(0.6f) : UI::bgRoot);

	// Keep cue point button state in sync
	updateCuePointBtn();

	// Single 30 Hz controller tick (quantized actions + end-of-track auto-advance).
	deckController.tick();

	// Debounced cache save (Plan 09, M6): wait briefly so multiple loop/cue
	// changes batch into one write after the audio engine confirms the state.
	if (pendingCacheSave && juce::Time::getMillisecondCounterHiRes() / 1000.0 >= pendingCacheSaveAtSecs) {
		pendingCacheSave = false;
		saveHotCuesToCache();
	}

	// Read unified DeckState once and update play button only when changed.
	const auto deckState = deckController.getState();
	const bool showPlaying = deckState.shouldShowPlaying();
	if (showPlaying != lastRenderedPlaying) {
		lastRenderedPlaying = showPlaying;
		playButton.setToggleState(showPlaying, juce::NotificationType::dontSendNotification);
	}
}

//============================================================================== 

void DeckGUI::updateCueButtons()
{
	const auto& hc = deckController.getHotCues();
	for (int i = 0; i < (int)cues.size() && i < Control::DeckController::kNumHotCues; ++i) {
		juce::TextButton* thisButton = cues[i];
		const bool hasCue = hc[i].isSet();

		if (deckController.isActionPending(Control::ActionId::HotCue, i)) {
			// Keep orange - don't override
		}
		else if (hasCue && flash) {
			thisButton->setColour(juce::TextButton::ColourIds::buttonColourId,
				juce::Colour::fromHSL(hc[i].hue, 1.0f, 0.5f, 1.0f));
		}
		else {
			thisButton->setColour(juce::TextButton::ColourIds::buttonColourId, UI::bgRoot);
		}

		if (hasCue) {
			double cueSeconds = hc[i].relativePos * player->getLengthInSeconds();
			std::string timeStr = track::getLengthString(cueSeconds);
			thisButton->setButtonText(juce::String(timeStr) + "  x");
		}
		else {
			thisButton->setButtonText("");
		}
	}

	if (!cues.empty())
		cues[0]->getProperties().set("isStartCue", true);
}

//==============================================================================

/**
 * Implementation of loadDeck method for DeckGUI
 *
 * Loads the player with the track object.
 * Loads all WaveformDisplay objects with the track object.
 * Cue point data from previously loaded tracks are cleared.
 *
 */
void DeckGUI::loadDeck(track track) {
	// Plan 11 (H34): confirm before replacing a track that is currently playing.
	if (lockPlayingDeck && player != nullptr && player->isPlaying()) {
		juce::Component::SafePointer<DeckGUI> safeSelf(this);
		const int deckNum = deckIndex + 1;
		juce::AlertWindow::showOkCancelBox(
			juce::AlertWindow::WarningIcon,
			"Deck is playing",
			"Deck " + juce::String(deckNum) + " is playing. Load anyway?",
			"Load",
			"Cancel",
			this,
			juce::ModalCallbackFunction::create([safeSelf, track](int result) {
				if (result == 1) {
					if (auto* self = safeSelf.getComponent())
						self->performLoadDeck(track);
				}
			}));
		return;
	}

	performLoadDeck(std::move(track));
}

void DeckGUI::performLoadDeck(track track) {
	clearPendingAction();

	// Notify sync manager BEFORE loading so any active sync involving this
	// deck (or this deck as master) is disengaged cleanly first.
	if (syncManager != nullptr)
		syncManager->onTrackLoaded(deckIndex);

	// Stash the track - finishLoadDeck() needs it once loading completes.
	pendingTrack = track;

	if (audioEngine != nullptr) {
		// Asynchronous path: requestLoad returns immediately; the listener
		// callback (deckLoadingStateChanged) drives the loading overlay, and
		// the completion lambda invokes finishLoadDeck() on the message thread.
		audioEngine->requestLoad(deckIndex, track.url, [this](bool success) {
			if (success)
				finishLoadDeck();
		});
	}
	else {
		// Legacy synchronous path (shouldn't be hit when MainComponent wires
		// the engine, but kept for safety / future test harnesses).
		player->loadURL(track.url);
		if (player->isLoaded())
			finishLoadDeck();
	}
};

//==============================================================================

/**
 * Implementation of finishLoadDeck method for DeckGUI
 *
 * Final post-load setup that depends on the audio source being ready:
 * thumbnails, default gain, hot-cue clear, BPM cache lookup, autoplay.
 * Always runs on the message thread.
 */
void DeckGUI::finishLoadDeck() {
	if (! player->isLoaded())
		return;

	track& t = pendingTrack;
	const double loadedLenSecs = player->getLengthInSeconds();
	for (auto& display : displays) {
		if (display == nullptr) continue;
		display->loadTrack(t);
		if (loadedLenSecs > 0.0)
			display->setTotalLengthSeconds(loadedLenSecs);
		display->setWaveformData(nullptr); // placeholder while computing from TrackBuffer
	}

	deckController.clearAllHotCues();

	// Reset transport CUE point when a new track loads (restored from cache below)
	deckController.setTransportCuePos(-1.0);
	transportCuePos = -1.0;
	transportCuePreviewing = false;
	transportCuePreviewActive = false;
	updateCuePointBtn();
	updateTransportCueDisplays();

	// Update current track identity early so async callbacks below can stale-guard against it.
	currentTrackIdentity = t.identity;
	currentFileHash = t.fileHash;
	if (onTrackLoadedHistory)
		onTrackLoadedHistory(currentTrackIdentity, currentFileHash);
	trackDataLoaded = currentFileHash.isEmpty();
	hotCueDirtyBeforeLoad.fill(false);
	loopDirtyBeforeLoad = false;

	// Kick off off-thread multi-resolution waveform analysis directly from the
	// already-decoded TrackBuffer (Plan 12, H42). Supports progressive fill.
	{
		juce::Component::SafePointer<DeckGUI> safeSelf(this);
		const juce::String requestedHash = t.fileHash;
		auto buf = player->getTrackBuffer();
		auto applyData = [safeSelf, requestedHash](WaveformDataPtr data) {
			auto* self = safeSelf.getComponent();
			if (self == nullptr) return;
			if (self->currentFileHash != requestedHash) return;
			if (data == nullptr || data->empty()) return;
			for (auto* display : self->displays) {
				if (display != nullptr)
					display->setWaveformData(data);
			}
		};
		WaveformBandAnalyzer::analyzeAsync(
			t.url.getLocalFile(),
			t.fileHash,
			std::move(buf),
			applyData,
			applyData);
	}

	// Load beat grid config for this track on a worker thread to avoid
	// blocking the message thread on JSON disk I/O.
	bpmAnalyzing = currentFileHash.isNotEmpty();
	if (currentFileHash.isNotEmpty()) {
		juce::Component::SafePointer<DeckGUI> safeSelf(this);
		const juce::String requestedHash = currentFileHash;
		const juce::File localFile = t.url.getLocalFile();
		TrackDataCache::loadAsync(currentFileHash, [safeSelf, requestedHash, localFile](TrackData cached) {
			auto* self = safeSelf.getComponent();
			if (self == nullptr) return;
			// Stale-result guard: another track may have been loaded in the meantime.
			if (self->currentFileHash != requestedHash) return;

			// Plan 08 (H20): keep detected and manual grids strictly separate.
			self->player->setDetectedGrid(
				cached.detected.bpm,
				cached.detected.offsetSecs,
				cached.detected.altBpm,
				cached.detected.confidence,
				cached.detected.downbeatUncertain);

			if (cached.beatGrid.bpm > 0.0) {
				self->player->setBeatGrid(cached.beatGrid);
			}

			// Trigger high-priority background analysis if not yet analysed with
			// the current version (handles drag-and-drop and library upgrades).
			if (cached.detected.version < TrackData::kAnalysisVersion
				&& self->onRequestBpmAnalysis && localFile.existsAsFile()) {
				self->bpmAnalyzing = true;
				self->onRequestBpmAnalysis(localFile, requestedHash);
			}
			else {
				self->bpmAnalyzing = false;
			}
			// Plan 10 (M9): merge hot cues edited before cached data finished loading.
			// New user edits win for their slot; unmodified slots come from the file.
			bool anyEarlyEdit = self->loopDirtyBeforeLoad;
			for (int i = 0; i < (int)self->cues.size() && i < Control::DeckController::kNumHotCues; ++i) {
				if (self->hotCueDirtyBeforeLoad[(size_t)i]) {
					anyEarlyEdit = true;
					continue;
				}
				auto& cp = cached.hotCues[i];
				if (cp.relativePos >= 0.0)
					self->deckController.setHotCueValue(i, cp.relativePos, cp.hue);
				else
					self->deckController.clearHotCue(i);
			}
			self->waveformDisplay.setCuePoints(self->deckController.getHotCues());
			self->zoomedDisplay->setCuePoints(self->deckController.getHotCues());
			self->updateCueButtons();

			// Plan 09 (H9, M6): single atomic SetLoop command — restored loops
			// always start INACTIVE and never move the playhead.
			if (! self->loopDirtyBeforeLoad
			    && cached.loopInRelative >= 0.0 && cached.loopOutRelative > cached.loopInRelative) {
				double length = self->player->getLengthInSeconds();
				if (length > 0.0) {
					self->player->setLoop(cached.loopInRelative * length,
					                      cached.loopOutRelative * length,
					                      false);
				}
			}

			self->trackDataLoaded = true;
			self->hotCueDirtyBeforeLoad.fill(false);
			self->loopDirtyBeforeLoad = false;
			if (anyEarlyEdit)
				self->scheduleSaveHotCues();

			if (self->startAtFirstHotCueSetting) {
				if (cached.hotCues[0].relativePos >= 0.0)
					self->player->setPositionRelative(cached.hotCues[0].relativePos);
				else
					self->player->setPositionRelative(0.0);
			}

			self->player->setTrimDb(cached.trimDb);
			if (cached.cuePointRelative >= 0.0 && cached.cuePointRelative <= 1.0)
			{
				self->deckController.setTransportCuePos(cached.cuePointRelative);
				self->transportCuePos = cached.cuePointRelative;
				self->updateCuePointBtn();
				self->updateTransportCueDisplays();
			}
			self->updateGridBpmDisplay();
		});
	}
	updateGridBpmDisplay();

	// DeckController decides whether to auto-start (only if play was queued during load).
	deckController.onLoadingStateChanged(DJAudioPlayer::LoadingState::Loaded);
	const auto state = deckController.getState();
	lastRenderedPlaying = state.shouldShowPlaying();
	playButton.setToggleState(lastRenderedPlaying, juce::NotificationType::dontSendNotification);
}

//==============================================================================

/**
 * Implementation of deckLoadingStateChanged method for DeckGUI
 *
 * AudioEngine listener callback. Drives the "Loading…" overlay and disables
 * the play / load buttons while the deck is busy loading a track.
 */
void DeckGUI::deckLoadingStateChanged(int deckIdx, DJAudioPlayer::LoadingState newState) {
	if (deckIdx != deckIndex)
		return;

	const bool busy = (newState == DJAudioPlayer::LoadingState::Loading);
	playButton.setEnabled(! busy);
	loadButton.setEnabled(! busy);
	for (auto* cue : cues)
		cue->setEnabled(! busy);

	if (busy) {
		loadFailedUntilMs = 0;
		loadingLabel.setVisible(true);
		loadingLabel.toFront(false);
		const float prog = (audioEngine != nullptr) ? audioEngine->getLoadProgress(deckIndex) : 0.0f;
		const int pct = juce::jlimit(0, 100, (int) std::round(prog * 100.0f));
		loadingLabel.setText("Loading... " + juce::String(pct) + "%", juce::dontSendNotification);
	}
	else if (newState == DJAudioPlayer::LoadingState::Loaded) {
		loadFailedUntilMs = 0;
		loadingLabel.setVisible(false);
	}

	repaint();
}

void DeckGUI::deckLoadFailed(int deckIdx, const juce::String& fileName) {
	if (deckIdx != deckIndex)
		return;

	loadFailedUntilMs = juce::Time::currentTimeMillis() + 5000;
	const juce::String label = fileName.isNotEmpty()
		? "Could not load: " + fileName
		: "Could not load file";
	loadingLabel.setText(label, juce::dontSendNotification);
	loadingLabel.setVisible(true);
	loadingLabel.toFront(false);
	repaint();
}

//==============================================================================

/**
 * Implementation of saveTrackData method for DeckGUI
 *
 * Persists the given beat grid along with the detected BPM to the
 * track data cache, keyed by the current file hash.
 */
void DeckGUI::saveTrackData(const BeatGrid& grid) {
	if (currentFileHash.isEmpty())
		return;
	// Plan 08 (H20): only mutate manual overrides here; never overwrite detected data.
	TrackDataCache::updateAsync(currentFileHash, [grid](TrackData& data) {
		if (grid.isManualBpm && isPlausibleBpm(grid.bpm)) {
			data.manual.hasBpm = true;
			data.manual.bpm    = grid.bpm;
		}
		if (grid.isManualOffset) {
			data.manual.hasOffset  = true;
			data.manual.offsetSecs = grid.gridOffsetSecs;
		}
		data.resolveEffectiveBeatGrid();
	});
}

void DeckGUI::resetManualBeatGrid() {
	BeatGrid grid;
	grid.bpm               = player->getDetectedBpm();
	grid.gridOffsetSecs    = player->getDetectedOffsetSecs();
	grid.isManualBpm       = false;
	grid.isManualOffset    = false;
	grid.downbeatUncertain = player->isDetectedDownbeatUncertain();
	grid.syncSingleSection();
	player->setBeatGrid(grid);
	if (beatSyncManager != nullptr)
		beatSyncManager->onBpmUpdated(deckIndex);
	updateGridBpmDisplay();

	if (currentFileHash.isNotEmpty()) {
		TrackDataCache::updateAsync(currentFileHash, [](TrackData& data) {
			data.manual.hasBpm    = false;
			data.manual.bpm       = 0.0;
			data.manual.hasOffset = false;
			data.manual.offsetSecs = 0.0;
			data.resolveEffectiveBeatGrid();
		});
	}
}

void DeckGUI::onBpmAnalysisComplete(const juce::String& fileHash, const BpmResult& result) {
	if (fileHash.isEmpty() || fileHash != currentFileHash)
		return;

	bpmAnalyzing = false;

	// Store detected values without overwriting manual overrides (H20).
	player->setDetectedGrid(result.bpm, result.gridOffsetSecs, result.altBpm,
	                        result.confidence, result.downbeatUncertain);

	BeatGrid grid = player->getBeatGrid();
	if (!grid.isManualBpm)
		grid.bpm = result.bpm;
	if (!grid.isManualOffset) {
		grid.gridOffsetSecs    = result.gridOffsetSecs;
		grid.downbeatUncertain = result.downbeatUncertain;
	}
	grid.syncSingleSection();
	player->setBeatGrid(grid);

	if (beatSyncManager != nullptr)
		beatSyncManager->onBpmUpdated(deckIndex);

	updateGridBpmDisplay();
}

void DeckGUI::scheduleSaveHotCues() noexcept
{
	pendingCacheSave = true;
	pendingCacheSaveAtSecs = juce::Time::getMillisecondCounterHiRes() / 1000.0 + 0.20;
}

void DeckGUI::saveHotCuesToCache()
{
	if (currentFileHash.isEmpty())
		return;

	// Plan 10 (M9): never overwrite stored cues/loops before initial load finishes.
	if (! trackDataLoaded)
	{
		const auto& hc = deckController.getHotCues();
		for (int i = 0; i < 6; ++i)
			if (hc[i].isSet())
				hotCueDirtyBeforeLoad[(size_t)i] = true;
		if (player->getLoopInRelative() >= 0.0 || player->getLoopOutRelative() >= 0.0)
			loopDirtyBeforeLoad = true;
		return;
	}

	const auto& hc = deckController.getHotCues();
	std::array<CuePoint, 6> snapshot;
	for (int i = 0; i < 6; ++i)
	{
		if (hc[i].isSet())
		{
			snapshot[i].relativePos = hc[i].relativePos;
			snapshot[i].hue = hc[i].hue;
		}
		else
		{
			snapshot[i].relativePos = -1.0;
			snapshot[i].hue = 0.0f;
		}
	}

	const double loopIn = player->getLoopInRelative();
	const double loopOut = player->getLoopOutRelative();
	const bool loopActive = player->isLooping();

	TrackDataCache::updateAsync(currentFileHash,
	    [snapshot, loopIn, loopOut, loopActive](TrackData& data)
	    {
		for (int i = 0; i < 6; ++i)
			data.hotCues[i] = snapshot[i];
		data.loopInRelative = loopIn;
		data.loopOutRelative = loopOut;
		data.loopActive = loopActive;
	    });
}

void DeckGUI::triggerPlayStop()
{
	Control::Action a;
	a.id = Control::ActionId::PlayPause;
	a.deck = deckIndex;
	dispatchAction(a);
}

void DeckGUI::triggerLoopIn()
{
	loopInBtn.triggerClick();
}

void DeckGUI::triggerLoopOut()
{
	loopOutBtn.triggerClick();
}

void DeckGUI::triggerReloop()
{
	reloopBtn.triggerClick();
}

void DeckGUI::triggerBeatFxOn()
{
	beatFxOnButton.triggerClick();
}

void DeckGUI::setBeatFxWet(double wet)
{
	wet = juce::jlimit(0.0, 1.0, wet);
	beatFxWetSlider.setValue(wet, juce::sendNotification);
}

void DeckGUI::triggerSyncEngage()
{
	syncEngageBtn.triggerClick();
}

void DeckGUI::triggerMaster()
{
	masterToggleBtn.triggerClick();
}

bool DeckGUI::isBeatFxOn() const noexcept
{
    return beatFxOnButton.getToggleState();
}

void DeckGUI::jumpToHotCue(int index)
{
	if (index < 0 || index >= Control::DeckController::kNumHotCues)
		return;
	if (! deckController.getHotCues()[index].isSet())
		return;

	Control::Action a;
	a.id = Control::ActionId::HotCue;
	a.deck = deckIndex;
	a.index = index;
	dispatchAction(a);
}

bool DeckGUI::isHotCueSet(int index) const noexcept
{
	if (index < 0 || index >= Control::DeckController::kNumHotCues)
		return false;
	return deckController.getHotCues()[index].isSet();
}

void DeckGUI::setHotCue(int index)
{
	if (index < 0 || index >= Control::DeckController::kNumHotCues)
		return;

	Control::Action a;
	a.id = Control::ActionId::HotCue;
	a.deck = deckIndex;
	a.index = index;
	dispatchAction(a);
}

void DeckGUI::clearHotCue(int index)
{
	if (index < 0 || index >= Control::DeckController::kNumHotCues)
		return;

	const auto prev = deckController.getHotCues()[(size_t) index];
	if (prev.isSet())
	{
		class ClearCueUndoAction : public juce::UndoableAction
		{
		public:
			ClearCueUndoAction(DeckGUI& deckRef, int cueIdx, Control::CuePoint oldCue)
				: deck(deckRef), index(cueIdx), previous(oldCue)
			{}

			bool perform() override
			{
				Control::Action a;
				a.id = Control::ActionId::HotCueClear;
				a.deck = deck.deckIndex;
				a.index = index;
				deck.dispatchAction(a);
				return true;
			}

			bool undo() override
			{
				deck.deckController.setHotCueValue(index, previous.relativePos, previous.hue);
				deck.saveHotCuesToCache();
				return true;
			}

		private:
			DeckGUI& deck;
			int index;
			Control::CuePoint previous;
		};

		hotCueUndoManager.beginNewTransaction("Remove hot cue");
		hotCueUndoManager.perform(new ClearCueUndoAction(*this, index, prev));

		if (onUndoNotification)
			onUndoNotification("Hot cue removed");
		return;
	}

	Control::Action a;
	a.id = Control::ActionId::HotCueClear;
	a.deck = deckIndex;
	a.index = index;
	dispatchAction(a);
}

bool DeckGUI::undoLastHotCueAction()
{
	return hotCueUndoManager.undo();
}

void DeckGUI::setOverviewClickJumpsWhilePlaying(bool jump)
{
	waveformDisplay.setClickJumpsWhilePlaying(jump);
}

bool DeckGUI::isDeckPlaying() const noexcept
{
	return player != nullptr && player->isPlaying();
}

double DeckGUI::getEffectiveBpm() const noexcept
{
	if (player == nullptr)
		return 0.0;
	const double baseBpm = player->getBeatGrid().bpm;
	if (baseBpm <= 0.0)
		return 0.0;
	return baseBpm * speedSliderValToRatio(speedSlider.getValue());
}

void DeckGUI::setQueueTracks(const std::vector<track>& tracks)
{
	if (queueWidget != nullptr)
		queueWidget->setTracks(tracks);
}

std::vector<track> DeckGUI::getQueueTracks() const
{
	return (queueWidget != nullptr) ? queueWidget->getTracks() : std::vector<track>{};
}

void DeckGUI::setResolveQueueDragSource(std::function<track(const juce::var&)> fn)
{
	if (queueWidget != nullptr)
		queueWidget->resolveDragSource = std::move(fn);
}

void DeckGUI::setStartAtFirstHotCue(bool value) noexcept
{
	startAtFirstHotCueSetting = value;
}

//==============================================================================

/**
 * Implementation of setCueButtonsVisible method for DeckGUI
 *
 * Shows or hides all cue buttons.
 */
void DeckGUI::setCueButtonsVisible(bool visible) {
	for (auto& cue : cues)
		cue->setVisible(visible);
}

/**
 * Implementation of setGridControlsVisible method for DeckGUI
 *
 * Shows or hides all beat grid control components.
 */
void DeckGUI::setGridControlsVisible(bool visible) {
	gridBpmLabel.setVisible(visible);
	gridBpmEditor.setVisible(visible);
	gridNudgeLeftBtn.setVisible(visible);
	gridNudgeRightBtn.setVisible(visible);
	gridOffsetLabel.setVisible(visible);
	tapTempoBtn.setVisible(visible);
	gridResetBtn.setVisible(visible);
	gridBeat1Btn.setVisible(visible);
	gridDoubleBtn.setVisible(visible);
	gridHalveBtn.setVisible(visible);
}

/**
 * Implementation of updateGridBpmDisplay method for DeckGUI
 *
 * Updates the grid BPM editor text from the player's current beat grid.
 */
void DeckGUI::updateGridBpmDisplay() {
	double bpm = player->getBeatGrid().bpm;
	gridBpmEditorDirty = false;
	if (bpm > 0.0)
		gridBpmEditor.setText(juce::String(bpm, 2), false);
	else
		gridBpmEditor.setText("", false);
}

//==============================================================================

/**
 * Implementation of setBeatJumpControlsVisible method for DeckGUI
 *
 * Shows or hides all beat jump control components.
 */
void DeckGUI::setBeatJumpControlsVisible(bool visible) {
	jumpBackward16Btn.setVisible(visible);
	jumpBackward8Btn.setVisible(visible);
	jumpBackward4Btn.setVisible(visible);
	jumpBackward1Btn.setVisible(visible);
	jumpForward1Btn.setVisible(visible);
	jumpForward4Btn.setVisible(visible);
	jumpForward8Btn.setVisible(visible);
	jumpForward16Btn.setVisible(visible);
	jumpLabel.setVisible(visible);
}

//==============================================================================

/**
 * Implementation of setLoopControlsVisible method for DeckGUI
 *
 * Shows or hides all loop control components.
 */
void DeckGUI::setLoopControlsVisible(bool visible) {
	loopInBtn.setVisible(visible);
	loopOutBtn.setVisible(visible);
	reloopBtn.setVisible(visible);
	loopHalveBtn.setVisible(visible);
	loopDoubleBtn.setVisible(visible);
	loopClearBtn.setVisible(visible);
}

//==============================================================================

/**
 * Implementation of setQuantizeControlsVisible method for DeckGUI
 *
 * Shows or hides the quantize label and combo box.
 */
void DeckGUI::setQuantizeControlsVisible(bool visible) {
	quantizeLabel.setVisible(visible);
	quantizeComboBox.setVisible(visible);
}

//==============================================================================

/**
 * Implementation of setSyncControlsVisible method for DeckGUI
 *
 * Shows or hides the sync tab controls.
 */
void DeckGUI::setSyncControlsVisible(bool visible) {
	masterToggleBtn.setVisible(visible);
	syncEngageBtn.setVisible(visible);
	multHalfBtn.setVisible(visible);
	multOneBtn.setVisible(visible);
	multTwoBtn.setVisible(visible);
	targetBpmLabel.setVisible(visible);
	syncStatusLabel.setVisible(visible);
	snapBox.setVisible(visible);
	syncResetBtn.setVisible(visible);
}

//==============================================================================

/**
 * Implementation of syncStateChanged method for DeckGUI
 *
 * Called by BeatSyncManager when sync state changes. Refreshes UI controls
 * (button toggle states, target BPM, status label) and locks/unlocks the
 * speed slider for slaves.
 */
void DeckGUI::syncStateChanged() {
	if (syncManager == nullptr) return;

	bool isMaster = syncManager->isMaster(deckIndex);
	bool isSynced = syncManager->isSynced(deckIndex);
	juce::String status = syncManager->getStatus(deckIndex);
	bool outOfRange = (status == "OUT OF RANGE");
	bool drifting   = (status == "DRIFTING");
	bool noBpm      = (status == "NO BPM");
	bool tempoOnly  = (status == "TEMPO");

	// Toggle states (without firing handlers).
	masterToggleBtn.setToggleState(isMaster, juce::dontSendNotification);
	syncEngageBtn.setToggleState(isSynced && !outOfRange && !noBpm, juce::dontSendNotification);
	fastSyncBtn.setToggleState(isSynced && !outOfRange && !noBpm, juce::dontSendNotification);

	// Plan 09 (H21): show status directly on the SYNC button itself.
	juce::String btnLabel = "SYNC";
	if (isMaster)              btnLabel = "MASTER";
	else if (outOfRange)       btnLabel = "RANGE";
	else if (noBpm)            btnLabel = "NO BPM";
	else if (drifting)         btnLabel = "DRIFT";
	else if (tempoOnly)        btnLabel = "TEMPO";
	else if (isSynced)         btnLabel = "SYNCED";
	syncEngageBtn.setButtonText(btnLabel);

	// Status-driven tint on the engage + fast-sync buttons.
	juce::Colour offColour = UI::bgRoot;
	if (isSynced && (outOfRange || drifting || noBpm))
		offColour = UI::accentWarning.withAlpha(0.6f);
	else if (isSynced)
		offColour = UI::accentPositive.withAlpha(0.7f);
	syncEngageBtn.setColour(juce::TextButton::buttonColourId, offColour);
	// fastSyncBtn is an icon DrawableButton - the normalImageOn (green bolt)
	// is shown via toggle state. Also set backgroundColourId so any
	// circularOutline LookAndFeel path reflects the active colour.
	juce::Colour fastSyncBg = juce::Colours::transparentBlack;
	if (isSynced && (outOfRange || drifting || noBpm))
		fastSyncBg = UI::accentWarning.withAlpha(0.6f);
	else if (isSynced)
		fastSyncBg = UI::accentPositive.withAlpha(0.85f);
	fastSyncBtn.setColour(juce::DrawableButton::backgroundColourId, fastSyncBg);
	fastSyncBtn.repaint();

	// Target BPM display.
	double tgt = syncManager->getTargetBpm(deckIndex);
	if (isSynced && tgt > 0.0)
		targetBpmLabel.setText(juce::String(juce::CharPointer_UTF8("\xe2\x86\x92 ")) + juce::String(tgt, 1), juce::dontSendNotification);
	else
		targetBpmLabel.setText(juce::String(juce::CharPointer_UTF8("\xe2\x86\x92 ---")), juce::dontSendNotification);

	// Status label.
	syncStatusLabel.setText(status, juce::dontSendNotification);

	// Lock slave's speed slider while synced; master and disengaged decks
	// retain manual control. The actual sync ratio may exceed the slider's
	// visual range; we don't try to mirror it on the slider - targetBpmLabel
	// shows the resolved BPM instead.
	// Keep the slider enabled and mirror the engine ratio onto it (slider
	// auto-clamps to its visual range). Any user interaction will fire
	// sliderValueChanged, where we then disengage sync - so the slider acts
	// as a quick-disengage handle while still showing the synced position.
	if (!speedSlider.isEnabled())
		speedSlider.setEnabled(true);

	double sr = player->getSpeedRatio();
	const double sliderTarget = ratioToSpeedSliderVal(sr);
	if (std::abs(speedSlider.getValue() - sliderTarget) > 1e-3)
		speedSlider.setValue(sliderTarget, juce::dontSendNotification);

	// Master can't simultaneously be a slave: disable the SYNC engage button.
	syncEngageBtn.setEnabled(!isMaster);
	fastSyncBtn.setEnabled(!isMaster);

	// Reflect manager's snap selection in the combo box.
	int sb = syncManager->getSnapBeats();
	int wantId = (sb == 4 ? 1 : sb == 2 ? 2 : 3);
	if (snapBox.getSelectedId() != wantId)
		snapBox.setSelectedId(wantId, juce::dontSendNotification);

	repaint();
}

//==============================================================================

/**
 * Implementation of propagateSpeedToDisplays method for DeckGUI
 *
 * Pushes the current speed ratio to all waveform displays so they visually
 * stretch/squish to reflect the post-sync tempo.
 */
void DeckGUI::propagateSpeedToDisplays() {
	const BeatGrid& grid = player->getBeatGrid();
	double sr = player->getSpeedRatio();
	for (auto* display : displays)
		display->setBeatGrid(grid.bpm, grid.gridOffsetSecs, sr);
}

//==============================================================================

/**
 * Implementation of getQuantizeIntervalSecs method for DeckGUI
 *
 * Maps the quantize ComboBox selection to a duration in seconds
 * based on the current beat grid BPM. Returns 0.0 when quantize
 * is disabled or no BPM is available.
 */
double DeckGUI::getQuantizeIntervalSecs() const {
	double bpm = player->getBeatGrid().bpm;
	if (bpm <= 0.0)
		return 0.0;

	double beatSecs = 60.0 / bpm;
	int id = quantizeComboBox.getSelectedId();

	switch (id) {
		case 2:  return 4.0 * beatSecs;             // 1 Bar
		case 3:  return 2.0 * beatSecs;             // 1/2 Bar
		case 4:  return (4.0 / 3.0) * beatSecs;    // 1/3 Bar
		case 5:  return beatSecs;                    // 1/4 Bar (1 beat)
		case 6:  return (4.0 / 5.0) * beatSecs;    // 1/5 Bar
		case 7:  return (4.0 / 6.0) * beatSecs;    // 1/6 Bar
		case 8:  return (4.0 / 7.0) * beatSecs;    // 1/7 Bar
		case 9:  return 0.5 * beatSecs;             // 1/8 Bar
		case 10: return (4.0 / 9.0) * beatSecs;    // 1/9 Bar
		case 11: return (4.0 / 32.0) * beatSecs;   // 1/32 Bar
		default: return 0.0;                         // None (id 1) or unknown
	}
}

//==============================================================================

/**
 * Implementation of getNextQuantizeBoundarySecs method for DeckGUI
 *
 * Given the current playback position in seconds, returns the next
 * beat-grid-aligned quantize boundary in track time. If quantize is
 * off, returns the current position unchanged.
 */
double DeckGUI::getNextQuantizeBoundarySecs(double currentSecs) const {
	double interval = getQuantizeIntervalSecs();
	if (interval <= 0.0)
		return currentSecs;

	double offset = player->getBeatGrid().gridOffsetSecs;
	double intervals = (currentSecs - offset) / interval;
	double nextIdx = std::floor(intervals + 1e-9) + 1.0;
	return offset + nextIdx * interval;
}

//==============================================================================

/**
 * Implementation of clearPendingAction method for DeckGUI
 *
 * Reverts the visual state of the pending button and clears the action.
 */
void DeckGUI::clearPendingAction() {
	if (pendingAction.srcButton != nullptr) {
		if (pendingAction.srcButton == &playButton) {
			playButton.setColour(juce::DrawableButton::backgroundColourId,
				juce::Colours::transparentBlack);
		}
		else {
			pendingAction.srcButton->setColour(juce::TextButton::buttonColourId,
				UI::bgRoot);
		}
	}
	pendingAction.clear();
}

//==============================================================================

/**
 * Implementation of executePendingAction method for DeckGUI
 *
 * Dispatches the stored pending action to the appropriate player method,
 * then clears the pending state and reverts the button colour.
 */
void DeckGUI::executePendingAction() {
	auto action = pendingAction;
	clearPendingAction();

	switch (action.type) {
		case PendingQuantizeAction::Type::PlayStart:
			playButton.setToggleState(true, juce::NotificationType::dontSendNotification);
			player->start();
			break;
		case PendingQuantizeAction::Type::PlayStop:
			playButton.setToggleState(false, juce::NotificationType::dontSendNotification);
			player->stop();
			break;
		case PendingQuantizeAction::Type::LoopIn:
			player->setLoopIn();
			{
				juce::Component::SafePointer<DeckGUI> safeSelf(this);
				juce::MessageManager::callAsync([safeSelf] {
					if (auto* self = safeSelf.getComponent()) self->saveHotCuesToCache();
				});
			}
			break;
		case PendingQuantizeAction::Type::LoopOut:
			player->setLoopOut();
			{
				juce::Component::SafePointer<DeckGUI> safeSelf(this);
				juce::MessageManager::callAsync([safeSelf] {
					if (auto* self = safeSelf.getComponent()) self->saveHotCuesToCache();
				});
			}
			break;
		case PendingQuantizeAction::Type::LoopHalve:
			player->halveLoop();
			{
				juce::Component::SafePointer<DeckGUI> safeSelf(this);
				juce::MessageManager::callAsync([safeSelf] {
					if (auto* self = safeSelf.getComponent()) self->saveHotCuesToCache();
				});
			}
			break;
		case PendingQuantizeAction::Type::LoopDouble:
			player->doubleLoop();
			{
				juce::Component::SafePointer<DeckGUI> safeSelf(this);
				juce::MessageManager::callAsync([safeSelf] {
					if (auto* self = safeSelf.getComponent()) self->saveHotCuesToCache();
				});
			}
			break;
		case PendingQuantizeAction::Type::BeatJump:
			player->beatJump(action.beatJumpBeats);
			break;
		case PendingQuantizeAction::Type::HotCueJump:
			player->setPositionRelative(action.hotCueRelPos);
			if (! player->isPlaying()) {
				playButton.setToggleState(true, juce::NotificationType::dontSendNotification);
				player->start();
			}
			break;
		case PendingQuantizeAction::Type::HotCueSet:
			if (action.cueButtonTarget != nullptr) {
				for (int i = 0; i < (int)cues.size() && i < Control::DeckController::kNumHotCues; ++i) {
					if (cues[i] == action.cueButtonTarget) {
						deckController.setHotCueValue(i, player->getPositionRelative(), action.hotCueHue);
						saveHotCuesToCache();
						break;
					}
				}
			}
			break;
		default:
			break;
	}
}

//==============================================================================

/**
 * Implementation of queueOrExecute method for DeckGUI
 *
 * If quantize is active and the player is playing, calculates the next
 * quantize boundary and arms the action with an orange button highlight.
 * If the same button is already pending, cancels the pending action.
 * Otherwise executes the action immediately.
 */
void DeckGUI::queueOrExecute(PendingQuantizeAction::Type type, juce::Button* btn,
                              int beats, double hotCueRelPos,
                              double hotCueSetPos, float hotCueHue,
                              juce::TextButton* cueBtnTarget) {
	double interval = getQuantizeIntervalSecs();

	// Cancel if same button already pending
	if (pendingAction.isValid() && pendingAction.srcButton == btn) {
		clearPendingAction();
		return;
	}

	// Execute immediately if quantize is off or player isn't playing
	if (interval <= 0.0 || !player->isPlaying()) {
		// Clear any existing pending action first
		if (pendingAction.isValid())
			clearPendingAction();

		PendingQuantizeAction immediate;
		immediate.type = type;
		immediate.beatJumpBeats = beats;
		immediate.hotCueRelPos = hotCueRelPos;
		immediate.hotCueSetPos = hotCueSetPos;
		immediate.hotCueHue = hotCueHue;
		immediate.cueButtonTarget = cueBtnTarget;
		pendingAction = immediate;
		executePendingAction();
		return;
	}

	// Queue: calculate fire time
	if (pendingAction.isValid())
		clearPendingAction();

	double currentSecs = player->getPositionRelative() * player->getLengthInSeconds();
	double nextBoundary = getNextQuantizeBoundarySecs(currentSecs);
	double sr = juce::jmax(0.0001, player->getSpeedRatio());
	double now = juce::Time::getMillisecondCounterHiRes() / 1000.0;
	double fireAt = now + (nextBoundary - currentSecs) / sr;

	pendingAction.type = type;
	pendingAction.fireAtRealTime = fireAt;
	pendingAction.srcButton = btn;
	pendingAction.beatJumpBeats = beats;
	pendingAction.hotCueRelPos = hotCueRelPos;
	pendingAction.hotCueSetPos = hotCueSetPos;
	pendingAction.hotCueHue = hotCueHue;
	pendingAction.cueButtonTarget = cueBtnTarget;

	// Highlight button orange
	if (btn == &playButton) {
		playButton.setColour(juce::DrawableButton::backgroundColourId,
			UI::accentWarning.withAlpha(0.7f));
	}
	else {
		btn->setColour(juce::TextButton::buttonColourId,
			UI::accentWarning.withAlpha(0.8f));
	}
}

//==============================================================================
//
//                              FX panels (P.FX / B.FX / R.FX)
//
//==============================================================================

/**
 * Builds the Pad / Beat / Release FX UI controls and attaches their listeners.
 *
 * Pad FX  : 4×2 grid of momentary tiles (mouseDown engages, mouseUp releases).
 * Beat FX : drop-down + division box + ON/OFF toggle + WET slider + EDIT button.
 * Release FX : 3 momentary tiles (V.Brake, R.Echo, Back Spin).
 *
 * Tiles are added as child components but kept hidden initially - the HotCues
 * tab is the default selected tab.
 */
void DeckGUI::buildFxPanels()
{
	const auto themeMid = juce::Colours::black;

	// ---- Pad FX tiles (only available effects; no empty trailing tile) -------
	{
		auto procs = FxFactory::buildCategory(FxCategory::Pad);
		padFxTiles.reserve(procs.size());
		for (int i = 1; i < (int) procs.size(); ++i) {
			if (! procs[(size_t) i]->isAvailable()) continue;
			const FxId fxId = procs[(size_t) i]->getId();
			const int tileIndex = (int) padFxTiles.size();
			auto tile = std::make_unique<MomentaryFxTile>();
			tile->setButtonText(procs[(size_t) i]->getName());
			tile->setColour(juce::TextButton::buttonColourId, themeMid);
			tile->setColour(juce::TextButton::buttonOnColourId, theme.withAlpha(0.85f));
			tile->setColour(juce::TextButton::textColourOffId, juce::Colours::white);
			tile->setColour(juce::TextButton::textColourOnId,  juce::Colours::black);
			tile->setLookAndFeel(&customLookAndFeel);

			tile->onEngageChanged = [this, fxId, tileIndex](bool engaged) {
				if (engaged) {
					postFxSelectAndEngage(FxCategory::Pad, fxId, true);
					padFxHeldIndex = tileIndex;
				}
				else {
					postFxSelectAndEngage(FxCategory::Pad, fxId, false);
					padFxHeldIndex = -1;
				}
			};
			// Right-click opens modal for the clicked effect ID without changing active FX.
			tile->onShowParameters = [this, fxId, tileIndex]() {
				if (tileIndex >= 0 && tileIndex < (int) padFxTiles.size())
					showFxParameterModal(FxCategory::Pad, fxId, padFxTiles[(size_t) tileIndex].get());
			};

			transportContainer.addChildComponent(*tile);
			padFxTiles.push_back(std::move(tile));
		}
	}

	// ---- Beat FX selector / division / on / wet / edit -----------------------
	{
		auto procs = FxFactory::buildCategory(FxCategory::Beat);
		beatFxSelector.clear(juce::dontSendNotification);
		for (int i = 0; i < (int) procs.size(); ++i) {
			if (i > 0 && ! procs[(size_t) i]->isAvailable()) continue;
			const FxId fxId = procs[(size_t) i]->getId();
			beatFxSelector.addItem(procs[(size_t) i]->getName(), (int) fxId + 1); // ComboBox ids are 1-based
		}
		beatFxSelector.setSelectedId((int) FxId::None + 1, juce::dontSendNotification);
		beatFxSelector.setColour(juce::ComboBox::backgroundColourId, UI::bgRoot);
		beatFxSelector.setColour(juce::ComboBox::textColourId, juce::Colours::white);
		beatFxSelector.setColour(juce::ComboBox::outlineColourId, theme.withAlpha(0.5f));
		beatFxSelector.setLookAndFeel(&customLookAndFeel);
		beatFxSelector.onChange = [this]() {
			const int sel = beatFxSelector.getSelectedId();
			if (sel <= 0) return;
			const FxId fxId = (FxId) (sel - 1);
			const bool isOn = beatFxOnButton.getToggleState();
			postFxSelectAndEngage(FxCategory::Beat, fxId, isOn);
			refreshFxUiFor(fxId);
		};
		transportContainer.addChildComponent(beatFxSelector);

		// Beat division: maps 1..7 -> 1/16, 1/8, 1/4, 1/2, 1, 2, 4 beats.
		beatFxDivisionBox.clear(juce::dontSendNotification);
		for (int i = 0; i < 7; ++i)
			beatFxDivisionBox.addItem(FxParameter::beatDivisionLabel(i), i + 1);
		beatFxDivisionBox.setSelectedId(4, juce::dontSendNotification); // 1/2 default (matches Echo)
		beatFxDivisionBox.setColour(juce::ComboBox::backgroundColourId, UI::bgRoot);
		beatFxDivisionBox.setColour(juce::ComboBox::textColourId, juce::Colours::white);
		beatFxDivisionBox.setColour(juce::ComboBox::outlineColourId, theme.withAlpha(0.5f));
		beatFxDivisionBox.setLookAndFeel(&customLookAndFeel);
		beatFxDivisionBox.onChange = [this]() {
			auto& chain = player->getFxChain();
			const int sel = beatFxSelector.getSelectedId();
			const FxId fxId = sel > 0 ? (FxId) (sel - 1) : chain.getActiveId(FxCategory::Beat);
			if (auto* fx = chain.getProcessorById(FxCategory::Beat, fxId)) {
				for (auto& p : fx->getParameters()) {
					if (p.isBeatDivision()) {
						double code = beatFxDivisionBox.getSelectedId() - 1; // 0..6
						p.set(code);
						break;
					}
				}
			}
		};
		transportContainer.addChildComponent(beatFxDivisionBox);

		beatFxOnButton.setClickingTogglesState(true);
		beatFxOnButton.addListener(this);
		beatFxOnButton.setColour(juce::TextButton::buttonColourId, UI::bgRoot);
		beatFxOnButton.setColour(juce::TextButton::buttonOnColourId, theme.withAlpha(0.85f));
		beatFxOnButton.setColour(juce::TextButton::textColourOffId, juce::Colours::white);
		beatFxOnButton.setColour(juce::TextButton::textColourOnId,  juce::Colours::black);
		beatFxOnButton.setLookAndFeel(&customLookAndFeel);
		transportContainer.addChildComponent(beatFxOnButton);

		beatFxWetSlider.setSliderStyle(juce::Slider::LinearHorizontal);
		beatFxWetSlider.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
		beatFxWetSlider.setRange(0.0, 1.0, 0.01);
		beatFxWetSlider.setValue(0.5, juce::dontSendNotification);
		beatFxWetSlider.setColour(juce::Slider::thumbColourId, theme);
		beatFxWetSlider.onValueChange = [this]() {
			auto& chain = player->getFxChain();
			const int sel = beatFxSelector.getSelectedId();
			const FxId fxId = sel > 0 ? (FxId) (sel - 1) : chain.getActiveId(FxCategory::Beat);
			if (auto* fx = chain.getProcessorById(FxCategory::Beat, fxId)) {
				for (auto& p : fx->getParameters()) {
					if (p.id == "wet" || p.name == "Wet" || p.name == "Mix") {
						p.set(beatFxWetSlider.getValue());
						break;
					}
				}
			}
		};
		transportContainer.addChildComponent(beatFxWetSlider);

		beatFxWetLabel.setJustificationType(juce::Justification::centred);
		beatFxWetLabel.setColour(juce::Label::textColourId, juce::Colours::white);
		transportContainer.addChildComponent(beatFxWetLabel);

		beatFxEditButton.addListener(this);
		beatFxEditButton.setColour(juce::TextButton::buttonColourId, UI::bgRoot);
		beatFxEditButton.setColour(juce::TextButton::textColourOffId, juce::Colours::white);
		beatFxEditButton.setLookAndFeel(&customLookAndFeel);
		transportContainer.addChildComponent(beatFxEditButton);
	}

	// ---- Release FX tiles ----------------------------------------------------
	{
		auto procs = FxFactory::buildCategory(FxCategory::Release);
		releaseFxTiles.reserve(procs.size());
		for (int i = 1; i < (int) procs.size(); ++i) {
			if (! procs[(size_t) i]->isAvailable()) continue;
			const FxId fxId = procs[(size_t) i]->getId();
			const int tileIndex = (int) releaseFxTiles.size();
			auto tile = std::make_unique<MomentaryFxTile>();
			tile->setButtonText(procs[(size_t) i]->getName());
			tile->setColour(juce::TextButton::buttonColourId, themeMid);
			tile->setColour(juce::TextButton::buttonOnColourId, theme.withAlpha(0.85f));
			tile->setColour(juce::TextButton::textColourOffId, juce::Colours::white);
			tile->setColour(juce::TextButton::textColourOnId,  juce::Colours::black);
			tile->setLookAndFeel(&customLookAndFeel);

			tile->onEngageChanged = [this, fxId, tileIndex](bool engaged) {
				if (engaged) {
					postFxSelectAndEngage(FxCategory::Release, fxId, true);
					releaseFxHeldIndex = tileIndex;
				}
				else {
					postFxSelectAndEngage(FxCategory::Release, fxId, false);
					releaseFxHeldIndex = -1;
				}
			};
			tile->onShowParameters = [this, fxId, tileIndex]() {
				if (tileIndex >= 0 && tileIndex < (int) releaseFxTiles.size())
					showFxParameterModal(FxCategory::Release, fxId, releaseFxTiles[(size_t) tileIndex].get());
			};
			transportContainer.addChildComponent(*tile);
			releaseFxTiles.push_back(std::move(tile));
		}
	}
}

//==============================================================================

/** Shows or hides the Pad FX tiles. */
void DeckGUI::setPadFxControlsVisible(bool visible)
{
	for (auto& tile : padFxTiles) tile->setVisible(visible);
}

/** Shows or hides the Beat FX controls. */
void DeckGUI::setBeatFxControlsVisible(bool visible)
{
	beatFxSelector   .setVisible(visible);
	if (visible)
	{
		const int sel = beatFxSelector.getSelectedId();
		const FxId fxId = sel > 0 ? (FxId) (sel - 1) : player->getFxChain().getActiveId(FxCategory::Beat);
		bool hasBeatDiv = false;
		if (auto* fx = player->getFxChain().getProcessorById(FxCategory::Beat, fxId))
			for (const auto& p : fx->getParameters())
				if (p.isBeatDivision()) { hasBeatDiv = true; break; }
		beatFxDivisionBox.setVisible(hasBeatDiv);
	}
	else
	{
		beatFxDivisionBox.setVisible(false);
	}
	beatFxOnButton   .setVisible(visible);
	beatFxWetSlider  .setVisible(visible);
	beatFxWetLabel   .setVisible(visible);
	beatFxEditButton .setVisible(visible);
}

/** Shows or hides the Release FX tiles. */
void DeckGUI::setReleaseFxControlsVisible(bool visible)
{
	for (auto& tile : releaseFxTiles) tile->setVisible(visible);
}

//==============================================================================

/**
 * Refreshes the on-screen state (toggle/selection) of the FX panels to match
 * the underlying FxChain. Called whenever an FX tab is opened so the UI
 * reflects values that may have been loaded from FxSettings.xml.
 */
void DeckGUI::refreshFxUi()
{
	const FxId activeId = player->getFxChain().getActiveId(FxCategory::Beat);
	refreshFxUiFor(activeId);
}

void DeckGUI::refreshFxUiFor(FxId beatFxId)
{
	auto& chain = player->getFxChain();

	beatFxSelector.setSelectedId((int) beatFxId + 1, juce::dontSendNotification);
	bool hasBeatDiv = false;

	if (auto* fx = chain.getProcessorById(FxCategory::Beat, beatFxId)) {
		const bool isActive = (chain.getActiveId(FxCategory::Beat) == beatFxId);
		if (isActive)
			beatFxOnButton.setToggleState(fx->isEngaged(), juce::dontSendNotification);
		for (auto& p : fx->getParameters()) {
			if (p.id == "wet" || p.name == "Wet" || p.name == "Mix") {
				beatFxWetSlider.setValue(p.get(), juce::dontSendNotification);
			}
			else if (p.isBeatDivision()) {
				hasBeatDiv = true;
				int code = (int) std::round(p.get());
				if (code >= 0 && code <= 6)
					beatFxDivisionBox.setSelectedId(code + 1, juce::dontSendNotification);
			}
		}
	}

	// Only show the division box when the Beat FX tab is visible AND the effect uses beat divisions.
	beatFxDivisionBox.setVisible(cueGridMode == CueGridMode::BeatFx && hasBeatDiv);
}

//==============================================================================

/** Posts an FxSelect command addressed by FxId. */
void DeckGUI::postFxSelect(FxCategory cat, FxId fxId)
{
	AudioCommand cmd;
	cmd.tag = AudioCommand::Tag::FxSelect;
	cmd.intPayload = (int) cat * 1000 + (int) fxId;
	player->postCommand(cmd);
}

/** Posts an FxSetEngaged command. */
void DeckGUI::postFxEngaged(FxCategory cat, bool engaged)
{
	AudioCommand cmd;
	cmd.tag = AudioCommand::Tag::FxSetEngaged;
	cmd.intPayload = (int) cat * 1000 + (engaged ? 1 : 0);
	player->postCommand(cmd);
}

/** Posts a combined select+engage command addressed by FxId. */
void DeckGUI::postFxSelectAndEngage(FxCategory cat, FxId fxId, bool engaged)
{
	AudioCommand cmd;
	cmd.tag = AudioCommand::Tag::FxSelectAndEngage;
	cmd.intPayload = (int) cat * 1000 + (int) fxId;
	cmd.doublePayload = engaged ? 1.0 : 0.0;
	player->postCommand(cmd);
}

//==============================================================================

/**
 * Opens the parameter modal for the specific FxId (without changing the
 * currently active effect). Changes auto-save both decks' FX state.
 */
void DeckGUI::showFxParameterModal(FxCategory cat, FxId fxId, juce::Component* anchor)
{
	auto& chain = player->getFxChain();
	auto* fx = chain.getProcessorById(cat, fxId);
	if (fx == nullptr || ! fx->isAvailable()) return;

	auto* engine = audioEngine;
	auto saveCb = [engine]() {
		if (engine == nullptr) return;
		FxSettings::saveAll(engine->getPlayer(0).getFxChain(),
		                    engine->getPlayer(1).getFxChain());
	};

	auto modal = std::make_unique<FxParameterModal>(*fx, theme, std::move(saveCb));

	auto bounds = anchor != nullptr
		? anchor->getScreenBounds()
		: juce::Rectangle<int>(getScreenX() + getWidth() / 2 - 4, getScreenY() + 60, 8, 8);
	juce::CallOutBox::launchAsynchronously(std::move(modal), bounds, nullptr);
}

//==============================================================================

/**
 * Public wrapper for loadDeck - used by external library sidebars.
 */
void DeckGUI::loadTrack(const track& t) {
	loadDeck(t);
}

/**
 * Append a track to the deck's queue widget.
 */
void DeckGUI::enqueueTrack(const track& t) {
	if (queueWidget != nullptr)
		queueWidget->pushBack(t);
}

/**
 * Update the CUE button's visual state to reflect whether this deck is
 * currently routed to the headphone output.
 */
void DeckGUI::setHeadphoneDeviceAvailable(bool available) noexcept
{
	if (headphoneDeviceAvailable == available)
		return;

	headphoneDeviceAvailable = available;
	if (! available)
	{
		cueButton.setToggleState(false, juce::dontSendNotification);
		cueButton.setColour(juce::DrawableButton::backgroundColourId,
		                    juce::Colour(0xff6b2626).withAlpha(0.85f));
		cueButton.setTooltip("No headphone device - click to open audio settings");
	}
	else
	{
		cueButton.setTooltip("Headphone cue - monitor this deck through your cue output");
		cueButton.setColour(juce::DrawableButton::backgroundColourId,
		                    juce::Colours::transparentBlack);
	}
	cueButton.repaint();
}

void DeckGUI::setCueActive(bool active) noexcept
{
	if (! headphoneDeviceAvailable)
	{
		cueButton.setToggleState(false, juce::dontSendNotification);
		cueButton.setColour(juce::DrawableButton::backgroundColourId,
		                    juce::Colour(0xff6b2626).withAlpha(0.85f));
		cueButton.repaint();
		return;
	}

	// Drive the toggle state so DrawableButton switches to the theme-tinted
	// normalImageOn (set in the constructor via setImages).
	cueButton.setToggleState(active, juce::dontSendNotification);
	// Belt-and-suspenders: also set the background colour so any
	// circularOutline path in the LookAndFeel lights up correctly.
	cueButton.setColour(juce::DrawableButton::backgroundColourId,
	                    active ? theme.withAlpha(0.85f)
	                           : juce::Colours::transparentBlack);
	cueButton.repaint();
}

//==============================================================================

/**
 * CuePointGuard::mouseDown - Delegate left clicks on the transport CUE button
 * to handleTransportCuePress() (Plan 04, H3: single code path).
 */
void DeckGUI::CuePointGuard::mouseDown(const juce::MouseEvent& e)
{
	if (owner == nullptr || ! e.mods.isLeftButtonDown())
		return;

	owner->handleTransportCuePress();
}

/**
 * CuePointGuard::mouseUp - Handle release of the transport CUE button.
 */
void DeckGUI::CuePointGuard::mouseUp(const juce::MouseEvent& e)
{
	if (owner == nullptr || ! e.mods.isLeftButtonDown())
		return;

	owner->handleTransportCueRelease();
}

//==============================================================================

void DeckGUI::updateTransportCueDisplays()
{
	for (auto* display : displays)
		if (display != nullptr)
			display->setTransportCuePoint(transportCuePos);
}

/**
 * Handle a press on the transport CUE button (Plan 04, H3 & H37):
 * - Playing: jump to cue point (or 0.0 if unset) and stop.
 * - Stopped AT cue point (within 10 ms): preview while held.
 * - Stopped ELSEWHERE (or unset): set a new cue point here (snapped to the
 *   nearest beat when quantize is enabled) and persist it with the track.
 */
void DeckGUI::handleTransportCuePress()
{
	Control::Action a;
	a.id      = Control::ActionId::Cue;
	a.deck    = deckIndex;
	a.pressed = true;
	dispatchAction(a);
}

void DeckGUI::handleTransportCueRelease()
{
	Control::Action a;
	a.id      = Control::ActionId::Cue;
	a.deck    = deckIndex;
	a.pressed = false;
	dispatchAction(a);
}

void DeckGUI::updateCuePointBtn()
{
	const bool hasCue = transportCuePos >= 0.0;
	cuePointBtn.setToggleState(hasCue, juce::dontSendNotification);
	// Show active deck color during preview hold, otherwise white or darkened
	juce::Colour btnColor;
	if (transportCuePreviewActive)
		btnColor = theme.withAlpha(0.85f);  // Deck theme (aqua/hotpink) during hold
	else if (hasCue)
		btnColor = juce::Colours::white.darker(0.15f);  // Darkened white when cue is set
	else
		btnColor = juce::Colours::white;  // Normal white
	cuePointBtn.setColour(juce::TextButton::buttonColourId, btnColor);
	cuePointBtn.repaint();
}

//==============================================================================

/**
 * Set a filter knob's value from external code (e.g., MainComponent mirroring).
 * Suppresses onFilterValueChanged callback to prevent recursion during mirror updates.
 *
 * @param band 0 = Low, 1 = Mid, 2 = High
 * @param value the new filter value (0.01 to 2.0)
 */
void DeckGUI::setFilterValue(int band, double value)
{
	// Clamp value to valid range
	value = juce::jlimit(0.01, 2.0, value);

	// Get the appropriate slider and set its value without triggering the callback
	juce::Slider* slider = nullptr;
	if (band == 0)      slider = &lowBandFilter;
	else if (band == 1) slider = &midBandFilter;
	else if (band == 2) slider = &highBandFilter;

	if (slider == nullptr) return;

	// Update slider without sending notification so external changes never loop back.
	slider->setValue(value, juce::dontSendNotification);
	deckController.setEqValue(band, value);
}

/**
 * Get the current filter knob value.
 *
 * @param band 0 = Low, 1 = Mid, 2 = High
 * @return current filter value (0.01 to 2.0), or 1.0 if band is invalid
 */
double DeckGUI::getFilterValue(int band) const
{
	const juce::Slider* slider = nullptr;
	if (band == 0)      slider = &lowBandFilter;
	else if (band == 1) slider = &midBandFilter;
	else if (band == 2) slider = &highBandFilter;

	if (slider == nullptr) return 1.0;  // Default center value
	return slider->getValue();
}

/**
 * Update a chain button's visual state (locked = closed chain, unlocked = open chain).
 * When locked, the icon is tinted with the deck's theme color.
 * Safe to call from any thread; updates occur on the message thread.
 *
 * @param band 0 = Low, 1 = Mid, 2 = High
 * @param locked true = closed chain (locked), false = open chain (unlocked)
 */
void DeckGUI::setChainButtonState(int band, bool locked)
{
	juce::DrawableButton* btn = nullptr;
	if (band == 0)      btn = &lowChainBtn;
	else if (band == 1) btn = &midChainBtn;
	else if (band == 2) btn = &highChainBtn;

	if (btn == nullptr) return;

	btn->setToggleState(locked, juce::dontSendNotification);
	
	// When locked, swap the closed chain image with a tinted version using the deck theme color
	if (locked && chainClosedImage != nullptr)
	{
		auto tintedClosed = chainClosedImage->createCopy();
		if (tintedClosed != nullptr)
		{
			tintedClosed->replaceColour(juce::Colours::white, theme);
			// Set button's on-state images to the tinted version
			btn->setImages(chainOpenImage.get(), nullptr, nullptr, nullptr,
			              tintedClosed.get(), nullptr, nullptr, nullptr);
		}
	}
	else
	{
		// When unlocked, restore original white images
		btn->setImages(chainOpenImage.get(), nullptr, nullptr, nullptr,
		              chainClosedImage.get(), nullptr, nullptr, nullptr);
	}
	
	btn->repaint();
}

void DeckGUI::setActionDispatcher(Control::ActionDispatcher* dispatcher)
{
	actionDispatcher = dispatcher;
}

void DeckGUI::dispatchAction(const Control::Action& action)
{
	if (actionDispatcher != nullptr)
		actionDispatcher->perform(action);
	else
		deckController.perform(action);
}

void DeckGUI::setSpeedSliderSilently(double speedRatio)
{
	const double sliderVal = ratioToSpeedSliderVal(speedRatio);
	if (std::abs(speedSlider.getValue() - sliderVal) > 1e-4)
		speedSlider.setValue(sliderVal, juce::dontSendNotification);
}

// ── Plan 13 helpers ──────────────────────────────────────────────────────────

double DeckGUI::speedSliderValToRatio(double sliderVal) const noexcept
{
	const double pct = tempoFaderInverted ? -sliderVal : sliderVal;
	return juce::jlimit(0.5, 1.5, 1.0 + pct * 0.01);
}

double DeckGUI::ratioToSpeedSliderVal(double ratio) const noexcept
{
	const double pct = (ratio - 1.0) * 100.0;
	const double val = tempoFaderInverted ? -pct : pct;
	return juce::jlimit((double) -tempoRangePercent, (double) tempoRangePercent, val);
}

void DeckGUI::applyTempoRange(int percent, bool persist)
{
	tempoRangePercent = (percent <= 6) ? 6 : (percent <= 10) ? 10 : (percent <= 16) ? 16 : 50;
	if (persist)
		AppSettings::saveTempoRangePercent(deckIndex, tempoRangePercent);

	const double currentRatio = player != nullptr ? player->getSpeedRatio() : 1.0;
	speedSlider.setRange((double) -tempoRangePercent, (double) tempoRangePercent, 0.01);
	speedSlider.setValue(ratioToSpeedSliderVal(currentRatio), juce::dontSendNotification);
	tempoRangeBtn.setButtonText(juce::String::fromUTF8("\xc2\xb1") + juce::String(tempoRangePercent) + "%");
}

void DeckGUI::setTempoRangePercent(int percent)
{
	applyTempoRange(percent, true);
}

void DeckGUI::setTempoFaderInverted(bool inverted)
{
	if (tempoFaderInverted == inverted)
		return;
	tempoFaderInverted = inverted;
	const double currentRatio = player != nullptr ? player->getSpeedRatio() : 1.0;
	speedSlider.setValue(ratioToSpeedSliderVal(currentRatio), juce::dontSendNotification);
}

void DeckGUI::toggleTimeDisplayMode()
{
	showRemainingTime = ! showRemainingTime;
	AppSettings::saveDeckShowRemainingTime(deckIndex, showRemainingTime);
}

void DeckGUI::updateKeyLockButtonVisual()
{
	const bool on = player != nullptr && player->isKeyLockEnabled();
	if (keyLockBtn.getToggleState() != on)
		keyLockBtn.setToggleState(on, juce::dontSendNotification);
	keyLockBtn.setButtonText(on ? "KEY ON" : "KEY");
}

void DeckGUI::promptTargetBpm()
{
	if (player == nullptr)
		return;
	const double baseBpm = player->getBeatGrid().bpm;
	if (baseBpm <= 0.0)
		return;

	auto* window = new juce::AlertWindow("Set Target BPM",
		"Enter target BPM for Deck " + juce::String(deckIndex + 1) + ":",
		juce::MessageBoxIconType::NoIcon);
	window->addTextEditor("bpm", juce::String(player->getCurrentBpm(), 2), "BPM:");
	window->addButton("OK", 1, juce::KeyPress(juce::KeyPress::returnKey));
	window->addButton("Cancel", 0, juce::KeyPress(juce::KeyPress::escapeKey));
	window->enterModalState(true,
		juce::ModalCallbackFunction::create([this, window, baseBpm](int result) {
			if (result == 1)
			{
				const double target = window->getTextEditorContents("bpm").trim().getDoubleValue();
				if (target > 20.0 && target < 300.0)
				{
					const double ratio = target / baseBpm;
					Control::Action a;
					a.id    = Control::ActionId::Tempo;
					a.deck  = deckIndex;
					a.value = Control::tempoToNormalized(ratio);
					dispatchAction(a);
					setSpeedSliderSilently(ratio);
				}
			}
		}), true);
}

Control::DeckState DeckGUI::getDeckState() const
{
	return deckController.getState();
}

void DeckGUI::updateShortcutTooltips(const Control::KeyboardController& kb)
{
	using S = Control::ShortcutId;
	const bool d1 = (deckIndex == 0);

	playButton.setTooltip(kb.formatTooltip(d1 ? S::Deck1_PlayPause : S::Deck2_PlayPause, "Play / Pause"));
	cuePointBtn.setTooltip(kb.formatTooltip(d1 ? S::Deck1_Cue : S::Deck2_Cue, "CUE - press to set/recall cue point; hold to preview from cue"));
	fastSyncBtn.setTooltip(kb.formatTooltip(d1 ? S::Deck1_Sync : S::Deck2_Sync, "Beat sync - left-click to engage, right-click to reset speed"));
	cueButton.setTooltip(kb.formatTooltip(d1 ? S::Deck1_Headphones : S::Deck2_Headphones, "Headphone cue - monitor this deck through your cue output"));

	loopInBtn.setTooltip(kb.formatTooltip(d1 ? S::Deck1_LoopIn : S::Deck2_LoopIn, "Set loop-in point at current playhead position"));
	loopOutBtn.setTooltip(kb.formatTooltip(d1 ? S::Deck1_LoopOut : S::Deck2_LoopOut, "Set loop-out point at current playhead position"));
	reloopBtn.setTooltip(kb.formatTooltip(d1 ? S::Deck1_Reloop : S::Deck2_Reloop, "Re-enable or disable the active loop"));
	loopHalveBtn.setTooltip(kb.formatTooltip(d1 ? S::Deck1_LoopHalve : S::Deck2_LoopHalve, "Halve loop length"));
	loopDoubleBtn.setTooltip(kb.formatTooltip(d1 ? S::Deck1_LoopDouble : S::Deck2_LoopDouble, "Double loop length"));

	jumpBackward4Btn.setTooltip(kb.formatTooltip(d1 ? S::Deck1_BeatJumpBack : S::Deck2_BeatJumpBack, "Jump back 4 beats"));
	jumpForward4Btn.setTooltip(kb.formatTooltip(d1 ? S::Deck1_BeatJumpForward : S::Deck2_BeatJumpForward, "Jump forward 4 beats"));
	loadButton.setTooltip(kb.formatTooltip(S::Global_ToggleLibrary, "Open library to load a track"));

	const S hotCueIds[6] = {
		d1 ? S::Deck1_HotCue1 : S::Deck2_HotCue1,
		d1 ? S::Deck1_HotCue2 : S::Deck2_HotCue2,
		d1 ? S::Deck1_HotCue3 : S::Deck2_HotCue3,
		d1 ? S::Deck1_HotCue4 : S::Deck2_HotCue4,
		d1 ? S::Deck1_HotCue5 : S::Deck2_HotCue5,
		d1 ? S::Deck1_HotCue6 : S::Deck2_HotCue6
	};
	for (int i = 0; i < 6; ++i)
		if (cues[i] != nullptr)
			cues[i]->setTooltip(kb.formatTooltip(hotCueIds[i], "Hot Cue " + juce::String(i + 1) + " (Shift+key to clear)"));
}

void DeckGUI::disableChildControlFocus()
{
	std::function<void(juce::Component&)> walk = [&](juce::Component& c)
	{
		for (int i = 0; i < c.getNumChildComponents(); ++i)
		{
			auto* child = c.getChildComponent(i);
			if (child == nullptr) continue;
			if (dynamic_cast<juce::Button*>(child) != nullptr
			    || dynamic_cast<juce::Slider*>(child) != nullptr)
			{
				child->setWantsKeyboardFocus(false);
			}
			walk(*child);
		}
	};
	walk(*this);
}

//==============================================================================
