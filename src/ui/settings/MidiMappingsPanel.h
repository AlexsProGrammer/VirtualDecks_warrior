#pragma once

#include <JuceHeader.h>
#include "../../core/midi/MidiMapper.h"
#include "../../core/data/MidiMappings.h"
#include "../../core/data/AppSettings.h"
#include "CustomLookAndFeel.h"

class MidiMappingsPanel : public juce::Component,
                         private juce::Button::Listener,
                         private juce::ComboBox::Listener
{
public:
    explicit MidiMappingsPanel(Midi::MidiMapper& mapper);
    ~MidiMappingsPanel() override;

    void paint(juce::Graphics& g) override;
    void resized() override;

    void setOnMappingsChanged(std::function<void()> cb) { onMappingsChanged = std::move(cb); }

private:
    struct EditableTextEditor : public juce::TextEditor
    {
        explicit EditableTextEditor(MidiMappingsPanel& owner_) : owner(owner_) {}
        void focusLost(juce::Component::FocusChangeType cause) override
        {
            juce::TextEditor::focusLost(cause);
            commitValue();
        }

        void commitValue()
        {
            if (row < 0 || row >= (int)owner.mappings.size())
                return;

            const int value = getText().getIntValue();
            if (columnId == 1)
                owner.mappings[row].channel = juce::jlimit(0, 16, value);
            else if (columnId == 3)
                owner.mappings[row].number = juce::jlimit(0, 127, value);

            owner.saveMappings();
            owner.refreshMappingsTable();
        }

        MidiMappingsPanel& owner;
        int row = -1;
        int columnId = -1;
    };

    struct TypeComboBox : public juce::ComboBox
    {
        explicit TypeComboBox(MidiMappingsPanel& owner_) : owner(owner_) {}
        void setRow(int newRow) { row = newRow; }
        MidiMappingsPanel& owner;
        int row = -1;
    };

    struct ActionComboBox : public juce::ComboBox
    {
        explicit ActionComboBox(MidiMappingsPanel& owner_) : owner(owner_) {}
        void setRow(int newRow) { row = newRow; }
        MidiMappingsPanel& owner;
        int row = -1;
    };

    struct OutputEditableTextEditor : public juce::TextEditor
    {
        explicit OutputEditableTextEditor(MidiMappingsPanel& owner_) : owner(owner_) {}
        void focusLost(juce::Component::FocusChangeType cause) override
        {
            juce::TextEditor::focusLost(cause);
            commitValue();
        }

        void commitValue()
        {
            if (row < 0 || row >= (int)owner.outputMappings.size())
                return;

            const int value = getText().getIntValue();
            if (columnId == 2)
                owner.outputMappings[row].channel = juce::jlimit(1, 16, value);
            else if (columnId == 4)
                owner.outputMappings[row].number = juce::jlimit(0, 127, value);
            else if (columnId == 5)
                owner.outputMappings[row].onValue = juce::jlimit(0, 127, value);
            else if (columnId == 6)
                owner.outputMappings[row].offValue = juce::jlimit(0, 127, value);

            owner.saveOutputMappings();
            owner.refreshOutputMappingsTable();
        }

        MidiMappingsPanel& owner;
        int row = -1;
        int columnId = -1;
    };

    struct OutputActionComboBox : public juce::ComboBox
    {
        explicit OutputActionComboBox(MidiMappingsPanel& owner_) : owner(owner_) {}
        void setRow(int newRow) { row = newRow; }
        MidiMappingsPanel& owner;
        int row = -1;
    };

    struct MappingTableModel : public juce::TableListBoxModel
    {
        explicit MappingTableModel(MidiMappingsPanel& owner_) : owner(owner_) {}

        int getNumRows() override;
        void paintRowBackground(juce::Graphics& g, int rowNumber, int width, int height, bool rowIsSelected) override;
        void paintCell(juce::Graphics& g, int rowNumber, int columnId, int width, int height, bool rowIsSelected) override;
        juce::Component* refreshComponentForCell(int rowNumber, int columnId, bool isRowSelected, juce::Component* existingComponent) override;

        MidiMappingsPanel& owner;
    };

    struct OutputMappingTableModel : public juce::TableListBoxModel
    {
        explicit OutputMappingTableModel(MidiMappingsPanel& owner_) : owner(owner_) {}

        int getNumRows() override;
        void paintRowBackground(juce::Graphics& g, int rowNumber, int width, int height, bool rowIsSelected) override;
        void paintCell(juce::Graphics& g, int rowNumber, int columnId, int width, int height, bool rowIsSelected) override;
        juce::Component* refreshComponentForCell(int rowNumber, int columnId, bool isRowSelected, juce::Component* existingComponent) override;

        MidiMappingsPanel& owner;
    };

    void buttonClicked(juce::Button* button) override;
    void comboBoxChanged(juce::ComboBox* comboBoxThatHasChanged) override;

    void refreshDeviceList();
    void refreshOutputDeviceList();
    void refreshMappingsTable();
    void refreshOutputMappingsTable();
    void onDeviceListChanged();
    void saveMappings();
    void saveOutputMappings();
    void loadSavedMappings();
    void loadSavedOutputMappings();
    void restoreSavedInputDevice();
    void restoreSavedOutputDevice();
    void setOutputMode(bool enable);
    void updateStatusLabel();
    void setLearnMode(bool enable);
    void handleLearnMessage(int channel, int messageType, int number, int value);
    void offerLegacyHotCueConversion();
    juce::String getSelectedMidiDeviceId() const;
    juce::String getSelectedMidiOutputDeviceId() const;
    juce::String getMappingDeviceId() const;
    void setActionForRow(int row, Midi::MidiActionTarget target);

    static juce::String getDeckLabel(Midi::MidiActionTarget target);
    static juce::String getActionLabel(Midi::MidiActionTarget target);
    static juce::String getTypeLabel(int messageType);
    static juce::String getStatusLabel(const Midi::MidiMappingEntry& entry);
    static std::vector<std::pair<Midi::MidiActionTarget, juce::String>> getActionChoices();
    static std::vector<std::pair<Midi::MidiActionTarget, juce::String>> getOutputActionChoices();

    Midi::MidiMapper& mapper;
    juce::TextButton inputModeBtn{ "INPUT" };
    juce::TextButton outputModeBtn{ "OUTPUT" };
    juce::ComboBox deviceSelector;
    juce::TextButton refreshBtn{ "Autodetect" };
    juce::TextButton importBtn{ "Import..." };
    juce::TextButton exportBtn{ "Export..." };
    struct ToolbarDivider : public juce::Component
    {
        void paint(juce::Graphics& g) override
        {
            g.fillAll(UI::borderSubtle);
        }
    };
    ToolbarDivider toolbarDivider;
    ToolbarDivider toolbarDivider2;
    juce::TextButton addRowBtn{ "Add" };
    juce::TextButton clearRowBtn{ "Remove" };
    juce::TextButton learnBtn{ "MIDI Learn" };
    juce::TextButton arduinoPresetBtn{ "Arduino" };
    juce::TableListBox mappingTable;
    juce::TableListBox outputMappingTable;
    juce::Label statusLabel{ "status", "None" };
    juce::String overrideStatusMessage;
    juce::MidiDeviceListConnection deviceListConnection;
    bool legacyHotCuePromptShown = false;
    bool outputModeActive = false;
    bool learnModeActive = false;
    int learnTargetRow = -1;
    std::shared_ptr<juce::FileChooser> fileChooserRef;
    std::function<void()> onMappingsChanged;
    std::vector<Midi::MidiMappingEntry> mappings;
    std::vector<Midi::MidiOutputEntry> outputMappings;
    std::vector<juce::String> deviceIds;
    std::vector<juce::String> outputDeviceIds;
    MappingTableModel tableModel{ *this };
    OutputMappingTableModel outputTableModel{ *this };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MidiMappingsPanel)
};
