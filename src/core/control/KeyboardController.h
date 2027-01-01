#pragma once

#include <JuceHeader.h>
#include <array>
#include <functional>
#include <set>
#include <vector>
#include "Actions.h"

namespace Control
{

/**
 * Pure value type describing a normalized keyboard shortcut.
 *
 * Letters are stored uppercase (e.g. 'A') with modifiers tracked separately so
 * Linux ('a' vs 'A') and Windows behave identically.
 */
struct KeyBinding
{
    int  keyCode = 0;     ///< Uppercase ASCII for letters, or JUCE KeyPress keyCode
    bool ctrl    = false; ///< Ctrl on Linux/Windows, Cmd on macOS
    bool shift   = false;
    bool alt     = false;

    bool isValid() const noexcept { return keyCode != 0; }

    bool operator==(const KeyBinding& other) const noexcept
    {
        return keyCode == other.keyCode
            && ctrl    == other.ctrl
            && shift   == other.shift
            && alt     == other.alt;
    }

    bool operator!=(const KeyBinding& other) const noexcept
    {
        return ! (*this == other);
    }

    bool operator<(const KeyBinding& other) const noexcept
    {
        if (keyCode != other.keyCode) return keyCode < other.keyCode;
        if (ctrl    != other.ctrl)    return ctrl < other.ctrl;
        if (shift   != other.shift)   return shift < other.shift;
        return alt < other.alt;
    }

    /// Normalize ASCII lowercase letters to uppercase so platforms agree.
    static int normalizeKeyCode(int rawCode) noexcept
    {
        if (rawCode >= 'a' && rawCode <= 'z')
            return rawCode - ('a' - 'A');
        return rawCode;
    }

    /// Human-readable label such as "A", "Shift+F1", "Ctrl+,".
    juce::String toDisplayString() const;

    /// Serialized string for XML persistence (e.g. "ctrl+shift+F1").
    juce::String toConfigString() const;

    /// Parse a string previously returned by toConfigString().
    static KeyBinding fromConfigString(const juce::String& str);

#if JUCE_MODULE_AVAILABLE_juce_gui_basics
    /// Build a normalized KeyBinding from a JUCE KeyPress.
    static KeyBinding fromKeyPress(const juce::KeyPress& key);
#endif
};

/**
 * Every customizable keyboard shortcut in the application.
 */
enum class ShortcutId
{
    // Deck 1
    Deck1_PlayPause = 0,
    Deck1_Cue,
    Deck1_Sync,
    Deck1_Headphones,
    Deck1_HotCue1,
    Deck1_HotCue2,
    Deck1_HotCue3,
    Deck1_HotCue4,
    Deck1_HotCue5,
    Deck1_HotCue6,
    Deck1_HotCueClear1,
    Deck1_HotCueClear2,
    Deck1_HotCueClear3,
    Deck1_HotCueClear4,
    Deck1_HotCueClear5,
    Deck1_HotCueClear6,
    Deck1_LoopIn,
    Deck1_LoopOut,
    Deck1_Reloop,
    Deck1_LoopHalve,
    Deck1_LoopDouble,
    Deck1_BeatJumpBack,
    Deck1_BeatJumpForward,
    Deck1_NudgeSlower,
    Deck1_NudgeFaster,
    Deck1_LoadSelected,

    // Deck 2
    Deck2_PlayPause,
    Deck2_Cue,
    Deck2_Sync,
    Deck2_Headphones,
    Deck2_HotCue1,
    Deck2_HotCue2,
    Deck2_HotCue3,
    Deck2_HotCue4,
    Deck2_HotCue5,
    Deck2_HotCue6,
    Deck2_HotCueClear1,
    Deck2_HotCueClear2,
    Deck2_HotCueClear3,
    Deck2_HotCueClear4,
    Deck2_HotCueClear5,
    Deck2_HotCueClear6,
    Deck2_LoopIn,
    Deck2_LoopOut,
    Deck2_Reloop,
    Deck2_LoopHalve,
    Deck2_LoopDouble,
    Deck2_BeatJumpBack,
    Deck2_BeatJumpForward,
    Deck2_NudgeSlower,
    Deck2_NudgeFaster,
    Deck2_LoadSelected,

    // Global
    Global_ToggleLibrary,
    Global_BrowseUp,
    Global_BrowseDown,
    Global_Search,
    Global_CrossfaderLeft,
    Global_CrossfaderRight,
    Global_RemoveTrack,
    Global_ClosePanel,
    Global_OpenSettings,
    Global_ShowShortcuts,

    Count
};

/**
 * Static metadata describing a single ShortcutId.
 */
struct ShortcutMeta
{
    ShortcutId  id;
    const char* configKey;    ///< Stable XML attribute/element id
    const char* group;        ///< "Deck 1", "Deck 2", or "Global"
    const char* description;  ///< User-facing label
    KeyBinding  defaultKey;
    ActionId    actionId;     ///< Meaningful when isDeckAction is true
    int         deck;         ///< 0, 1, or -1 for global
    int         index;        ///< Hot cue 0..5, beat jump -4/+4, etc.
    double      value;        ///< Signed direction for nudge/browse/crossfader
    bool        isDeckAction; ///< true -> dispatches Action via ActionDispatcher
    bool        isHold;       ///< true -> fires pressed=false on release / focus loss
    bool        allowRepeat;  ///< true -> allow OS key repeat (browse, crossfader)
};

/**
 * Translates keyboard events into Plan 05 Actions or global UI shortcuts,
 * manages key-repeat suppression, held-key tracking (CUE, nudge), focus-loss
 * release, conflict detection, and sparse XML override persistence
 * (~/.otodecks/KeyMappings.xml).
 *
 * Non-GUI core logic: works in headless unit tests without juce_gui_basics.
 */
class KeyboardController
{
public:
    static constexpr int kNumShortcuts       = static_cast<int>(ShortcutId::Count);
    static constexpr int kDefaultBeatJump    = 4;
    static constexpr double kCrossfaderStep  = 0.05;

    // Platform-independent key codes matching JUCE's KeyPress constants.
    static constexpr int kKeySpace     = 32;
    static constexpr int kKeyEscape    = 27;
    static constexpr int kKeyDelete    = 65535;
    static constexpr int kKeyUp        = 65538;
    static constexpr int kKeyDown      = 65539;
    static constexpr int kKeyLeft      = 65536;
    static constexpr int kKeyRight     = 65537;
    static constexpr int kKeyF1        = 65540;

    KeyboardController();

    /// Return the static table of all shortcuts and defaults.
    static const std::array<ShortcutMeta, kNumShortcuts>& getMetadataTable() noexcept;

    /// Return metadata for a specific ShortcutId.
    static const ShortcutMeta& getMeta(ShortcutId id) noexcept;

    /// Return the currently bound key for a shortcut.
    KeyBinding getBinding(ShortcutId id) const noexcept;

    /// Return the default key for a shortcut.
    static KeyBinding getDefaultBinding(ShortcutId id) noexcept;

    /// Return the display string for the currently bound key (e.g. "A").
    juce::String getDisplayKey(ShortcutId id) const;

    /// Return "description (KEY)" for tooltips.
    juce::String formatTooltip(ShortcutId id, const juce::String& baseText = {}) const;

    /// Find another shortcut already using `binding`, or ShortcutId::Count if free.
    ShortcutId findConflict(const KeyBinding& binding, ShortcutId excluding = ShortcutId::Count) const noexcept;

    /// Set a new binding for `id`. Does not automatically swap conflicts.
    void setBinding(ShortcutId id, const KeyBinding& binding);

    /// Swap the bindings currently assigned to `a` and `b`.
    void swapBindings(ShortcutId a, ShortcutId b);

    /// Reset a single shortcut to its default binding.
    void resetBinding(ShortcutId id);

    /// Reset all shortcuts to their default bindings.
    void resetAllBindings();

    /// Return true if `id` differs from its default binding.
    bool isModified(ShortcutId id) const noexcept;

    // ── Event handling ─────────────────────────────────────────────────────

    /**
     * Handle a key-down event.
     *
     * @param binding         Normalized KeyBinding for the pressed key.
     * @param textFieldActive True when a juce::TextEditor has keyboard focus.
     * @param dialogOpen      True when a modal dialog is open.
     * @return true if the key was consumed.
     */
    bool handleKeyDown(const KeyBinding& binding,
                       bool textFieldActive = false,
                       bool dialogOpen = false);

    /**
     * Release any held shortcuts whose key is no longer down.
     *
     * @param isKeyDown Callback returning true if the given keyCode is held.
     */
    void updateHeldStates(const std::function<bool(int keyCode)>& isKeyDown);

    /**
     * Release a specific key code (useful for headless tests).
     */
    void handleKeyUp(int keyCode);

    /**
     * Immediately release all held press/hold actions (e.g. window focus loss).
     */
    void releaseAllHeld();

    /// Return true if any hold action (CUE, Nudge) is currently active.
    bool hasHeldActions() const noexcept { return ! activeHeldShortcuts.empty(); }

    // ── Persistence (~/.otodecks/KeyMappings.xml) ──────────────────────────

    /// Default path: ~/.otodecks/KeyMappings.xml
    static juce::File getMappingsFile();

    /// Save ONLY bindings that differ from defaults (so new defaults reach users).
    bool saveToFile(const juce::File& file = getMappingsFile()) const;

    /// Load sparse overrides on top of defaults. Missing/unknown entries are ignored.
    bool loadFromFile(const juce::File& file = getMappingsFile());

    /// Build XML document containing only overridden bindings.
    std::unique_ptr<juce::XmlElement> createOverridesXml() const;

    /// Apply overrides from an XML element onto defaults.
    void applyOverridesXml(const juce::XmlElement* xml);

    // ── Callbacks ──────────────────────────────────────────────────────────

    /// Fired for deck actions (Plan 05 ActionDispatcher).
    std::function<void(const Action&)> onAction;

    /// Fired for global non-deck shortcuts (library toggle, browse, search, etc.).
    std::function<void(ShortcutId)> onGlobalShortcut;

    /// Fired whenever bindings change (so UI can refresh tooltips).
    std::function<void()> onBindingsChanged;

private:
    ShortcutId findShortcutForBinding(const KeyBinding& binding) const noexcept;
    void dispatchShortcut(const ShortcutMeta& meta, bool pressed);

    std::array<KeyBinding, kNumShortcuts> bindings;

    /// Key codes currently held down (normalized) for repeat suppression.
    std::set<int> pressedKeyCodes;

    /// Active hold shortcuts (CUE, Nudge) mapped by their keyCode at press time.
    struct ActiveHold
    {
        ShortcutId id;
        int        keyCode;
    };
    std::vector<ActiveHold> activeHeldShortcuts;
};

#if JUCE_MODULE_AVAILABLE_juce_gui_basics
/**
 * Thin JUCE KeyListener adapter that delegates to a KeyboardController while
 * checking TextEditor focus and open modal dialogs.
 */
class KeyboardListenerAdapter : public juce::KeyListener
{
public:
    explicit KeyboardListenerAdapter(KeyboardController& ctrl) : controller(ctrl) {}

    bool keyPressed(const juce::KeyPress& key, juce::Component* originatingComponent) override;
    bool keyStateChanged(bool isKeyDown, juce::Component* originatingComponent) override;

private:
    static bool isTextEditorFocused();
    static bool isModalDialogOpen();

    KeyboardController& controller;
};
#endif

} // namespace Control
