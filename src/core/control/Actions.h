#pragma once

#include <array>
#include <cstddef>

namespace Control
{

enum class ActionId
{
    PlayPause,
    Cue,
    HeadphoneCue,
    HotCue,
    HotCueClear,
    LoopIn,
    LoopOut,
    Reloop,
    LoopHalve,
    LoopDouble,
    LoopClear,
    AutoLoop,
    BeatJump,
    Nudge,
    Jog,
    Tempo,
    TempoReset,
    KeyLock,
    Sync,
    Master,
    Quantize,
    Volume,
    Trim,
    EqLow,
    EqMid,
    EqHigh,
    Filter,
    PadFx,
    BeatFxOn,
    BeatFxSelect,
    BeatFxWet,
    BeatFxDivision,
    ReleaseFx,
    LoadSelected,
    BrowseMove,
    Crossfader,
    MasterVolume,
    HeadphoneVolume,
    HeadphoneMix
};

enum class ActionType
{
    Press,
    Hold,
    Control,
    Relative
};

struct Action
{
    ActionId id;
    int      deck     = -1;    // 0 or 1, -1 = not deck-specific
    int      index    = 0;     // hot cue number, effect number, number of beats
    double   value    = 0.0;   // 0..1 for controls (or domain value), signed for jog/browse
    bool     pressed  = true;  // false = released
    bool     relative = false; // true = change by value
};

struct ActionInfo
{
    ActionId    id;
    const char* name;
    ActionType  type;
    double      minValue;
    double      maxValue;
    double      defaultValue;
};

inline constexpr std::array<ActionInfo, 39> kActionTable = {{
    { ActionId::PlayPause,       "Play / Pause",       ActionType::Press,    0.0, 1.0, 0.0 },
    { ActionId::Cue,             "Cue",                ActionType::Hold,     0.0, 1.0, 0.0 },
    { ActionId::HeadphoneCue,    "Headphone Cue",      ActionType::Press,    0.0, 1.0, 0.0 },
    { ActionId::HotCue,          "Hot Cue",            ActionType::Press,    0.0, 1.0, 0.0 },
    { ActionId::HotCueClear,     "Hot Cue Clear",      ActionType::Press,    0.0, 1.0, 0.0 },
    { ActionId::LoopIn,          "Loop In",            ActionType::Press,    0.0, 1.0, 0.0 },
    { ActionId::LoopOut,         "Loop Out",           ActionType::Press,    0.0, 1.0, 0.0 },
    { ActionId::Reloop,          "Reloop",             ActionType::Press,    0.0, 1.0, 0.0 },
    { ActionId::LoopHalve,       "Loop Halve",         ActionType::Press,    0.0, 1.0, 0.0 },
    { ActionId::LoopDouble,      "Loop Double",        ActionType::Press,    0.0, 1.0, 0.0 },
    { ActionId::LoopClear,       "Loop Clear",         ActionType::Press,    0.0, 1.0, 0.0 },
    { ActionId::AutoLoop,        "Auto Loop",          ActionType::Press,    0.0, 1.0, 0.0 },
    { ActionId::BeatJump,        "Beat Jump",          ActionType::Press,  -64.0, 64.0, 0.0 },
    { ActionId::Nudge,           "Nudge",              ActionType::Hold,    -1.0, 1.0, 0.0 },
    { ActionId::Jog,             "Jog Wheel",          ActionType::Relative,-1.0, 1.0, 0.0 },
    { ActionId::Tempo,           "Tempo",              ActionType::Control,  0.0, 1.0, 0.5 },
    { ActionId::TempoReset,      "Tempo Reset",        ActionType::Press,    0.0, 1.0, 0.0 },
    { ActionId::KeyLock,         "Key Lock",           ActionType::Press,    0.0, 1.0, 0.0 },
    { ActionId::Sync,            "Sync",               ActionType::Press,    0.0, 1.0, 0.0 },
    { ActionId::Master,          "Master",             ActionType::Press,    0.0, 1.0, 0.0 },
    { ActionId::Quantize,        "Quantize",           ActionType::Control,  0.0, 1.0, 0.0 },
    { ActionId::Volume,          "Channel Volume",     ActionType::Control,  0.0, 1.0, 1.0 },
    { ActionId::Trim,            "Trim",               ActionType::Control,  0.0, 1.0, 0.5 },
    { ActionId::EqLow,           "EQ Low",             ActionType::Control,  0.0, 1.0, 0.5 },
    { ActionId::EqMid,           "EQ Mid",             ActionType::Control,  0.0, 1.0, 0.5 },
    { ActionId::EqHigh,          "EQ High",            ActionType::Control,  0.0, 1.0, 0.5 },
    { ActionId::Filter,          "Filter",             ActionType::Control,  0.0, 1.0, 0.5 },
    { ActionId::PadFx,           "Pad FX",             ActionType::Hold,     0.0, 1.0, 0.0 },
    { ActionId::BeatFxOn,        "Beat FX On/Off",     ActionType::Press,    0.0, 1.0, 0.0 },
    { ActionId::BeatFxSelect,    "Beat FX Select",     ActionType::Control,  0.0, 1.0, 0.0 },
    { ActionId::BeatFxWet,       "Beat FX Wet",        ActionType::Control,  0.0, 1.0, 1.0 },
    { ActionId::BeatFxDivision,  "Beat FX Division",   ActionType::Control,  0.0, 1.0, 0.33 },
    { ActionId::ReleaseFx,       "Release FX",         ActionType::Hold,     0.0, 1.0, 0.0 },
    { ActionId::LoadSelected,    "Load Selected",      ActionType::Press,    0.0, 1.0, 0.0 },
    { ActionId::BrowseMove,      "Browse Move",        ActionType::Relative,-1.0, 1.0, 0.0 },
    { ActionId::Crossfader,      "Crossfader",         ActionType::Control,  0.0, 1.0, 0.5 },
    { ActionId::MasterVolume,    "Master Volume",      ActionType::Control,  0.0, 1.0, 1.0 },
    { ActionId::HeadphoneVolume, "Headphone Volume",   ActionType::Control,  0.0, 1.0, 1.0 },
    { ActionId::HeadphoneMix,    "Headphone Mix",      ActionType::Control,  0.0, 1.0, 0.0 }
}};

inline const ActionInfo& getActionInfo(ActionId id) noexcept
{
    for (const auto& info : kActionTable)
        if (info.id == id)
            return info;
    return kActionTable[0];
}

// Shared conversion helpers so mouse, MIDI and keyboard all use the exact
// same ranges for tempo, EQ, trim and filter.
inline constexpr double kManualTempoMin = 0.8;
inline constexpr double kManualTempoMax = 1.2;
inline constexpr double kEqMin          = 0.0;
inline constexpr double kEqMax          = 2.0;
inline constexpr double kTrimMinDb      = -12.0;
inline constexpr double kTrimMaxDb      = 12.0;
inline constexpr double kFilterMin      = -20000.0;
inline constexpr double kFilterMax      = 20000.0;

inline double normalizedToTempo(double norm) noexcept
{
    const double n = norm < 0.0 ? 0.0 : (norm > 1.0 ? 1.0 : norm);
    return kManualTempoMin + n * (kManualTempoMax - kManualTempoMin);
}

inline double tempoToNormalized(double ratio) noexcept
{
    const double r = ratio < kManualTempoMin ? kManualTempoMin : (ratio > kManualTempoMax ? kManualTempoMax : ratio);
    return (r - kManualTempoMin) / (kManualTempoMax - kManualTempoMin);
}

inline double normalizedToEq(double norm) noexcept
{
    const double n = norm < 0.0 ? 0.0 : (norm > 1.0 ? 1.0 : norm);
    return kEqMin + n * (kEqMax - kEqMin);
}

inline double eqToNormalized(double eq) noexcept
{
    const double v = eq < kEqMin ? kEqMin : (eq > kEqMax ? kEqMax : eq);
    return (v - kEqMin) / (kEqMax - kEqMin);
}

inline double normalizedToFilter(double norm) noexcept
{
    const double n = norm < 0.0 ? 0.0 : (norm > 1.0 ? 1.0 : norm);
    return kFilterMin + n * (kFilterMax - kFilterMin);
}

inline double filterToNormalized(double f) noexcept
{
    const double v = f < kFilterMin ? kFilterMin : (f > kFilterMax ? kFilterMax : f);
    return (v - kFilterMin) / (kFilterMax - kFilterMin);
}

inline double normalizedToTrimDb(double norm) noexcept
{
    const double n = norm < 0.0 ? 0.0 : (norm > 1.0 ? 1.0 : norm);
    return kTrimMinDb + n * (kTrimMaxDb - kTrimMinDb);
}

inline double normalizedToCrossfader(double norm) noexcept
{
    const double n = norm < 0.0 ? 0.0 : (norm > 1.0 ? 1.0 : norm);
    return n * 2.0 - 1.0;
}

inline double crossfaderToNormalized(double x) noexcept
{
    const double v = x < -1.0 ? -1.0 : (x > 1.0 ? 1.0 : x);
    return (v + 1.0) * 0.5;
}

} // namespace Control
