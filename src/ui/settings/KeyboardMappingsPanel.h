#pragma once

#include <JuceHeader.h>
#include "../../core/control/KeyboardController.h"

/**
 * Settings tab for viewing and customizing keyboard shortcuts.
 * Saves only overrides to ~/.otodecks/KeyMappings.xml.
 */
class KeyboardMappingsPanel : public juce::Component,
                              public juce::TableListBoxModel
{
public:
    explicit KeyboardMappingsPanel(Control::KeyboardController& controller);
    ~KeyboardMappingsPanel() override = default;

    void paint(juce::Graphics& g) override;
    void resized() override;
    bool keyPressed(const juce::KeyPress& key) override;

    // juce::TableListBoxModel
    int  getNumRows() override;
    void paintRowBackground(juce::Graphics& g, int rowNumber, int width, int height, bool rowIsSelected) override;
    void paintCell(juce::Graphics& g, int rowNumber, int columnId, int width, int height, bool rowIsSelected) override;
    void cellClicked(int rowNumber, int columnId, const juce::MouseEvent& e) override;

    /// Open a read-only modal overview window listing all current shortcuts (Ctrl+/).
    static void showShortcutsOverview(const Control::KeyboardController& controller,
                                      juce::Component* parent = nullptr);

private:
    void applyCapturedBinding(Control::ShortcutId targetId, const Control::KeyBinding& binding);

    Control::KeyboardController& keyboardController;

    juce::Label headerLabel;
    juce::Label noteLabel;
    juce::TextButton resetAllBtn{ "Reset all to defaults" };
    juce::TableListBox table;

    int capturingRow = -1;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(KeyboardMappingsPanel)
};
