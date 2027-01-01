#include <JuceHeader.h>
#include "SettingsPanel.h"
#include "../../core/data/AppSettings.h"
#include "../../utilities/UIConstants.h"
#include "CustomLookAndFeel.h"

SettingsPanel::SettingsPanel(juce::AudioDeviceManager& masterManager,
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
                             float                      initialMasterGain,
                             float                      initialHeadphoneGain,
                             bool                       initialStartAtFirstHotCue,
                             bool                       initialMuteOnCuePreview,
                             bool                       initialUseOutputs34)
	: closeCallback(std::move(onClose)),
	  masterGainCallback(std::move(masterGainSetter)),
	  headphoneGainCallback(std::move(headphoneGainSetter)),
	  startAtFirstHotCueCallback(std::move(startAtFirstHotCueSetter)),
	  muteOnCuePreviewCallback(std::move(muteOnCuePreviewSetter)),
	  useOutputs34Callback(std::move(useOutputs34Setter)),
	  testToneCallback(std::move(testToneSetter)),
	  masterManager(masterManager),
	  headphoneManager(headphoneManager),
	  masterSelector   (masterManager,    0, 0, 2, 4, false, false, true, false),
	  headphoneSelector(headphoneManager, 0, 0, 2, 2, false, false, true, false),
	  midiPanel(midiMapper),
	  keyboardPanel(keyboardController)
{
	addAndMakeVisible(generalTabBtn);
	addAndMakeVisible(audioTabBtn);
	addAndMakeVisible(midiTabBtn);
	addAndMakeVisible(keyboardTabBtn);
	addAndMakeVisible(closeButton);
	addAndMakeVisible(generalPanel);
	addAndMakeVisible(audioPanel);
	addAndMakeVisible(midiPanel);
	addAndMakeVisible(keyboardPanel);

	generalPanel.addAndMakeVisible(generalHeaderLabel);
	generalPanel.addAndMakeVisible(startAtFirstHotCueToggle);
	generalPanel.addAndMakeVisible(muteOnCuePreviewToggle);
	generalPanel.addAndMakeVisible(lockPlayingDeckToggle);
	generalPanel.addAndMakeVisible(overviewClickJumpsToggle);
	generalPanel.addAndMakeVisible(tempoFaderInvertedToggle);
	generalPanel.addAndMakeVisible(interfaceScaleLabel);
	generalPanel.addAndMakeVisible(interfaceScaleSlider);

	generalHeaderLabel.setFont(juce::Font(juce::FontOptions{ 13.0f }).boldened());
	generalHeaderLabel.setColour(juce::Label::textColourId, juce::Colours::white);
	generalHeaderLabel.setJustificationType(juce::Justification::centredLeft);

	audioPanel.addAndMakeVisible(masterLabel);
	audioPanel.addAndMakeVisible(headphoneLabel);
	audioPanel.addAndMakeVisible(headphoneWarningLabel);
	audioPanel.addAndMakeVisible(useOutputs34Toggle);
	audioPanel.addAndMakeVisible(testHeadphonesBtn);
	audioPanel.addAndMakeVisible(masterSelector);
	audioPanel.addAndMakeVisible(headphoneSelector);
	audioPanel.addAndMakeVisible(masterVolLabel);
	audioPanel.addAndMakeVisible(masterVolDisplayLabel);
	audioPanel.addAndMakeVisible(masterVolSlider);
	audioPanel.addAndMakeVisible(headphoneVolLabel);
	audioPanel.addAndMakeVisible(headphoneVolDisplayLabel);
	audioPanel.addAndMakeVisible(headphoneVolSlider);

	masterLabel.setText("Master Output", juce::dontSendNotification);
	masterLabel.setFont(juce::Font(juce::FontOptions{ 13.0f }).boldened());
	masterLabel.setColour(juce::Label::textColourId, juce::Colours::white);

	headphoneLabel.setText("Headphone / CUE Output  (outputs 3/4 recommended if available)", juce::dontSendNotification);
	headphoneLabel.setFont(juce::Font(juce::FontOptions{ 13.0f }).boldened());
	headphoneLabel.setColour(juce::Label::textColourId, UI::deck2Accent);

	headphoneWarningLabel.setFont(juce::Font(juce::FontOptions{ 11.0f }).boldened());
	headphoneWarningLabel.setColour(juce::Label::textColourId, UI::accentWarning);
	headphoneWarningLabel.setJustificationType(juce::Justification::centredLeft);
	headphoneWarningLabel.setVisible(false);

	useOutputs34Toggle.setToggleState(initialUseOutputs34, juce::dontSendNotification);
	useOutputs34Toggle.setColour(juce::ToggleButton::textColourId, juce::Colours::white);
	useOutputs34Toggle.onClick = [this]
	{
		const bool on = useOutputs34Toggle.getToggleState();
		AppSettings::saveUseOutputs34ForHeadphones(on);
		if (useOutputs34Callback)
			useOutputs34Callback(on);
	};

	testHeadphonesBtn.setClickingTogglesState(true);
	testHeadphonesBtn.setColour(juce::TextButton::buttonColourId, UI::bgCard);
	testHeadphonesBtn.setColour(juce::TextButton::buttonOnColourId, UI::deck2Accent.withAlpha(0.85f));
	testHeadphonesBtn.setColour(juce::TextButton::textColourOffId, juce::Colours::white);
	testHeadphonesBtn.setColour(juce::TextButton::textColourOnId, juce::Colours::black);
	testHeadphonesBtn.onClick = [this]
	{
		if (testToneCallback)
			testToneCallback(testHeadphonesBtn.getToggleState());
	};

	masterVolLabel.setFont(juce::Font(juce::FontOptions{ 11.0f }));
	masterVolLabel.setColour(juce::Label::textColourId, juce::Colours::white);

	masterVolDisplayLabel.setFont(juce::Font(juce::FontOptions{ 10.0f }));
	masterVolDisplayLabel.setColour(juce::Label::textColourId, juce::Colours::white);
	masterVolDisplayLabel.setJustificationType(juce::Justification::centredRight);
	masterVolDisplayLabel.setText(juce::String::formatted("%.2f", initialMasterGain), juce::dontSendNotification);

	masterVolSlider.setRange(0.0, 1.0, 0.0);  // continuous - no step snapping
	masterVolSlider.setValue(initialMasterGain, juce::dontSendNotification);
	masterVolSlider.setColour(juce::Slider::trackColourId, juce::Colours::grey);
	masterVolSlider.setColour(juce::Slider::thumbColourId, juce::Colours::aqua);
	masterVolSlider.onValueChange = [this]
	{
		const float value = static_cast<float>(masterVolSlider.getValue());
		if (masterGainCallback)
			masterGainCallback(value);
		masterVolDisplayLabel.setText(juce::String::formatted("%.2f", value), juce::dontSendNotification);
		AppSettings::saveMasterGain(value);
	};
	masterVolSlider.onDragEnd = [this]
	{
		AppSettings::saveMasterGain(static_cast<float>(masterVolSlider.getValue()));
	};

	headphoneVolLabel.setFont(juce::Font(juce::FontOptions{ 11.0f }));
	headphoneVolLabel.setColour(juce::Label::textColourId, UI::deck2Accent);

	headphoneVolDisplayLabel.setFont(juce::Font(juce::FontOptions{ 10.0f }));
	headphoneVolDisplayLabel.setColour(juce::Label::textColourId, UI::deck2Accent);
	headphoneVolDisplayLabel.setJustificationType(juce::Justification::centredRight);
	headphoneVolDisplayLabel.setText(juce::String::formatted("%.2f", initialHeadphoneGain), juce::dontSendNotification);

	headphoneVolSlider.setRange(0.0, 1.0, 0.0);  // continuous - no step snapping
	headphoneVolSlider.setValue(initialHeadphoneGain, juce::dontSendNotification);
	headphoneVolSlider.setColour(juce::Slider::trackColourId, juce::Colours::grey);
	headphoneVolSlider.setColour(juce::Slider::thumbColourId, UI::deck2Accent);
	headphoneVolSlider.onValueChange = [this]
	{
		const float value = static_cast<float>(headphoneVolSlider.getValue());
		if (headphoneGainCallback)
			headphoneGainCallback(value);
		headphoneVolDisplayLabel.setText(juce::String::formatted("%.2f", value), juce::dontSendNotification);
		AppSettings::saveHeadphoneGain(value);
	};
	headphoneVolSlider.onDragEnd = [this]
	{
		AppSettings::saveHeadphoneGain(static_cast<float>(headphoneVolSlider.getValue()));
	};

	startAtFirstHotCueToggle.setToggleState(initialStartAtFirstHotCue, juce::dontSendNotification);
	startAtFirstHotCueToggle.setColour(juce::ToggleButton::textColourId, juce::Colours::white);
	startAtFirstHotCueToggle.onClick = [this]
	{
		AppSettings::saveStartAtFirstHotCue(startAtFirstHotCueToggle.getToggleState());
		if (startAtFirstHotCueCallback)
			startAtFirstHotCueCallback(startAtFirstHotCueToggle.getToggleState());
	};

	muteOnCuePreviewToggle.setToggleState(initialMuteOnCuePreview, juce::dontSendNotification);
	muteOnCuePreviewToggle.setColour(juce::ToggleButton::textColourId, juce::Colours::white);
	muteOnCuePreviewToggle.onClick = [this]
	{
		const bool on = muteOnCuePreviewToggle.getToggleState();
		AppSettings::saveMuteMasterOnCuePreview(on);
		if (muteOnCuePreviewCallback)
			muteOnCuePreviewCallback(on);
	};

	lockPlayingDeckToggle.setToggleState(AppSettings::loadLockPlayingDeck(), juce::dontSendNotification);
	lockPlayingDeckToggle.setColour(juce::ToggleButton::textColourId, juce::Colours::white);
	lockPlayingDeckToggle.onClick = [this]
	{
		const bool on = lockPlayingDeckToggle.getToggleState();
		AppSettings::saveLockPlayingDeck(on);
		if (onLockPlayingDeckChanged)
			onLockPlayingDeckChanged(on);
	};

	overviewClickJumpsToggle.setToggleState(AppSettings::loadOverviewClickJumpsWhilePlaying(), juce::dontSendNotification);
	overviewClickJumpsToggle.setColour(juce::ToggleButton::textColourId, juce::Colours::white);
	overviewClickJumpsToggle.onClick = [this]
	{
		const bool on = overviewClickJumpsToggle.getToggleState();
		AppSettings::saveOverviewClickJumpsWhilePlaying(on);
		if (onOverviewClickJumpsChanged)
			onOverviewClickJumpsChanged(on);
	};

	tempoFaderInvertedToggle.setToggleState(AppSettings::loadTempoFaderInverted(), juce::dontSendNotification);
	tempoFaderInvertedToggle.setColour(juce::ToggleButton::textColourId, juce::Colours::white);
	tempoFaderInvertedToggle.onClick = [this]
	{
		const bool on = tempoFaderInvertedToggle.getToggleState();
		AppSettings::saveTempoFaderInverted(on);
		if (onTempoFaderInvertedChanged)
			onTempoFaderInvertedChanged(on);
	};

	interfaceScaleLabel.setColour(juce::Label::textColourId, juce::Colours::white);
	interfaceScaleSlider.setSliderStyle(juce::Slider::LinearHorizontal);
	interfaceScaleSlider.setTextBoxStyle(juce::Slider::TextBoxRight, false, 56, 22);
	interfaceScaleSlider.setRange(80.0, 150.0, 5.0);
	interfaceScaleSlider.setTextValueSuffix(" %");
	const int savedScale = AppSettings::loadInterfaceScalePercent();
	interfaceScaleSlider.setValue((double) savedScale, juce::dontSendNotification);
	juce::Desktop::getInstance().setGlobalScaleFactor((float) savedScale / 100.0f);
	interfaceScaleSlider.onValueChange = [this]
	{
		const int pct = juce::jlimit(80, 150, (int) std::round(interfaceScaleSlider.getValue()));
		AppSettings::saveInterfaceScalePercent(pct);
		juce::Desktop::getInstance().setGlobalScaleFactor((float) pct / 100.0f);
	};

	closeButton.setColour(juce::TextButton::buttonColourId,
	                      juce::Colour::fromRGBA(80, 80, 80, 200));
	closeButton.setColour(juce::TextButton::textColourOffId, juce::Colours::white);
	closeButton.onClick = [this]
	{
		AppSettings::saveMasterGain(static_cast<float>(masterVolSlider.getValue()));
		AppSettings::saveHeadphoneGain(static_cast<float>(headphoneVolSlider.getValue()));

		if (auto xml = this->masterManager.createStateXml())
			AppSettings::saveMasterDeviceState(xml.get());
		if (auto xml = this->headphoneManager.createStateXml())
			AppSettings::saveHeadphoneDeviceState(xml.get());

		if (closeCallback)
		{
			if (testToneCallback)
				testToneCallback(false);
			testHeadphonesBtn.setToggleState(false, juce::dontSendNotification);
			closeCallback();
		}
	};

	generalTabBtn.onClick = [this] { showTab(0); };
	audioTabBtn.onClick = [this] { showTab(1); };
	midiTabBtn.onClick = [this] { showTab(2); };
	keyboardTabBtn.onClick = [this] { showTab(3); };

	// Persist audio devices immediately whenever they change (Plan 10, M12).
	this->masterManager.addChangeListener(this);
	this->headphoneManager.addChangeListener(this);

	showTab(1);
}

SettingsPanel::~SettingsPanel()
{
	masterManager.removeChangeListener(this);
	headphoneManager.removeChangeListener(this);
	if (testToneCallback)
		testToneCallback(false);
}

void SettingsPanel::changeListenerCallback(juce::ChangeBroadcaster* source)
{
	if (source == &masterManager)
	{
		if (auto xml = masterManager.createStateXml())
			AppSettings::saveMasterDeviceState(xml.get());
	}
	else if (source == &headphoneManager)
	{
		if (auto xml = headphoneManager.createStateXml())
			AppSettings::saveHeadphoneDeviceState(xml.get());
	}
}

void SettingsPanel::setHeadphoneWarning(const juce::String& warningText)
{
	headphoneWarningLabel.setText(warningText, juce::dontSendNotification);
	headphoneWarningLabel.setVisible(warningText.isNotEmpty());
	resized();
}

void SettingsPanel::setHeadphoneGainDisplay(float gain)
{
	headphoneVolSlider.setValue(gain, juce::dontSendNotification);
	headphoneVolDisplayLabel.setText(juce::String::formatted("%.2f", gain), juce::dontSendNotification);
}

void SettingsPanel::paint(juce::Graphics& g)
{
	CustomLookAndFeel::paintPanelBackground(g, getLocalBounds().toFloat(), true, UI::kPanelRadius);
	g.setColour(UI::borderSubtle);
	g.drawRoundedRectangle(getLocalBounds().toFloat().reduced(0.5f), UI::kPanelRadius, 1.0f);
}

void SettingsPanel::showTab(int tabIndex)
{
	currentTab = tabIndex;
	generalPanel.setVisible(tabIndex == 0);
	audioPanel.setVisible(tabIndex == 1);
	midiPanel.setVisible(tabIndex == 2);
	keyboardPanel.setVisible(tabIndex == 3);

	if (tabIndex == 0)
		generalPanel.toFront(false);
	else if (tabIndex == 1)
		audioPanel.toFront(false);
	else if (tabIndex == 2)
		midiPanel.toFront(false);
	else if (tabIndex == 3)
		keyboardPanel.toFront(false);

	resized();

	generalTabBtn.setColour(juce::TextButton::buttonColourId,
		(tabIndex == 0) ? UI::deck1Accent.withAlpha(0.8f) : UI::bgCard);
	audioTabBtn.setColour(juce::TextButton::buttonColourId,
		(tabIndex == 1) ? UI::deck1Accent.withAlpha(0.8f) : UI::bgCard);
	midiTabBtn.setColour(juce::TextButton::buttonColourId,
		(tabIndex == 2) ? UI::deck1Accent.withAlpha(0.8f) : UI::bgCard);
	keyboardTabBtn.setColour(juce::TextButton::buttonColourId,
		(tabIndex == 3) ? UI::deck1Accent.withAlpha(0.8f) : UI::bgCard);
}

void SettingsPanel::resized()
{
	auto area = getLocalBounds().reduced(8);

	// Tab bar and close button
	auto tabsArea = area.removeFromTop(32);
	const int tabGap = 6;
	const int closeButtonW = 32;
	auto closeArea = tabsArea.removeFromRight(closeButtonW);
	auto spacer = tabsArea.removeFromRight(tabGap);
	closeButton.setBounds(closeArea);

	const int tabW = (tabsArea.getWidth() - 3 * tabGap) / 4;
	generalTabBtn.setBounds(tabsArea.removeFromLeft(tabW));
	tabsArea.removeFromLeft(tabGap);
	audioTabBtn.setBounds(tabsArea.removeFromLeft(tabW));
	tabsArea.removeFromLeft(tabGap);
	midiTabBtn.setBounds(tabsArea.removeFromLeft(tabW));
	tabsArea.removeFromLeft(tabGap);
	keyboardTabBtn.setBounds(tabsArea);

	generalPanel.setBounds(area);
	audioPanel.setBounds(area);
	midiPanel.setBounds(area);
	keyboardPanel.setBounds(area);

	if (generalPanel.isVisible()) {
		auto generalArea = generalPanel.getLocalBounds().reduced(16);
		generalHeaderLabel.setBounds(16, 16, generalArea.getWidth() - 32, 24);
		startAtFirstHotCueToggle.setBounds(16, 50, generalArea.getWidth() - 32, 28);
		muteOnCuePreviewToggle.setBounds(16, 84, generalArea.getWidth() - 32, 28);
		lockPlayingDeckToggle.setBounds(16, 118, generalArea.getWidth() - 32, 28);
		overviewClickJumpsToggle.setBounds(16, 152, generalArea.getWidth() - 32, 28);
		tempoFaderInvertedToggle.setBounds(16, 186, generalArea.getWidth() - 32, 28);
		interfaceScaleLabel.setBounds(16, 224, 150, 28);
		interfaceScaleSlider.setBounds(170, 224, juce::jmax(120, generalArea.getWidth() - 186), 28);
		generalHeaderLabel.setVisible(true);
		startAtFirstHotCueToggle.setVisible(true);
		muteOnCuePreviewToggle.setVisible(true);
		lockPlayingDeckToggle.setVisible(true);
		overviewClickJumpsToggle.setVisible(true);
		tempoFaderInvertedToggle.setVisible(true);
		interfaceScaleLabel.setVisible(true);
		interfaceScaleSlider.setVisible(true);
	}

	if (audioPanel.isVisible()) {
		auto audioArea = audioPanel.getLocalBounds().reduced(8);
		const int labelH = 22;
		const int sliderH = 80;

		if (headphoneWarningLabel.isVisible())
			headphoneWarningLabel.setBounds(audioArea.removeFromBottom(24));

		auto leftCol = audioArea.removeFromLeft(audioArea.getWidth() / 2);
		auto rightCol = audioArea.withTrimmedLeft(8);

		masterLabel.setBounds(leftCol.removeFromTop(labelH));
		auto masterSelectorArea = leftCol;
		masterSelectorArea.removeFromBottom(sliderH);
		masterSelector.setBounds(masterSelectorArea);

		auto masterVolArea = leftCol.removeFromBottom(sliderH).reduced(0, 4);
		auto masterLabelRow = masterVolArea.removeFromTop(16);
		masterVolLabel.setBounds(masterLabelRow.removeFromLeft(masterLabelRow.getWidth() - 40));
		masterVolDisplayLabel.setBounds(masterLabelRow);
		masterVolSlider.setBounds(masterVolArea);

		headphoneLabel.setBounds(rightCol.removeFromTop(labelH));
		auto optionsRow = rightCol.removeFromTop(26);
		testHeadphonesBtn.setBounds(optionsRow.removeFromRight(130));
		optionsRow.removeFromRight(6);
		useOutputs34Toggle.setBounds(optionsRow);

		auto headphoneSelectorArea = rightCol;
		headphoneSelectorArea.removeFromBottom(sliderH);
		headphoneSelector.setBounds(headphoneSelectorArea);

		auto headphoneVolArea = rightCol.removeFromBottom(sliderH).reduced(0, 4);
		auto headphoneLabelRow = headphoneVolArea.removeFromTop(16);
		headphoneVolLabel.setBounds(headphoneLabelRow.removeFromLeft(headphoneLabelRow.getWidth() - 40));
		headphoneVolDisplayLabel.setBounds(headphoneLabelRow);
		headphoneVolSlider.setBounds(headphoneVolArea);
	}

	if (midiPanel.isVisible()) {
		midiPanel.setBounds(area);
	}

	if (keyboardPanel.isVisible()) {
		keyboardPanel.setBounds(area);
	}
}
