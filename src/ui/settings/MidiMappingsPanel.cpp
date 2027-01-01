#include "MidiMappingsPanel.h"

MidiMappingsPanel::MidiMappingsPanel(Midi::MidiMapper& mapper_) :
    mapper(mapper_)
{
    addAndMakeVisible(inputModeBtn);
    addAndMakeVisible(outputModeBtn);
    addAndMakeVisible(deviceSelector);
    addAndMakeVisible(refreshBtn);
    addAndMakeVisible(importBtn);
    addAndMakeVisible(exportBtn);
    addAndMakeVisible(toolbarDivider);
    addAndMakeVisible(toolbarDivider2);
    addAndMakeVisible(addRowBtn);
    addAndMakeVisible(clearRowBtn);
    addAndMakeVisible(learnBtn);
    addAndMakeVisible(arduinoPresetBtn);
    addAndMakeVisible(mappingTable);
    addAndMakeVisible(outputMappingTable);
    addAndMakeVisible(statusLabel);

    mappingTable.setModel(&tableModel);
    outputMappingTable.setModel(&outputTableModel);
    inputModeBtn.setClickingTogglesState(true);
    outputModeBtn.setClickingTogglesState(true);
    inputModeBtn.setToggleState(true, juce::dontSendNotification);
    outputModeBtn.setToggleState(false, juce::dontSendNotification);
    inputModeBtn.setColour(juce::TextButton::buttonOnColourId, UI::accentPositive);
    outputModeBtn.setColour(juce::TextButton::buttonOnColourId, UI::accentPositive);

    mappingTable.getHeader().addColumn("Ch", 1, 40, 40, 40, juce::TableHeaderComponent::defaultFlags);
    mappingTable.getHeader().addColumn("Type", 2, 60, 60, 80, juce::TableHeaderComponent::defaultFlags);
    mappingTable.getHeader().addColumn("Number", 3, 60, 60, 80, juce::TableHeaderComponent::defaultFlags);
    mappingTable.getHeader().addColumn("Deck", 4, 120, 80, 200, juce::TableHeaderComponent::defaultFlags);
    mappingTable.getHeader().addColumn("Action", 5, 120, 80, 250, juce::TableHeaderComponent::defaultFlags);
    mappingTable.getHeader().addColumn("Status", 6, 120, 80, 180, juce::TableHeaderComponent::defaultFlags);

    outputMappingTable.getHeader().addColumn("State", 1, 160, 80, 240, juce::TableHeaderComponent::defaultFlags);
    outputMappingTable.getHeader().addColumn("Ch", 2, 40, 40, 40, juce::TableHeaderComponent::defaultFlags);
    outputMappingTable.getHeader().addColumn("Type", 3, 60, 60, 80, juce::TableHeaderComponent::defaultFlags);
    outputMappingTable.getHeader().addColumn("Number", 4, 60, 60, 80, juce::TableHeaderComponent::defaultFlags);
    outputMappingTable.getHeader().addColumn("On", 5, 50, 50, 70, juce::TableHeaderComponent::defaultFlags);
    outputMappingTable.getHeader().addColumn("Off", 6, 50, 50, 70, juce::TableHeaderComponent::defaultFlags);

    inputModeBtn.addListener(this);
    outputModeBtn.addListener(this);
    deviceSelector.addListener(this);
    refreshBtn.addListener(this);
    importBtn.addListener(this);
    exportBtn.addListener(this);
    addRowBtn.addListener(this);
    clearRowBtn.addListener(this);
    learnBtn.addListener(this);
    arduinoPresetBtn.addListener(this);
    arduinoPresetBtn.setTooltip("Load preset matching Arduino_DJ_Script/sketch_dj_midi.ino");

    toolbarDivider.setInterceptsMouseClicks(false, false);
    toolbarDivider2.setInterceptsMouseClicks(false, false);

    statusLabel.setJustificationType(juce::Justification::centredLeft);
    statusLabel.setColour(juce::Label::textColourId, juce::Colours::white);
    statusLabel.setColour(juce::Label::backgroundColourId, UI::bgCard);
    statusLabel.setColour(juce::Label::outlineColourId, UI::borderSubtle);
    statusLabel.setBorderSize(juce::BorderSize<int>(1));
    statusLabel.setOpaque(true);

    loadSavedMappings();
    loadSavedOutputMappings();
    setOutputMode(false);
    refreshDeviceList();
    updateStatusLabel();

    juce::Component::SafePointer<MidiMappingsPanel> safeThis(this);
    deviceListConnection = juce::MidiDeviceListConnection::make([safeThis]() {
        juce::MessageManager::callAsync([safeThis]() {
            if (auto* self = safeThis.getComponent())
                self->onDeviceListChanged();
        });
    });

    juce::MessageManager::callAsync([safeThis]() {
        if (auto* self = safeThis.getComponent())
        {
            self->restoreSavedInputDevice();
            self->restoreSavedOutputDevice();
            self->offerLegacyHotCueConversion();
        }
    });
}

MidiMappingsPanel::~MidiMappingsPanel()
{
    deviceListConnection = {};
}

void MidiMappingsPanel::paint(juce::Graphics& g)
{
    CustomLookAndFeel::paintPanelBackground(g, getLocalBounds().toFloat(), true, UI::kPanelRadius);
}

void MidiMappingsPanel::resized()
{
    auto area = getLocalBounds().reduced(8);
    auto top = area.removeFromTop(40);

    inputModeBtn.setBounds(top.removeFromLeft(80).reduced(2));
    outputModeBtn.setBounds(top.removeFromLeft(90).reduced(2));
    top.removeFromLeft(8);

    const int deviceWidth = juce::jmin(360, juce::jmax(260, top.getWidth() / 3));
    deviceSelector.setBounds(top.removeFromLeft(deviceWidth).reduced(0, 2));
    refreshBtn.setBounds(top.removeFromLeft(110).reduced(2));

    top.removeFromLeft(4);
    toolbarDivider.setBounds(top.removeFromLeft(2).withTrimmedTop(6).withHeight(top.getHeight() - 12));
    top.removeFromLeft(4);
    importBtn.setBounds(top.removeFromLeft(90).reduced(2));
    exportBtn.setBounds(top.removeFromLeft(90).reduced(2));

    top.removeFromLeft(4);
    toolbarDivider2.setBounds(top.removeFromLeft(2).withTrimmedTop(6).withHeight(top.getHeight() - 12));
    top.removeFromLeft(4);
    addRowBtn.setBounds(top.removeFromLeft(70).reduced(2));
    clearRowBtn.setBounds(top.removeFromLeft(80).reduced(2));
    learnBtn.setBounds(top.removeFromLeft(95).reduced(2));
    arduinoPresetBtn.setBounds(top.removeFromLeft(72).reduced(2));
    statusLabel.setBounds(top.reduced(2));

    mappingTable.setBounds(area.reduced(0, 8));
    outputMappingTable.setBounds(area.reduced(0, 8));
}

void MidiMappingsPanel::buttonClicked(juce::Button* button)
{
    if (button == &inputModeBtn) {
        setOutputMode(false);
    } else if (button == &outputModeBtn) {
        setOutputMode(true);
    } else if (button == &refreshBtn) {
        if (outputModeActive)
            refreshOutputDeviceList();
        else
            refreshDeviceList();
    } else if (button == &importBtn) {
        fileChooserRef = std::make_shared<juce::FileChooser>(outputModeActive ? "Import MIDI output mappings" : "Import MIDI mappings", juce::File(), "*.xml");
        fileChooserRef->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
            [this](const juce::FileChooser& chooser) {
                auto file = chooser.getResult();
                if (!file.existsAsFile())
                    return;

                if (outputModeActive) {
                    juce::String outputDeviceId;
                    auto loaded = MidiMappings::loadOutputMappingsFromFile(file, outputDeviceId);
                    if (!loaded.empty()) {
                        outputMappings = std::move(loaded);
                        refreshOutputMappingsTable();
                        saveOutputMappings();
                    }
                } else {
                    juce::String deviceId;
                    auto loaded = MidiMappings::loadMappingsFromFile(file, deviceId);
                    if (!loaded.empty()) {
                        mappings = std::move(loaded);
                        mapper.setMappings(mappings);
                        refreshMappingsTable();
                        saveMappings();
                    }
                }
            });
    } else if (button == &exportBtn) {
        fileChooserRef = std::make_shared<juce::FileChooser>(outputModeActive ? "Export MIDI output mappings" : "Export MIDI mappings", juce::File(), "*.xml");
        fileChooserRef->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles,
            [this](const juce::FileChooser& chooser) {
                auto file = chooser.getResult();
                if (!file.exists())
                    file = file.withFileExtension(".xml");

                if (outputModeActive)
                    MidiMappings::saveOutputMappings(outputMappings, getSelectedMidiOutputDeviceId(), file);
                else
                    MidiMappings::exportMappings(mappings, getSelectedMidiDeviceId(), file);
            });
    } else if (button == &addRowBtn) {
        if (outputModeActive) {
            outputMappings.push_back({Midi::MidiActionTarget::None, 1, 0, 0, 127, 0});
            refreshOutputMappingsTable();
            saveOutputMappings();
        } else {
            mappings.push_back({0, 0, 0, Midi::MidiActionTarget::None});
            refreshMappingsTable();
            saveMappings();
        }
    } else if (button == &clearRowBtn) {
        if (outputModeActive) {
            int row = outputMappingTable.getSelectedRow();
            if (row >= 0 && row < (int)outputMappings.size()) {
                outputMappings.erase(outputMappings.begin() + row);
                refreshOutputMappingsTable();
                saveOutputMappings();
            }
        } else {
            int row = mappingTable.getSelectedRow();
            if (row >= 0 && row < (int)mappings.size()) {
                mappings.erase(mappings.begin() + row);
                refreshMappingsTable();
                saveMappings();
            }
        }
    } else if (button == &learnBtn) {
        if (!outputModeActive)
            setLearnMode(!learnModeActive);
    } else if (button == &arduinoPresetBtn) {
        if (!outputModeActive) {
            mappings = MidiMappings::getArduinoPresetMappings();
            mapper.setMappings(mappings);
            refreshMappingsTable();
            saveMappings();
            overrideStatusMessage = "Loaded Arduino preset (14 mappings)";
            updateStatusLabel();
        }
    }
}

void MidiMappingsPanel::comboBoxChanged(juce::ComboBox* comboBoxThatHasChanged)
{
    if (comboBoxThatHasChanged == &deviceSelector) {
        const int idx = deviceSelector.getSelectedId() - 1;
        if (outputModeActive) {
            if (idx >= 0 && idx < (int)outputDeviceIds.size()) {
                bool opened = mapper.openOutputDevice(outputDeviceIds[idx]);
                if (opened) {
                    AppSettings::saveMidiOutputDeviceId(outputDeviceIds[idx]);
                    AppSettings::saveMidiOutputDeviceName(deviceSelector.getItemText(idx));
                    saveOutputMappings();
                    overrideStatusMessage.clear();
                } else {
                    overrideStatusMessage = "Failed to open output device — please select another";
                }
                updateStatusLabel();
            }
        } else {
            if (idx >= 0 && idx < (int)deviceIds.size()) {
                bool opened = mapper.openDevice(deviceIds[idx]);
                if (opened) {
                    AppSettings::saveMidiDeviceId(deviceIds[idx]);
                    AppSettings::saveMidiDeviceName(deviceSelector.getItemText(idx));
                    saveMappings();
                    overrideStatusMessage.clear();
                } else {
                    overrideStatusMessage = "Failed to open device — please select another";
                }
                updateStatusLabel();
            }
        }
    }
}

void MidiMappingsPanel::refreshDeviceList()
{
    deviceSelector.clear(juce::dontSendNotification);
    deviceIds.clear();

    auto devices = juce::MidiInput::getAvailableDevices();
    for (auto& d : devices) {
        deviceIds.push_back(d.identifier);
        deviceSelector.addItem(d.name, deviceIds.size());
    }

    auto activeId = mapper.getActiveDeviceIdentifier();
    int selected = 0;
    for (int i = 0; i < (int)deviceIds.size(); ++i) {
        if (deviceIds[i] == activeId) {
            selected = i + 1;
            break;
        }
    }

    deviceSelector.setSelectedId(selected, juce::dontSendNotification);
    updateStatusLabel();
}

void MidiMappingsPanel::refreshOutputDeviceList()
{
    deviceSelector.clear(juce::dontSendNotification);
    outputDeviceIds.clear();

    auto devices = juce::MidiOutput::getAvailableDevices();
    for (auto& d : devices) {
        outputDeviceIds.push_back(d.identifier);
        deviceSelector.addItem(d.name, outputDeviceIds.size());
    }

    auto activeId = mapper.getActiveOutputDeviceIdentifier();
    int selected = 0;
    for (int i = 0; i < (int)outputDeviceIds.size(); ++i) {
        if (outputDeviceIds[i] == activeId) {
            selected = i + 1;
            break;
        }
    }

    deviceSelector.setSelectedId(selected, juce::dontSendNotification);
    updateStatusLabel();
}

void MidiMappingsPanel::refreshMappingsTable()
{
    mappingTable.updateContent();
    mappingTable.repaint();
}

void MidiMappingsPanel::saveMappings()
{
    mapper.setMappings(mappings);
    MidiMappings::saveMappings(mappings, mapper.getActiveDeviceIdentifier());
}

void MidiMappingsPanel::saveOutputMappings()
{
    mapper.setOutputMappings(outputMappings);
    MidiMappings::saveOutputMappings(outputMappings, mapper.getActiveOutputDeviceIdentifier());
}

void MidiMappingsPanel::loadSavedMappings()
{
    refreshDeviceList();

    juce::String fileDeviceId;
    int skipped = 0;
    mappings = MidiMappings::loadMappings(fileDeviceId, &skipped);
    mapper.setMappings(mappings);
    if (skipped > 0)
        overrideStatusMessage = "Skipped " + juce::String(skipped) + " invalid mapping row(s)";
    refreshMappingsTable();
    updateStatusLabel();
}

void MidiMappingsPanel::loadSavedOutputMappings()
{
    refreshOutputDeviceList();

    juce::String fileDeviceId;
    int skipped = 0;
    outputMappings = MidiMappings::loadOutputMappings(fileDeviceId, &skipped);
    mapper.setOutputMappings(outputMappings);
    if (skipped > 0)
        overrideStatusMessage = "Skipped " + juce::String(skipped) + " invalid output row(s)";
    refreshOutputMappingsTable();
    updateStatusLabel();
}

void MidiMappingsPanel::restoreSavedInputDevice()
{
    refreshDeviceList();

    const juce::String savedId   = AppSettings::loadMidiDeviceId();
    const juce::String savedName = AppSettings::loadMidiDeviceName();
    if (savedId.isEmpty() && savedName.isEmpty())
    {
        updateStatusLabel();
        return;
    }

    const auto devices = juce::MidiInput::getAvailableDevices();
    juce::String matchId;
    for (const auto& d : devices)
        if (savedId.isNotEmpty() && d.identifier == savedId) { matchId = d.identifier; break; }
    if (matchId.isEmpty() && savedName.isNotEmpty())
        for (const auto& d : devices)
            if (d.name == savedName) { matchId = d.identifier; break; }

    if (matchId.isNotEmpty() && mapper.openDevice(matchId)) {
        refreshDeviceList();
        overrideStatusMessage.clear();
    } else {
        // H29: Never erase the saved device ID when missing!
        overrideStatusMessage = "Waiting for " + (savedName.isNotEmpty() ? savedName : savedId);
    }
    updateStatusLabel();
}

void MidiMappingsPanel::restoreSavedOutputDevice()
{
    refreshOutputDeviceList();

    const juce::String savedId   = AppSettings::loadMidiOutputDeviceId();
    const juce::String savedName = AppSettings::loadMidiOutputDeviceName();
    if (savedId.isEmpty() && savedName.isEmpty())
    {
        updateStatusLabel();
        return;
    }

    const auto devices = juce::MidiOutput::getAvailableDevices();
    juce::String matchId;
    for (const auto& d : devices)
        if (savedId.isNotEmpty() && d.identifier == savedId) { matchId = d.identifier; break; }
    if (matchId.isEmpty() && savedName.isNotEmpty())
        for (const auto& d : devices)
            if (d.name == savedName) { matchId = d.identifier; break; }

    if (matchId.isNotEmpty() && mapper.openOutputDevice(matchId)) {
        refreshOutputDeviceList();
        overrideStatusMessage.clear();
    }
    updateStatusLabel();
}

void MidiMappingsPanel::offerLegacyHotCueConversion()
{
    if (legacyHotCuePromptShown || ! MidiMappings::hasLegacyHotCueSetMappings(mappings))
        return;
    legacyHotCuePromptShown = true;

    juce::AlertWindow::showOkCancelBox(
        juce::MessageBoxIconType::QuestionIcon,
        "Convert Hot Cue Mappings",
        "Your MIDI mapping uses legacy HotCue Set actions. Convert them to unified HotCue pads (empty sets, filled jumps, Shift+pad clears)?",
        "Convert",
        "Keep Existing",
        this,
        juce::ModalCallbackFunction::create([this](int result) {
            if (result == 1)
            {
                const int n = MidiMappings::convertLegacyHotCueSetToUnified(mappings);
                if (n > 0)
                {
                    refreshMappingsTable();
                    saveMappings();
                    overrideStatusMessage = "Converted " + juce::String(n) + " HotCue mapping(s)";
                    updateStatusLabel();
                }
            }
        }));
}

void MidiMappingsPanel::updateStatusLabel()
{
	if (learnModeActive) {
		statusLabel.setText("Listening... (move knob or press button)", juce::dontSendNotification);
		return;
	}
	if (overrideStatusMessage.isNotEmpty()) {
		statusLabel.setText(overrideStatusMessage, juce::dontSendNotification);
		return;
	}
	if (outputModeActive) {
		const auto savedName = AppSettings::loadMidiOutputDeviceName();
		const auto active = mapper.getActiveOutputDeviceIdentifier();
		if (active.isNotEmpty())
			statusLabel.setText("Connected", juce::dontSendNotification);
		else if (savedName.isNotEmpty())
			statusLabel.setText("Waiting for " + savedName, juce::dontSendNotification);
		else
			statusLabel.setText("None", juce::dontSendNotification);
		return;
	}
	const auto savedName = AppSettings::loadMidiDeviceName();
	const auto active = mapper.getActiveDeviceIdentifier();
	if (active.isNotEmpty())
		statusLabel.setText("Connected", juce::dontSendNotification);
	else if (savedName.isNotEmpty())
		statusLabel.setText("Waiting for " + savedName, juce::dontSendNotification);
	else
		statusLabel.setText("None", juce::dontSendNotification);
}

void MidiMappingsPanel::onDeviceListChanged()
{
	if (learnModeActive)
		return;

	restoreSavedInputDevice();
	restoreSavedOutputDevice();
	if (outputModeActive)
		refreshOutputDeviceList();
	else
		refreshDeviceList();
}

void MidiMappingsPanel::setLearnMode(bool enable)
{
    learnModeActive = enable;
    learnTargetRow = mappingTable.getSelectedRow();
    if (enable) {
        mapper.setLearnCallback([this](int channel, int messageType, int number, int value) {
            handleLearnMessage(channel, messageType, number, value);
        });
    } else {
        mapper.clearLearnCallback();
    }
    updateStatusLabel();
}

void MidiMappingsPanel::handleLearnMessage(int channel, int messageType, int number, int value)
{
    juce::ignoreUnused(value);
    if (learnTargetRow < 0 || learnTargetRow >= (int)mappings.size())
    {
        setLearnMode(false);
        return;
    }

    // H31: Allow learning CC buttons as well as notes. Check for duplicate usage.
    bool duplicate = false;
    for (int i = 0; i < (int)mappings.size(); ++i)
    {
        if (i == learnTargetRow) continue;
        if (mappings[i].messageType == messageType
            && mappings[i].number == number
            && (mappings[i].channel == 0 || mappings[i].channel == channel))
        {
            duplicate = true;
            break;
        }
    }

    mappings[learnTargetRow].channel = channel;
    mappings[learnTargetRow].messageType = messageType;
    mappings[learnTargetRow].number = number;

    const juce::String desc = (messageType == 0 ? "Note " : "CC ")
        + juce::String(number) + ", ch " + juce::String(channel);
    overrideStatusMessage = duplicate ? (desc + " (already mapped!)") : ("Learned: " + desc);

    setLearnMode(false);
    refreshMappingsTable();
    saveMappings();
}

int MidiMappingsPanel::MappingTableModel::getNumRows()
{
    return owner.mappings.size();
}

void MidiMappingsPanel::MappingTableModel::paintRowBackground(juce::Graphics& g, int rowNumber, int width, int height, bool rowIsSelected)
{
    if (rowIsSelected)
        g.fillAll(juce::Colour::fromRGBA(0, 125, 225, 120));
    else if (rowNumber % 2 == 0)
        g.fillAll(UI::bgCard);
    else
        g.fillAll(UI::bgRoot);
}

void MidiMappingsPanel::MappingTableModel::paintCell(juce::Graphics& g, int rowNumber, int columnId, int width, int height, bool rowIsSelected)
{
    if (rowNumber < 0 || rowNumber >= (int)owner.mappings.size())
        return;

    const auto& entry = owner.mappings[rowNumber];
    g.setColour(juce::Colours::white);
    g.setFont(juce::Font(juce::FontOptions{ 12.0f }));

    switch (columnId) {
        case 1:
            g.drawText(juce::String(entry.channel), 2, 0, width - 4, height, juce::Justification::centredLeft);
            break;
        case 2:
            g.drawText(owner.getTypeLabel(entry.messageType), 2, 0, width - 4, height, juce::Justification::centredLeft);
            break;
        case 3:
            g.drawText(juce::String(entry.number), 2, 0, width - 4, height, juce::Justification::centredLeft);
            break;
        case 4:
            g.drawText(owner.getDeckLabel(entry.target), 2, 0, width - 4, height, juce::Justification::centredLeft);
            break;
        case 6:
            g.drawText(owner.getStatusLabel(entry), 2, 0, width - 4, height, juce::Justification::centredLeft);
            break;
        default:
            break;
    }
}

juce::Component* MidiMappingsPanel::MappingTableModel::refreshComponentForCell(int rowNumber, int columnId, bool, juce::Component* existingComponent)
{
	if (columnId == 1 || columnId == 3) {
		auto* editor = dynamic_cast<EditableTextEditor*>(existingComponent);
		if (editor == nullptr) {
			editor = new EditableTextEditor(owner);
			editor->setJustification(juce::Justification::centredLeft);
		}
		editor->clear();
		if (columnId == 1)
			editor->setText(juce::String(owner.mappings[rowNumber].channel), juce::dontSendNotification);
		else
			editor->setText(juce::String(owner.mappings[rowNumber].number), juce::dontSendNotification);
		editor->row = rowNumber;
		editor->columnId = columnId;
		return editor;
	}

	if (columnId == 2) {
		auto* combo = dynamic_cast<TypeComboBox*>(existingComponent);
		if (combo == nullptr) {
			combo = new TypeComboBox(owner);
			combo->addItem("Note", 1);
			combo->addItem("CC", 2);
			combo->onChange = [combo]() {
				if (combo == nullptr)
					return;
				const int row = combo->row;
				if (row < 0 || row >= (int)combo->owner.mappings.size())
					return;
				combo->owner.mappings[row].messageType = combo->getSelectedId() - 1;
				combo->owner.saveMappings();
				combo->owner.refreshMappingsTable();
			};
		}
		combo->setRow(rowNumber);
		combo->setSelectedId(owner.mappings[rowNumber].messageType + 1, juce::dontSendNotification);
		return combo;
	}

	if (columnId != 5)
		return existingComponent;

	auto* combo = dynamic_cast<ActionComboBox*>(existingComponent);
	if (combo == nullptr) {
		combo = new ActionComboBox(owner);
		auto choices = owner.getActionChoices();
		for (int i = 0; i < (int)choices.size(); ++i)
			combo->addItem(choices[i].second, i + 1);
	}

	combo->setRow(rowNumber);
	combo->onChange = [combo]() {
		if (combo == nullptr)
			return;

		const int row = combo->row;
		if (row < 0 || row >= (int)combo->owner.mappings.size())
			return;

		const int selectedId = combo->getSelectedId();
		auto choices = combo->owner.getActionChoices();
		if (selectedId <= 0 || selectedId > (int)choices.size())
			return;

		combo->owner.mappings[row].target = choices[selectedId - 1].first;
		combo->owner.saveMappings();
		combo->owner.refreshMappingsTable();
	};

	auto choices = owner.getActionChoices();
	auto it = std::find_if(choices.begin(), choices.end(), [&](auto& p){ return p.first == owner.mappings[rowNumber].target; });
	if (it != choices.end())
		combo->setSelectedId((int)std::distance(choices.begin(), it) + 1, juce::dontSendNotification);
	else
		combo->setSelectedId(1, juce::dontSendNotification);

	return combo;
}

juce::String MidiMappingsPanel::getDeckLabel(Midi::MidiActionTarget target)
{
    const auto name = MidiMappings::actionToString(target);
    if (name.startsWith("Deck1_")) return "Deck 1";
    if (name.startsWith("Deck2_")) return "Deck 2";
    return "Global";
}

juce::String MidiMappingsPanel::getActionLabel(Midi::MidiActionTarget target)
{
    return MidiMappings::actionToString(target);
}

juce::String MidiMappingsPanel::getTypeLabel(int messageType)
{
    return messageType == 0 ? "Note" : messageType == 1 ? "CC" : "Unknown";
}

juce::String MidiMappingsPanel::getStatusLabel(const Midi::MidiMappingEntry& entry)
{
    if (entry.target == Midi::MidiActionTarget::None)
    {
        if (entry.unknownAction.isNotEmpty())
            return "Unknown: " + entry.unknownAction;
        return "Unmapped";
    }
    juce::String s = "Mapped";
    if (entry.shift) s += " [Shift]";
    if (Midi::isContinuousAction(entry.target) && ! Midi::isJogAction(entry.target) && ! entry.pickup)
        s += " [NoPickup]";
    return s;
}

std::vector<std::pair<Midi::MidiActionTarget, juce::String>> MidiMappingsPanel::getActionChoices()
{
    return MidiMappings::getAllInputChoices();
}

juce::String MidiMappingsPanel::getSelectedMidiDeviceId() const
{
    const int idx = deviceSelector.getSelectedId() - 1;
    return (idx >= 0 && idx < (int)deviceIds.size()) ? deviceIds[idx] : juce::String();
}

juce::String MidiMappingsPanel::getSelectedMidiOutputDeviceId() const
{
    const int idx = deviceSelector.getSelectedId() - 1;
    return (idx >= 0 && idx < (int)outputDeviceIds.size()) ? outputDeviceIds[idx] : juce::String();
}

void MidiMappingsPanel::refreshOutputMappingsTable()
{
    outputMappingTable.updateContent();
    outputMappingTable.repaint();
}

int MidiMappingsPanel::OutputMappingTableModel::getNumRows()
{
    return owner.outputMappings.size();
}

void MidiMappingsPanel::OutputMappingTableModel::paintRowBackground(juce::Graphics& g, int rowNumber, int width, int height, bool rowIsSelected)
{
    if (rowIsSelected)
        g.fillAll(juce::Colour::fromRGBA(0, 125, 225, 120));
    else if (rowNumber % 2 == 0)
        g.fillAll(UI::bgCard);
    else
        g.fillAll(UI::bgRoot);
}

void MidiMappingsPanel::OutputMappingTableModel::paintCell(juce::Graphics& g, int rowNumber, int columnId, int width, int height, bool rowIsSelected)
{
    if (rowNumber < 0 || rowNumber >= (int)owner.outputMappings.size())
        return;

    const auto& entry = owner.outputMappings[rowNumber];
    g.setColour(juce::Colours::white);
    g.setFont(juce::Font(juce::FontOptions{ 12.0f }));

    switch (columnId) {
        case 2:
            g.drawText(juce::String(entry.channel), 2, 0, width - 4, height, juce::Justification::centredLeft);
            break;
        case 3:
            g.drawText(owner.getTypeLabel(entry.messageType), 2, 0, width - 4, height, juce::Justification::centredLeft);
            break;
        case 4:
            g.drawText(juce::String(entry.number), 2, 0, width - 4, height, juce::Justification::centredLeft);
            break;
        case 5:
            g.drawText(juce::String(entry.onValue), 2, 0, width - 4, height, juce::Justification::centredLeft);
            break;
        case 6:
            g.drawText(juce::String(entry.offValue), 2, 0, width - 4, height, juce::Justification::centredLeft);
            break;
        default:
            break;
    }
}

juce::Component* MidiMappingsPanel::OutputMappingTableModel::refreshComponentForCell(int rowNumber, int columnId, bool, juce::Component* existingComponent)
{
    if (columnId == 2 || columnId == 4 || columnId == 5 || columnId == 6) {
        auto* editor = dynamic_cast<OutputEditableTextEditor*>(existingComponent);
        if (editor == nullptr) {
            editor = new OutputEditableTextEditor(owner);
            editor->setJustification(juce::Justification::centredLeft);
        }

        editor->clear();
        if (columnId == 2)
            editor->setText(juce::String(owner.outputMappings[rowNumber].channel), juce::dontSendNotification);
        else if (columnId == 4)
            editor->setText(juce::String(owner.outputMappings[rowNumber].number), juce::dontSendNotification);
        else if (columnId == 5)
            editor->setText(juce::String(owner.outputMappings[rowNumber].onValue), juce::dontSendNotification);
        else if (columnId == 6)
            editor->setText(juce::String(owner.outputMappings[rowNumber].offValue), juce::dontSendNotification);

        editor->row = rowNumber;
        editor->columnId = columnId;
        return editor;
    }

    if (columnId == 3) {
        auto* combo = dynamic_cast<TypeComboBox*>(existingComponent);
        if (combo == nullptr) {
            combo = new TypeComboBox(owner);
            combo->addItem("Note", 1);
            combo->addItem("CC", 2);
            combo->onChange = [combo]() {
                if (combo == nullptr)
                    return;
                const int row = combo->row;
                if (row < 0 || row >= (int)combo->owner.outputMappings.size())
                    return;
                combo->owner.outputMappings[row].messageType = combo->getSelectedId() - 1;
                combo->owner.saveOutputMappings();
                combo->owner.refreshOutputMappingsTable();
            };
        }
        combo->setRow(rowNumber);
        combo->setSelectedId(owner.outputMappings[rowNumber].messageType + 1, juce::dontSendNotification);
        return combo;
    }

    if (columnId != 1)
        return existingComponent;

    auto* combo = dynamic_cast<OutputActionComboBox*>(existingComponent);
    if (combo == nullptr) {
        combo = new OutputActionComboBox(owner);
        auto choices = owner.getOutputActionChoices();
        for (int i = 0; i < (int)choices.size(); ++i)
            combo->addItem(choices[i].second, i + 1);
    }

    combo->setRow(rowNumber);
    combo->onChange = [combo]() {
        if (combo == nullptr)
            return;
        const int row = combo->row;
        if (row < 0 || row >= (int)combo->owner.outputMappings.size())
            return;
        const int selectedId = combo->getSelectedId();
        auto choices = combo->owner.getOutputActionChoices();
        if (selectedId <= 0 || selectedId > (int)choices.size())
            return;
        combo->owner.outputMappings[row].target = choices[selectedId - 1].first;
        combo->owner.saveOutputMappings();
        combo->owner.refreshOutputMappingsTable();
    };

    auto choices = owner.getOutputActionChoices();
    auto it = std::find_if(choices.begin(), choices.end(), [&](auto& p) { return p.first == owner.outputMappings[rowNumber].target; });
    if (it != choices.end())
        combo->setSelectedId((int)std::distance(choices.begin(), it) + 1, juce::dontSendNotification);
    else
        combo->setSelectedId(1, juce::dontSendNotification);

    return combo;
}

std::vector<std::pair<Midi::MidiActionTarget, juce::String>> MidiMappingsPanel::getOutputActionChoices()
{
    return MidiMappings::getAllOutputChoices();
}

void MidiMappingsPanel::setOutputMode(bool enable)
{
    outputModeActive = enable;
    inputModeBtn.setToggleState(!enable, juce::dontSendNotification);
    outputModeBtn.setToggleState(enable, juce::dontSendNotification);
    mappingTable.setVisible(!enable);
    outputMappingTable.setVisible(enable);
    learnBtn.setEnabled(!enable);
    if (enable)
        refreshOutputDeviceList();
    else
        refreshDeviceList();
}

juce::String MidiMappingsPanel::getMappingDeviceId() const
{
    return outputModeActive ? getSelectedMidiOutputDeviceId() : getSelectedMidiDeviceId();
}
