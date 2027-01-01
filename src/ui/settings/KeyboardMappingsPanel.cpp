#include "KeyboardMappingsPanel.h"
#include "../../utilities/UIConstants.h"
#include "CustomLookAndFeel.h"

namespace
{

class ShortcutsOverviewContent : public juce::Component,
                                 public juce::TableListBoxModel
{
public:
    explicit ShortcutsOverviewContent(const Control::KeyboardController& ctrl)
        : controller(ctrl)
    {
        setSize(560, 440);

        noteLabel.setText("Tip: Press Ctrl+, (Cmd+, on macOS) and open the Keyboard tab to customize bindings.",
                          juce::dontSendNotification);
        noteLabel.setFont(juce::Font(juce::FontOptions{ 11.0f }));
        noteLabel.setColour(juce::Label::textColourId, UI::textSecondary);
        addAndMakeVisible(noteLabel);

        table.setModel(this);
        table.setColour(juce::ListBox::backgroundColourId, UI::bgRoot);
        table.setRowHeight(22);
        auto& header = table.getHeader();
        header.addColumn("Group",  1, 90,  60, 140, juce::TableHeaderComponent::defaultFlags);
        header.addColumn("Action", 2, 290, 150, 400, juce::TableHeaderComponent::defaultFlags);
        header.addColumn("Key",    3, 150, 80,  220, juce::TableHeaderComponent::defaultFlags);
        addAndMakeVisible(table);
    }

    void resized() override
    {
        auto area = getLocalBounds().reduced(10);
        noteLabel.setBounds(area.removeFromBottom(24));
        area.removeFromBottom(4);
        table.setBounds(area);
    }

    int getNumRows() override
    {
        return Control::KeyboardController::kNumShortcuts;
    }

    void paintRowBackground(juce::Graphics& g, int rowNumber, int /*width*/, int /*height*/, bool rowIsSelected) override
    {
        if (rowIsSelected)
            g.fillAll(UI::deck1Accent.withAlpha(0.2f));
        else if (rowNumber % 2 == 1)
            g.fillAll(UI::bgCard.withAlpha(0.45f));
    }

    void paintCell(juce::Graphics& g, int rowNumber, int columnId, int width, int height, bool /*rowIsSelected*/) override
    {
        const auto id = static_cast<Control::ShortcutId>(rowNumber);
        const auto& meta = Control::KeyboardController::getMeta(id);
        juce::String text;
        if (columnId == 1)      text = meta.group;
        else if (columnId == 2) text = meta.description;
        else if (columnId == 3) text = controller.getDisplayKey(id);

        g.setFont(juce::Font(juce::FontOptions{ 12.0f }));
        g.setColour(columnId == 3 ? UI::deck1Accent : juce::Colours::white);
        g.drawText(text, 6, 0, width - 12, height, juce::Justification::centredLeft, true);
    }

private:
    const Control::KeyboardController& controller;
    juce::Label noteLabel;
    juce::TableListBox table;
};

} // namespace

//==============================================================================

KeyboardMappingsPanel::KeyboardMappingsPanel(Control::KeyboardController& controller)
    : keyboardController(controller)
{
    setWantsKeyboardFocus(true);

    headerLabel.setText("Keyboard shortcuts (click a Key cell and press a new key to rebind)",
                        juce::dontSendNotification);
    headerLabel.setFont(juce::Font(juce::FontOptions{ 13.0f }).boldened());
    headerLabel.setColour(juce::Label::textColourId, juce::Colours::white);
    addAndMakeVisible(headerLabel);

    noteLabel.setText("Note: some desktops reserve F10, F11, or F12. Rebind them here if your window manager intercepts them.",
                      juce::dontSendNotification);
    noteLabel.setFont(juce::Font(juce::FontOptions{ 11.0f }));
    noteLabel.setColour(juce::Label::textColourId, UI::textSecondary);
    addAndMakeVisible(noteLabel);

    resetAllBtn.setWantsKeyboardFocus(false);
    resetAllBtn.setColour(juce::TextButton::buttonColourId, UI::bgCard);
    resetAllBtn.setColour(juce::TextButton::textColourOffId, juce::Colours::white);
    resetAllBtn.onClick = [this]
    {
        capturingRow = -1;
        keyboardController.resetAllBindings();
        keyboardController.saveToFile();
        table.repaint();
    };
    addAndMakeVisible(resetAllBtn);

    table.setModel(this);
    table.setWantsKeyboardFocus(false);
    table.setColour(juce::ListBox::backgroundColourId, UI::bgRoot);
    table.setRowHeight(24);
    auto& header = table.getHeader();
    header.addColumn("Group",  1, 90,  60,  140, juce::TableHeaderComponent::defaultFlags);
    header.addColumn("Action", 2, 260, 140, 420, juce::TableHeaderComponent::defaultFlags);
    header.addColumn("Key",    3, 180, 100, 260, juce::TableHeaderComponent::defaultFlags);
    header.addColumn("Reset",  4, 70,  55,  90,  juce::TableHeaderComponent::defaultFlags);
    addAndMakeVisible(table);
}

void KeyboardMappingsPanel::paint(juce::Graphics& g)
{
    g.fillAll(UI::bgSurface);
}

void KeyboardMappingsPanel::resized()
{
    auto area = getLocalBounds().reduced(10);

    auto topRow = area.removeFromTop(28);
    resetAllBtn.setBounds(topRow.removeFromRight(170));
    topRow.removeFromRight(8);
    headerLabel.setBounds(topRow);

    area.removeFromTop(4);
    noteLabel.setBounds(area.removeFromTop(20));
    area.removeFromTop(6);
    table.setBounds(area);
}

int KeyboardMappingsPanel::getNumRows()
{
    return Control::KeyboardController::kNumShortcuts;
}

void KeyboardMappingsPanel::paintRowBackground(juce::Graphics& g, int rowNumber, int /*width*/, int /*height*/, bool rowIsSelected)
{
    if (rowNumber == capturingRow)
        g.fillAll(UI::deck2Accent.withAlpha(0.28f));
    else if (rowIsSelected)
        g.fillAll(UI::deck1Accent.withAlpha(0.18f));
    else if (rowNumber % 2 == 1)
        g.fillAll(UI::bgCard.withAlpha(0.45f));
}

void KeyboardMappingsPanel::paintCell(juce::Graphics& g, int rowNumber, int columnId, int width, int height, bool /*rowIsSelected*/)
{
    const auto id = static_cast<Control::ShortcutId>(rowNumber);
    const auto& meta = Control::KeyboardController::getMeta(id);
    const bool modified = keyboardController.isModified(id);

    g.setFont(juce::Font(juce::FontOptions{ 12.0f }));

    if (columnId == 1)
    {
        g.setColour(UI::textSecondary);
        g.drawText(meta.group, 6, 0, width - 12, height, juce::Justification::centredLeft, true);
    }
    else if (columnId == 2)
    {
        g.setColour(juce::Colours::white);
        g.drawText(meta.description, 6, 0, width - 12, height, juce::Justification::centredLeft, true);
    }
    else if (columnId == 3)
    {
        if (rowNumber == capturingRow)
        {
            g.setColour(UI::deck2Accent);
            g.drawText("Press a key... (Esc cancels)", 6, 0, width - 12, height, juce::Justification::centredLeft, true);
        }
        else
        {
            g.setColour(modified ? UI::accentWarning : UI::deck1Accent);
            g.drawText(keyboardController.getDisplayKey(id), 6, 0, width - 12, height, juce::Justification::centredLeft, true);
        }
    }
    else if (columnId == 4)
    {
        g.setColour(modified ? juce::Colours::white : UI::textSecondary.withAlpha(0.45f));
        g.drawText("Reset", 4, 0, width - 8, height, juce::Justification::centred, true);
    }
}

void KeyboardMappingsPanel::cellClicked(int rowNumber, int columnId, const juce::MouseEvent&)
{
    if (rowNumber < 0 || rowNumber >= getNumRows())
        return;

    const auto id = static_cast<Control::ShortcutId>(rowNumber);
    if (columnId == 3)
    {
        capturingRow = rowNumber;
        grabKeyboardFocus();
        table.repaint();
    }
    else if (columnId == 4)
    {
        capturingRow = -1;
        keyboardController.resetBinding(id);
        keyboardController.saveToFile();
        table.repaint();
    }
}

bool KeyboardMappingsPanel::keyPressed(const juce::KeyPress& key)
{
    if (capturingRow < 0 || capturingRow >= getNumRows())
        return false;

    const auto id = static_cast<Control::ShortcutId>(capturingRow);
    capturingRow = -1;

    if (key.isKeyCode(juce::KeyPress::escapeKey))
    {
        table.repaint();
        return true;
    }

    const auto newBinding = Control::KeyBinding::fromKeyPress(key);
    applyCapturedBinding(id, newBinding);
    return true;
}

void KeyboardMappingsPanel::applyCapturedBinding(Control::ShortcutId targetId,
                                                 const Control::KeyBinding& binding)
{
    const auto conflictId = keyboardController.findConflict(binding, targetId);
    if (conflictId != Control::ShortcutId::Count)
    {
        const auto& conflictMeta = Control::KeyboardController::getMeta(conflictId);
        const auto& targetMeta   = Control::KeyboardController::getMeta(targetId);

        juce::Component::SafePointer<KeyboardMappingsPanel> safe(this);
        juce::AlertWindow::showOkCancelBox(
            juce::AlertWindow::WarningIcon,
            "Shortcut already in use",
            binding.toDisplayString() + " is already assigned to \""
                + juce::String(conflictMeta.group) + " - " + juce::String(conflictMeta.description)
                + "\".\n\nSwap it with \""
                + juce::String(targetMeta.group) + " - " + juce::String(targetMeta.description) + "\"?",
            "Swap",
            "Cancel",
            this,
            juce::ModalCallbackFunction::create([safe, targetId, conflictId](int result) {
                if (auto* self = safe.getComponent())
                {
                    if (result == 1)
                    {
                        self->keyboardController.swapBindings(targetId, conflictId);
                        self->keyboardController.saveToFile();
                    }
                    self->table.repaint();
                }
            }));
        return;
    }

    keyboardController.setBinding(targetId, binding);
    keyboardController.saveToFile();
    table.repaint();
}

void KeyboardMappingsPanel::showShortcutsOverview(const Control::KeyboardController& controller,
                                                  juce::Component* parent)
{
    juce::DialogWindow::LaunchOptions options;
    options.content.setOwned(new ShortcutsOverviewContent(controller));
    options.dialogTitle = "Keyboard Shortcuts";
    options.dialogBackgroundColour = UI::bgSurface;
    options.escapeKeyTriggersCloseButton = true;
    options.useNativeTitleBar = false;
    options.resizable = true;
    options.componentToCentreAround = parent;
    options.launchAsync();
}
