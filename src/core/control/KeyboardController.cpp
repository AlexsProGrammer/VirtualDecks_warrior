#include "KeyboardController.h"
#include "../data/SafeFileWriter.h"

namespace Control
{

namespace
{

constexpr KeyBinding mkKey(int code, bool ctrl = false, bool shift = false, bool alt = false) noexcept
{
    return { KeyBinding::normalizeKeyCode(code), ctrl, shift, alt };
}

constexpr int fKey(int n) noexcept
{
    return KeyboardController::kKeyF1 + (n - 1);
}

#if JUCE_MODULE_AVAILABLE_juce_gui_basics
static_assert(KeyboardController::kKeySpace  == juce::KeyPress::spaceKey,       "spaceKey mismatch");
static_assert(KeyboardController::kKeyEscape == juce::KeyPress::escapeKey,      "escapeKey mismatch");
static_assert(KeyboardController::kKeyDelete == juce::KeyPress::deleteKey,      "deleteKey mismatch");
static_assert(KeyboardController::kKeyLeft   == juce::KeyPress::leftKey,        "leftKey mismatch");
static_assert(KeyboardController::kKeyRight  == juce::KeyPress::rightKey,       "rightKey mismatch");
static_assert(KeyboardController::kKeyUp     == juce::KeyPress::upKey,          "upKey mismatch");
static_assert(KeyboardController::kKeyDown   == juce::KeyPress::downKey,        "downKey mismatch");
static_assert(KeyboardController::kKeyF1     == juce::KeyPress::F1Key,          "F1Key mismatch");
#endif

const std::array<ShortcutMeta, KeyboardController::kNumShortcuts>& buildMetaTable() noexcept
{
    static const std::array<ShortcutMeta, KeyboardController::kNumShortcuts> table = {{
        // ── Deck 1 ────────────────────────────────────────────────────────
        { ShortcutId::Deck1_PlayPause,       "d1_play",       "Deck 1", "Play / pause",              mkKey('A'),            ActionId::PlayPause, 0,  0,  0.0, true,  false, false },
        { ShortcutId::Deck1_Cue,             "d1_cue",        "Deck 1", "CUE (hold to preview)",     mkKey('S'),            ActionId::Cue,       0,  0,  0.0, true,  true,  false },
        { ShortcutId::Deck1_Sync,            "d1_sync",       "Deck 1", "Sync",                      mkKey('D'),            ActionId::Sync,      0,  0,  0.0, true,  false, false },
        { ShortcutId::Deck1_Headphones,      "d1_hp",         "Deck 1", "Headphones",                mkKey('F'),            ActionId::HeadphoneCue, 0, 0, 0.0, true, false, false },
        { ShortcutId::Deck1_HotCue1,         "d1_hc1",        "Deck 1", "Hot cue 1",                 mkKey(fKey(1)),        ActionId::HotCue,    0,  0,  0.0, true,  false, false },
        { ShortcutId::Deck1_HotCue2,         "d1_hc2",        "Deck 1", "Hot cue 2",                 mkKey(fKey(2)),        ActionId::HotCue,    0,  1,  0.0, true,  false, false },
        { ShortcutId::Deck1_HotCue3,         "d1_hc3",        "Deck 1", "Hot cue 3",                 mkKey(fKey(3)),        ActionId::HotCue,    0,  2,  0.0, true,  false, false },
        { ShortcutId::Deck1_HotCue4,         "d1_hc4",        "Deck 1", "Hot cue 4",                 mkKey(fKey(4)),        ActionId::HotCue,    0,  3,  0.0, true,  false, false },
        { ShortcutId::Deck1_HotCue5,         "d1_hc5",        "Deck 1", "Hot cue 5",                 mkKey(fKey(5)),        ActionId::HotCue,    0,  4,  0.0, true,  false, false },
        { ShortcutId::Deck1_HotCue6,         "d1_hc6",        "Deck 1", "Hot cue 6",                 mkKey(fKey(6)),        ActionId::HotCue,    0,  5,  0.0, true,  false, false },
        { ShortcutId::Deck1_HotCueClear1,    "d1_hcc1",       "Deck 1", "Clear hot cue 1",           mkKey(fKey(1), false, true), ActionId::HotCueClear, 0, 0, 0.0, true, false, false },
        { ShortcutId::Deck1_HotCueClear2,    "d1_hcc2",       "Deck 1", "Clear hot cue 2",           mkKey(fKey(2), false, true), ActionId::HotCueClear, 0, 1, 0.0, true, false, false },
        { ShortcutId::Deck1_HotCueClear3,    "d1_hcc3",       "Deck 1", "Clear hot cue 3",           mkKey(fKey(3), false, true), ActionId::HotCueClear, 0, 2, 0.0, true, false, false },
        { ShortcutId::Deck1_HotCueClear4,    "d1_hcc4",       "Deck 1", "Clear hot cue 4",           mkKey(fKey(4), false, true), ActionId::HotCueClear, 0, 3, 0.0, true, false, false },
        { ShortcutId::Deck1_HotCueClear5,    "d1_hcc5",       "Deck 1", "Clear hot cue 5",           mkKey(fKey(5), false, true), ActionId::HotCueClear, 0, 4, 0.0, true, false, false },
        { ShortcutId::Deck1_HotCueClear6,    "d1_hcc6",       "Deck 1", "Clear hot cue 6",           mkKey(fKey(6), false, true), ActionId::HotCueClear, 0, 5, 0.0, true, false, false },
        { ShortcutId::Deck1_LoopIn,          "d1_loop_in",    "Deck 1", "Loop in",                   mkKey('1'),            ActionId::LoopIn,    0,  0,  0.0, true,  false, false },
        { ShortcutId::Deck1_LoopOut,         "d1_loop_out",   "Deck 1", "Loop out",                  mkKey('2'),            ActionId::LoopOut,   0,  0,  0.0, true,  false, false },
        { ShortcutId::Deck1_Reloop,          "d1_reloop",     "Deck 1", "Reloop / exit loop",        mkKey('3'),            ActionId::Reloop,    0,  0,  0.0, true,  false, false },
        { ShortcutId::Deck1_LoopHalve,       "d1_loop_half",  "Deck 1", "Loop x1/2",                 mkKey('4'),            ActionId::LoopHalve, 0,  0,  0.0, true,  false, false },
        { ShortcutId::Deck1_LoopDouble,      "d1_loop_dbl",   "Deck 1", "Loop x2",                   mkKey('5'),            ActionId::LoopDouble,0,  0,  0.0, true,  false, false },
        { ShortcutId::Deck1_BeatJumpBack,    "d1_jump_back",  "Deck 1", "Beat jump back (4)",        mkKey('Q'),            ActionId::BeatJump,  0, -KeyboardController::kDefaultBeatJump, 0.0, true, false, false },
        { ShortcutId::Deck1_BeatJumpForward, "d1_jump_fwd",   "Deck 1", "Beat jump forward (4)",     mkKey('W'),            ActionId::BeatJump,  0,  KeyboardController::kDefaultBeatJump, 0.0, true, false, false },
        { ShortcutId::Deck1_NudgeSlower,     "d1_nudge_slow", "Deck 1", "Nudge slower (hold)",       mkKey('E'),            ActionId::Nudge,     0,  0, -1.0, true,  true,  false },
        { ShortcutId::Deck1_NudgeFaster,     "d1_nudge_fast", "Deck 1", "Nudge faster (hold)",       mkKey('R'),            ActionId::Nudge,     0,  0,  1.0, true,  true,  false },
        { ShortcutId::Deck1_LoadSelected,    "d1_load",       "Deck 1", "Load selected track",       mkKey('1', true),      ActionId::LoadSelected, 0, 0, 0.0, true, false, false },

        // ── Deck 2 ────────────────────────────────────────────────────────
        { ShortcutId::Deck2_PlayPause,       "d2_play",       "Deck 2", "Play / pause",              mkKey('J'),            ActionId::PlayPause, 1,  0,  0.0, true,  false, false },
        { ShortcutId::Deck2_Cue,             "d2_cue",        "Deck 2", "CUE (hold to preview)",     mkKey('K'),            ActionId::Cue,       1,  0,  0.0, true,  true,  false },
        { ShortcutId::Deck2_Sync,            "d2_sync",       "Deck 2", "Sync",                      mkKey('L'),            ActionId::Sync,      1,  0,  0.0, true,  false, false },
        { ShortcutId::Deck2_Headphones,      "d2_hp",         "Deck 2", "Headphones",                mkKey('H'),            ActionId::HeadphoneCue, 1, 0, 0.0, true, false, false },
        { ShortcutId::Deck2_HotCue1,         "d2_hc1",        "Deck 2", "Hot cue 1",                 mkKey(fKey(7)),        ActionId::HotCue,    1,  0,  0.0, true,  false, false },
        { ShortcutId::Deck2_HotCue2,         "d2_hc2",        "Deck 2", "Hot cue 2",                 mkKey(fKey(8)),        ActionId::HotCue,    1,  1,  0.0, true,  false, false },
        { ShortcutId::Deck2_HotCue3,         "d2_hc3",        "Deck 2", "Hot cue 3",                 mkKey(fKey(9)),        ActionId::HotCue,    1,  2,  0.0, true,  false, false },
        { ShortcutId::Deck2_HotCue4,         "d2_hc4",        "Deck 2", "Hot cue 4",                 mkKey(fKey(10)),       ActionId::HotCue,    1,  3,  0.0, true,  false, false },
        { ShortcutId::Deck2_HotCue5,         "d2_hc5",        "Deck 2", "Hot cue 5",                 mkKey(fKey(11)),       ActionId::HotCue,    1,  4,  0.0, true,  false, false },
        { ShortcutId::Deck2_HotCue6,         "d2_hc6",        "Deck 2", "Hot cue 6",                 mkKey(fKey(12)),       ActionId::HotCue,    1,  5,  0.0, true,  false, false },
        { ShortcutId::Deck2_HotCueClear1,    "d2_hcc1",       "Deck 2", "Clear hot cue 1",           mkKey(fKey(7),  false, true), ActionId::HotCueClear, 1, 0, 0.0, true, false, false },
        { ShortcutId::Deck2_HotCueClear2,    "d2_hcc2",       "Deck 2", "Clear hot cue 2",           mkKey(fKey(8),  false, true), ActionId::HotCueClear, 1, 1, 0.0, true, false, false },
        { ShortcutId::Deck2_HotCueClear3,    "d2_hcc3",       "Deck 2", "Clear hot cue 3",           mkKey(fKey(9),  false, true), ActionId::HotCueClear, 1, 2, 0.0, true, false, false },
        { ShortcutId::Deck2_HotCueClear4,    "d2_hcc4",       "Deck 2", "Clear hot cue 4",           mkKey(fKey(10), false, true), ActionId::HotCueClear, 1, 3, 0.0, true, false, false },
        { ShortcutId::Deck2_HotCueClear5,    "d2_hcc5",       "Deck 2", "Clear hot cue 5",           mkKey(fKey(11), false, true), ActionId::HotCueClear, 1, 4, 0.0, true, false, false },
        { ShortcutId::Deck2_HotCueClear6,    "d2_hcc6",       "Deck 2", "Clear hot cue 6",           mkKey(fKey(12), false, true), ActionId::HotCueClear, 1, 5, 0.0, true, false, false },
        { ShortcutId::Deck2_LoopIn,          "d2_loop_in",    "Deck 2", "Loop in",                   mkKey('6'),            ActionId::LoopIn,    1,  0,  0.0, true,  false, false },
        { ShortcutId::Deck2_LoopOut,         "d2_loop_out",   "Deck 2", "Loop out",                  mkKey('7'),            ActionId::LoopOut,   1,  0,  0.0, true,  false, false },
        { ShortcutId::Deck2_Reloop,          "d2_reloop",     "Deck 2", "Reloop / exit loop",        mkKey('8'),            ActionId::Reloop,    1,  0,  0.0, true,  false, false },
        { ShortcutId::Deck2_LoopHalve,       "d2_loop_half",  "Deck 2", "Loop x1/2",                 mkKey('9'),            ActionId::LoopHalve, 1,  0,  0.0, true,  false, false },
        { ShortcutId::Deck2_LoopDouble,      "d2_loop_dbl",   "Deck 2", "Loop x2",                   mkKey('0'),            ActionId::LoopDouble,1,  0,  0.0, true,  false, false },
        { ShortcutId::Deck2_BeatJumpBack,    "d2_jump_back",  "Deck 2", "Beat jump back (4)",        mkKey('U'),            ActionId::BeatJump,  1, -KeyboardController::kDefaultBeatJump, 0.0, true, false, false },
        { ShortcutId::Deck2_BeatJumpForward, "d2_jump_fwd",   "Deck 2", "Beat jump forward (4)",     mkKey('I'),            ActionId::BeatJump,  1,  KeyboardController::kDefaultBeatJump, 0.0, true, false, false },
        { ShortcutId::Deck2_NudgeSlower,     "d2_nudge_slow", "Deck 2", "Nudge slower (hold)",       mkKey('O'),            ActionId::Nudge,     1,  0, -1.0, true,  true,  false },
        { ShortcutId::Deck2_NudgeFaster,     "d2_nudge_fast", "Deck 2", "Nudge faster (hold)",       mkKey('P'),            ActionId::Nudge,     1,  0,  1.0, true,  true,  false },
        { ShortcutId::Deck2_LoadSelected,    "d2_load",       "Deck 2", "Load selected track",       mkKey('2', true),      ActionId::LoadSelected, 1, 0, 0.0, true, false, false },

        // ── Global ────────────────────────────────────────────────────────
        { ShortcutId::Global_ToggleLibrary,   "g_library",     "Global", "Open / close library",      mkKey(KeyboardController::kKeySpace),       ActionId::BrowseMove, -1, 0,  0.0, false, false, false },
        { ShortcutId::Global_BrowseUp,        "g_browse_up",   "Global", "Browse tracks up",          mkKey(KeyboardController::kKeyUp),          ActionId::BrowseMove, -1, 0, -1.0, false, false, true  },
        { ShortcutId::Global_BrowseDown,      "g_browse_down", "Global", "Browse tracks down",        mkKey(KeyboardController::kKeyDown),        ActionId::BrowseMove, -1, 0,  1.0, false, false, true  },
        { ShortcutId::Global_Search,          "g_search",      "Global", "Search library",            mkKey('F', true),                           ActionId::BrowseMove, -1, 0,  0.0, false, false, false },
        { ShortcutId::Global_CrossfaderLeft,  "g_xfade_left",  "Global", "Crossfader left",           mkKey(KeyboardController::kKeyLeft),        ActionId::Crossfader, -1, 0, -1.0, false, false, true  },
        { ShortcutId::Global_CrossfaderRight, "g_xfade_right", "Global", "Crossfader right",          mkKey(KeyboardController::kKeyRight),       ActionId::Crossfader, -1, 0,  1.0, false, false, true  },
        { ShortcutId::Global_RemoveTrack,     "g_remove",      "Global", "Remove selected track",     mkKey(KeyboardController::kKeyDelete),      ActionId::BrowseMove, -1, 0,  0.0, false, false, false },
        { ShortcutId::Global_ClosePanel,      "g_close",       "Global", "Close panel or dialog",     mkKey(KeyboardController::kKeyEscape),      ActionId::BrowseMove, -1, 0,  0.0, false, false, false },
        { ShortcutId::Global_OpenSettings,    "g_settings",    "Global", "Settings",                  mkKey(',', true),                           ActionId::BrowseMove, -1, 0,  0.0, false, false, false },
        { ShortcutId::Global_ShowShortcuts,   "g_shortcuts",   "Global", "Show all shortcuts",        mkKey('/', true),                           ActionId::BrowseMove, -1, 0,  0.0, false, false, false }
    }};
    return table;
}

juce::String keyCodeToName(int code)
{
    if (code >= KeyboardController::kKeyF1 && code < KeyboardController::kKeyF1 + 12)
        return "F" + juce::String(code - KeyboardController::kKeyF1 + 1);

    switch (code)
    {
        case KeyboardController::kKeySpace:  return "Space";
        case KeyboardController::kKeyEscape: return "Esc";
        case KeyboardController::kKeyDelete: return "Delete";
        case KeyboardController::kKeyUp:     return "Up";
        case KeyboardController::kKeyDown:   return "Down";
        case KeyboardController::kKeyLeft:   return "Left";
        case KeyboardController::kKeyRight:  return "Right";
        case 0:                              return "(Unbound)";
        default: break;
    }

    if (code >= 33 && code <= 126)
        return juce::String::charToString(static_cast<juce::juce_wchar>(code));

    return "Key(" + juce::String(code) + ")";
}

int keyNameToCode(const juce::String& name)
{
    if (name.isEmpty() || name == "(Unbound)")
        return 0;

    if (name.equalsIgnoreCase("Space"))  return KeyboardController::kKeySpace;
    if (name.equalsIgnoreCase("Esc"))    return KeyboardController::kKeyEscape;
    if (name.equalsIgnoreCase("Delete")) return KeyboardController::kKeyDelete;
    if (name.equalsIgnoreCase("Up"))     return KeyboardController::kKeyUp;
    if (name.equalsIgnoreCase("Down"))   return KeyboardController::kKeyDown;
    if (name.equalsIgnoreCase("Left"))   return KeyboardController::kKeyLeft;
    if (name.equalsIgnoreCase("Right"))  return KeyboardController::kKeyRight;

    if (name.startsWithIgnoreCase("F") && name.length() <= 3)
    {
        const int n = name.substring(1).getIntValue();
        if (n >= 1 && n <= 12)
            return KeyboardController::kKeyF1 + (n - 1);
    }

    if (name.length() == 1)
        return KeyBinding::normalizeKeyCode(static_cast<int>(name[0]));

    if (name.startsWithIgnoreCase("Key(") && name.endsWith(")"))
        return KeyBinding::normalizeKeyCode(name.substring(4, name.length() - 1).getIntValue());

    return 0;
}

} // namespace

//==============================================================================
// KeyBinding

juce::String KeyBinding::toDisplayString() const
{
    if (! isValid())
        return "Unbound";

    juce::StringArray parts;
#if JUCE_MAC
    if (ctrl) parts.add("Cmd");
#else
    if (ctrl) parts.add("Ctrl");
#endif
    if (alt)   parts.add("Alt");
    if (shift) parts.add("Shift");
    parts.add(keyCodeToName(keyCode));
    return parts.joinIntoString("+");
}

juce::String KeyBinding::toConfigString() const
{
    if (! isValid())
        return {};

    juce::StringArray parts;
    if (ctrl)  parts.add("ctrl");
    if (alt)   parts.add("alt");
    if (shift) parts.add("shift");
    parts.add(keyCodeToName(keyCode));
    return parts.joinIntoString("+");
}

KeyBinding KeyBinding::fromConfigString(const juce::String& str)
{
    KeyBinding out;
    if (str.trim().isEmpty())
        return out;

    const auto tokens = juce::StringArray::fromTokens(str.trim(), "+", "");
    for (int i = 0; i < tokens.size(); ++i)
    {
        const auto t = tokens[i].trim();
        if (i < tokens.size() - 1)
        {
            if (t.equalsIgnoreCase("ctrl") || t.equalsIgnoreCase("cmd"))
                out.ctrl = true;
            else if (t.equalsIgnoreCase("shift"))
                out.shift = true;
            else if (t.equalsIgnoreCase("alt"))
                out.alt = true;
        }
        else
        {
            out.keyCode = keyNameToCode(t);
        }
    }
    return out;
}

#if JUCE_MODULE_AVAILABLE_juce_gui_basics
KeyBinding KeyBinding::fromKeyPress(const juce::KeyPress& key)
{
    KeyBinding b;
    b.keyCode = normalizeKeyCode(key.getKeyCode());
    const auto mods = key.getModifiers();
    b.ctrl  = mods.isCommandDown() || mods.isCtrlDown();
    b.shift = mods.isShiftDown();
    b.alt   = mods.isAltDown();
    return b;
}
#endif

//==============================================================================
// KeyboardController

KeyboardController::KeyboardController()
{
    resetAllBindings();
}

const std::array<ShortcutMeta, KeyboardController::kNumShortcuts>& KeyboardController::getMetadataTable() noexcept
{
    return buildMetaTable();
}

const ShortcutMeta& KeyboardController::getMeta(ShortcutId id) noexcept
{
    const auto idx = static_cast<std::size_t>(id);
    const auto& table = buildMetaTable();
    return (idx < table.size()) ? table[idx] : table[0];
}

KeyBinding KeyboardController::getBinding(ShortcutId id) const noexcept
{
    const auto idx = static_cast<std::size_t>(id);
    return (idx < bindings.size()) ? bindings[idx] : KeyBinding {};
}

KeyBinding KeyboardController::getDefaultBinding(ShortcutId id) noexcept
{
    return getMeta(id).defaultKey;
}

juce::String KeyboardController::getDisplayKey(ShortcutId id) const
{
    return getBinding(id).toDisplayString();
}

juce::String KeyboardController::formatTooltip(ShortcutId id, const juce::String& baseText) const
{
    const juce::String label = baseText.isNotEmpty() ? baseText : juce::String(getMeta(id).description);
    const auto key = getBinding(id);
    if (! key.isValid())
        return label;
    return label + " (" + key.toDisplayString() + ")";
}

ShortcutId KeyboardController::findConflict(const KeyBinding& binding, ShortcutId excluding) const noexcept
{
    if (! binding.isValid())
        return ShortcutId::Count;

    for (std::size_t i = 0; i < bindings.size(); ++i)
    {
        const auto id = static_cast<ShortcutId>(i);
        if (id == excluding)
            continue;
        if (bindings[i] == binding)
            return id;
    }
    return ShortcutId::Count;
}

void KeyboardController::setBinding(ShortcutId id, const KeyBinding& binding)
{
    const auto idx = static_cast<std::size_t>(id);
    if (idx >= bindings.size())
        return;

    KeyBinding normalized = binding;
    normalized.keyCode = KeyBinding::normalizeKeyCode(normalized.keyCode);
    bindings[idx] = normalized;
    if (onBindingsChanged)
        onBindingsChanged();
}

void KeyboardController::swapBindings(ShortcutId a, ShortcutId b)
{
    const auto ia = static_cast<std::size_t>(a);
    const auto ib = static_cast<std::size_t>(b);
    if (ia >= bindings.size() || ib >= bindings.size() || ia == ib)
        return;

    std::swap(bindings[ia], bindings[ib]);
    if (onBindingsChanged)
        onBindingsChanged();
}

void KeyboardController::resetBinding(ShortcutId id)
{
    setBinding(id, getDefaultBinding(id));
}

void KeyboardController::resetAllBindings()
{
    const auto& table = buildMetaTable();
    for (std::size_t i = 0; i < table.size(); ++i)
        bindings[i] = table[i].defaultKey;

    if (onBindingsChanged)
        onBindingsChanged();
}

bool KeyboardController::isModified(ShortcutId id) const noexcept
{
    return getBinding(id) != getDefaultBinding(id);
}

ShortcutId KeyboardController::findShortcutForBinding(const KeyBinding& binding) const noexcept
{
    if (! binding.isValid())
        return ShortcutId::Count;

    for (std::size_t i = 0; i < bindings.size(); ++i)
        if (bindings[i] == binding)
            return static_cast<ShortcutId>(i);
    return ShortcutId::Count;
}

void KeyboardController::dispatchShortcut(const ShortcutMeta& meta, bool pressed)
{
    if (meta.isDeckAction)
    {
        if (onAction)
        {
            Action a;
            a.id      = meta.actionId;
            a.deck    = meta.deck;
            a.index   = meta.index;
            a.value   = meta.value;
            a.pressed = pressed;
            onAction(a);
        }
    }
    else if (pressed && onGlobalShortcut)
    {
        onGlobalShortcut(meta.id);
    }
}

bool KeyboardController::handleKeyDown(const KeyBinding& rawBinding,
                                       bool textFieldActive,
                                       bool dialogOpen)
{
    KeyBinding binding = rawBinding;
    binding.keyCode = KeyBinding::normalizeKeyCode(binding.keyCode);

    // Text fields: ignore everything except Esc and Ctrl/Cmd combinations.
    if (textFieldActive && binding.keyCode != kKeyEscape && ! binding.ctrl)
        return false;

    const ShortcutId id = findShortcutForBinding(binding);
    if (id == ShortcutId::Count)
        return false;

    const auto& meta = getMeta(id);

    // Pause deck shortcuts while a modal dialog is open (allow Esc to close).
    if (dialogOpen && meta.isDeckAction)
        return false;

    const bool isRepeat = (pressedKeyCodes.count(binding.keyCode) > 0);
    if (isRepeat && ! meta.allowRepeat)
        return true; // consumed, but ignore repeat for press/hold actions

    pressedKeyCodes.insert(binding.keyCode);

    if (meta.isHold && ! isRepeat)
        activeHeldShortcuts.push_back({ id, binding.keyCode });

    dispatchShortcut(meta, true);
    return true;
}

void KeyboardController::updateHeldStates(const std::function<bool(int keyCode)>& isKeyDown)
{
    // Clear pressedKeyCodes entries that are no longer down.
    for (auto it = pressedKeyCodes.begin(); it != pressedKeyCodes.end(); )
    {
        if (! isKeyDown(*it))
            it = pressedKeyCodes.erase(it);
        else
            ++it;
    }

    // Fire release events for held actions whose key was let go.
    for (auto it = activeHeldShortcuts.begin(); it != activeHeldShortcuts.end(); )
    {
        if (! isKeyDown(it->keyCode))
        {
            const auto id = it->id;
            it = activeHeldShortcuts.erase(it);
            dispatchShortcut(getMeta(id), false);
        }
        else
        {
            ++it;
        }
    }
}

void KeyboardController::handleKeyUp(int rawKeyCode)
{
    const int code = KeyBinding::normalizeKeyCode(rawKeyCode);
    pressedKeyCodes.erase(code);

    for (auto it = activeHeldShortcuts.begin(); it != activeHeldShortcuts.end(); )
    {
        if (it->keyCode == code)
        {
            const auto id = it->id;
            it = activeHeldShortcuts.erase(it);
            dispatchShortcut(getMeta(id), false);
        }
        else
        {
            ++it;
        }
    }
}

void KeyboardController::releaseAllHeld()
{
    pressedKeyCodes.clear();
    auto toRelease = std::move(activeHeldShortcuts);
    activeHeldShortcuts.clear();

    for (const auto& held : toRelease)
        dispatchShortcut(getMeta(held.id), false);
}

//==============================================================================
// Persistence

juce::File KeyboardController::getMappingsFile()
{
    return juce::File::getSpecialLocation(juce::File::userHomeDirectory)
        .getChildFile(".otodecks")
        .getChildFile("KeyMappings.xml");
}

std::unique_ptr<juce::XmlElement> KeyboardController::createOverridesXml() const
{
    auto root = std::make_unique<juce::XmlElement>("KeyMappings");
    root->setAttribute("version", 1);

    const auto& table = buildMetaTable();
    for (std::size_t i = 0; i < table.size(); ++i)
    {
        if (bindings[i] != table[i].defaultKey)
        {
            auto* child = root->createNewChildElement("Override");
            child->setAttribute("id", table[i].configKey);
            child->setAttribute("key", bindings[i].toConfigString());
        }
    }
    return root;
}

void KeyboardController::applyOverridesXml(const juce::XmlElement* xml)
{
    resetAllBindings();
    if (xml == nullptr || ! xml->hasTagName("KeyMappings"))
        return;

    const auto& table = buildMetaTable();
    for (auto* child : xml->getChildWithTagNameIterator("Override"))
    {
        const auto idStr  = child->getStringAttribute("id");
        const auto keyStr = child->getStringAttribute("key");
        for (std::size_t i = 0; i < table.size(); ++i)
        {
            if (idStr == table[i].configKey)
            {
                bindings[i] = KeyBinding::fromConfigString(keyStr);
                break;
            }
        }
    }

    if (onBindingsChanged)
        onBindingsChanged();
}

bool KeyboardController::saveToFile(const juce::File& file) const
{
    auto xml = createOverridesXml();
    return SafeFileWriter::writeFileSafely(file, xml->toString(juce::XmlElement::TextFormat{}));
}

bool KeyboardController::loadFromFile(const juce::File& file)
{
    resetAllBindings();
    if (! file.existsAsFile())
        return false;

    auto xml = juce::XmlDocument::parse(file);
    if (xml == nullptr || ! xml->hasTagName("KeyMappings"))
        return false;

    applyOverridesXml(xml.get());
    return true;
}

//==============================================================================
// JUCE KeyListener adapter

#if JUCE_MODULE_AVAILABLE_juce_gui_basics
bool KeyboardListenerAdapter::isTextEditorFocused()
{
    auto* focused = juce::Component::getCurrentlyFocusedComponent();
    return dynamic_cast<juce::TextEditor*>(focused) != nullptr;
}

bool KeyboardListenerAdapter::isModalDialogOpen()
{
    return juce::ModalComponentManager::getInstance()->getNumModalComponents() > 0;
}

bool KeyboardListenerAdapter::keyPressed(const juce::KeyPress& key, juce::Component*)
{
    return controller.handleKeyDown(KeyBinding::fromKeyPress(key),
                                    isTextEditorFocused(),
                                    isModalDialogOpen());
}

bool KeyboardListenerAdapter::keyStateChanged(bool, juce::Component*)
{
    controller.updateHeldStates([](int keyCode) {
        return juce::KeyPress::isKeyCurrentlyDown(keyCode)
            || (keyCode >= 'A' && keyCode <= 'Z'
                && juce::KeyPress::isKeyCurrentlyDown(keyCode + ('a' - 'A')));
    });
    return false;
}
#endif

} // namespace Control
