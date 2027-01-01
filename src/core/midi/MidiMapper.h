#pragma once

#include <JuceHeader.h>
#include <functional>
#include <map>
#include <memory>
#include <vector>

namespace Midi {

/**
 * Actions that can be triggered by a MIDI mapping.
 */
enum class MidiActionTarget
{
    None,
    Deck1_Play,
    Deck2_Play,
    Deck1_HeadphoneCue,
    Deck1_Cue,
    Deck2_HeadphoneCue,
    Deck2_Cue,
    // Unified Hot Cue actions (empty sets, filled jumps, Shift+pad clears)
    Deck1_HotCue_1,
    Deck1_HotCue_2,
    Deck1_HotCue_3,
    Deck1_HotCue_4,
    Deck1_HotCue_5,
    Deck1_HotCue_6,
    Deck2_HotCue_1,
    Deck2_HotCue_2,
    Deck2_HotCue_3,
    Deck2_HotCue_4,
    Deck2_HotCue_5,
    Deck2_HotCue_6,
    // Legacy separate Hot Cue Set / Jump actions (kept for existing mappings)
    Deck1_HotCueSet_1,
    Deck1_HotCueSet_2,
    Deck1_HotCueSet_3,
    Deck1_HotCueSet_4,
    Deck1_HotCueSet_5,
    Deck1_HotCueSet_6,
    Deck1_HotCueJump_1,
    Deck1_HotCueJump_2,
    Deck1_HotCueJump_3,
    Deck1_HotCueJump_4,
    Deck1_HotCueJump_5,
    Deck1_HotCueJump_6,
    Deck2_HotCueSet_1,
    Deck2_HotCueSet_2,
    Deck2_HotCueSet_3,
    Deck2_HotCueSet_4,
    Deck2_HotCueSet_5,
    Deck2_HotCueSet_6,
    Deck2_HotCueJump_1,
    Deck2_HotCueJump_2,
    Deck2_HotCueJump_3,
    Deck2_HotCueJump_4,
    Deck2_HotCueJump_5,
    Deck2_HotCueJump_6,
    Deck1_Volume,
    Deck2_Volume,
    Deck1_Filter,
    Deck2_Filter,
    Deck1_SpeedRel,
    Deck2_SpeedRel,
    Crossfader,
    Deck1_EqLow,
    Deck2_EqLow,
    Deck1_EqMid,
    Deck2_EqMid,
    Deck1_EqHigh,
    Deck2_EqHigh,
    Deck1_JogWheel,
    Deck2_JogWheel,
    Deck1_BeatFxOn,
    Deck2_BeatFxOn,
    Deck1_BeatFxWet,
    Deck2_BeatFxWet,
    Deck1_BeatFxSelect,
    Deck2_BeatFxSelect,
    Deck1_BeatFxDivision,
    Deck2_BeatFxDivision,
    Deck1_PadFx,
    Deck2_PadFx,
    Deck1_ReleaseFx,
    Deck2_ReleaseFx,
    Deck1_LoopIn,
    Deck2_LoopIn,
    Deck1_LoopOut,
    Deck2_LoopOut,
    Deck1_Reloop,
    Deck2_Reloop,
    Deck1_LoopHalve,
    Deck2_LoopHalve,
    Deck1_LoopDouble,
    Deck2_LoopDouble,
    Deck1_LoopClear,
    Deck2_LoopClear,
    Deck1_AutoLoop1,
    Deck1_AutoLoop2,
    Deck1_AutoLoop4,
    Deck1_AutoLoop8,
    Deck2_AutoLoop1,
    Deck2_AutoLoop2,
    Deck2_AutoLoop4,
    Deck2_AutoLoop8,
    Deck1_BeatJumpBack,
    Deck1_BeatJumpForward,
    Deck2_BeatJumpBack,
    Deck2_BeatJumpForward,
    Deck1_NudgeBack,
    Deck1_NudgeForward,
    Deck2_NudgeBack,
    Deck2_NudgeForward,
    Deck1_Sync,
    Deck2_Sync,
    Deck1_Master,
    Deck2_Master,
    Deck1_Quantize,
    Deck2_Quantize,
    BrowseUp,
    BrowseDown,
    Deck1_LoadSelected,
    Deck2_LoadSelected,
    MasterVolume,
    HeadphoneVolume,
    HeadphoneMix,
    Shift,
    Deck1_VuMeter,
    Deck2_VuMeter
};

/**
 * Input control mode for a MIDI mapping entry.
 */
enum class ControlMode
{
    Absolute = 0,
    Relative = 1
};

/**
 * Common relative rotary encoder encodings (H25).
 */
enum class EncoderType
{
    TwosComplement = 0, ///< 1,2,3... forward; 127,126,125... backward
    Offset64       = 1, ///< 65,66... forward; 63,62... backward
    SignBit        = 2  ///< 1,2... forward; 65,66... backward
};

/**
 * Single MIDI mapping entry (v2 format).
 */
struct MidiMappingEntry
{
    int              channel      = 0;                       ///< 0 means any channel, 1-16 specific
    int              messageType  = 0;                       ///< 0 = Note, 1 = CC
    int              number       = 0;                       ///< Note number or controller number (0-127)
    MidiActionTarget target       = MidiActionTarget::None;
    ControlMode      mode         = ControlMode::Absolute;
    EncoderType      encoder      = EncoderType::Offset64;
    bool             invert       = false;
    double           sensitivity  = 1.0;                     ///< multiplier (relative/jog speed)
    int              ticksPerTurn = 128;                     ///< encoder ticks per full revolution
    bool             pickup       = true;                    ///< soft takeover default on (H27)
    bool             shift        = false;                   ///< true if mapping requires Shift layer
    juce::String     unknownAction;                          ///< preserved raw action name if unknown
};

/**
 * Single MIDI output mapping entry for feedback.
 */
struct MidiOutputEntry
{
    MidiActionTarget target      = MidiActionTarget::None;
    int              channel     = 1;                        ///< 1-16; use 1 by default
    int              messageType = 0;                        ///< 0 = Note, 1 = CC
    int              number      = 0;                        ///< Note number or controller number
    int              onValue     = 127;                      ///< value to send when active
    int              offValue    = 0;                        ///< value to send when inactive
    juce::String     unknownAction;                          ///< preserved raw action name if unknown
};

/**
 * Soft-takeover state reported to UI so a marker can be drawn.
 */
struct PickupStatus
{
    bool   waiting      = false;
    double physicalNorm = 0.0;
    double targetNorm   = 0.0;
};

/**
 * MIDI input and output manager.
 */
class MidiMapper : public juce::MidiInputCallback
{
public:
    static constexpr double kJogSecondsPerTurn = 1.8; // 33 1/3 rpm record feel

    MidiMapper();
    ~MidiMapper() override;

    void setActionCallback(std::function<void(MidiActionTarget, int, bool)> cb);
    std::function<void(MidiActionTarget, int, bool)> getActionCallback() const noexcept;

    /// Extended callback receiving signed jog seconds delta when jog ticks are flushed.
    void setJogCallback(std::function<void(int deck, double deltaSeconds, bool shiftFast)> cb);

    /// Callback invoked whenever a mapping's soft-takeover waiting state changes.
    void setPickupCallback(std::function<void(MidiActionTarget, const PickupStatus&)> cb);

    void setLearnCallback(std::function<void(int channel, int messageType, int number, int value)> cb);
    void clearLearnCallback() noexcept;
    bool isLearning() const noexcept { return static_cast<bool>(learnCallback); }

    void setMappings(std::vector<MidiMappingEntry> newMappings);
    const std::vector<MidiMappingEntry>& getMappings() const noexcept;

    bool openDevice(const juce::String& identifier);
    void closeDevice();
    juce::String getActiveDeviceIdentifier() const noexcept;

    bool openOutputDevice(const juce::String& identifier);
    void closeOutputDevice();
    juce::String getActiveOutputDeviceIdentifier() const noexcept;

    void setOutputMappings(std::vector<MidiOutputEntry> newMappings);
    const std::vector<MidiOutputEntry>& getOutputMappings() const noexcept;

    void sendBoolFeedback(MidiActionTarget target, bool active);
    void sendValueFeedback(MidiActionTarget target, int value);
    void sendAllFeedbackOff();

    /// Release all currently held momentary/hold MIDI actions (e.g. on unplug).
    void releaseAllHeldActions();

    /// Notify soft takeover that a parameter changed externally (mouse/keyboard/bank).
    void notifyExternalControlValue(MidiActionTarget target, double normalizedValue);

    /// Reset all soft-takeover locks (e.g. after switching Shift layer or bank).
    void resetAllPickup();

    /// Query Shift layer state driven by a MIDI Shift button.
    bool isShiftHeld() const noexcept { return shiftHeld; }

    /// Flush coalesced jog wheel ticks accumulated since the last UI update.
    void flushPendingJog();

    /// Decode a signed tick delta from a raw CC value according to encoder type.
    static int decodeEncoderDelta(EncoderType type, int value) noexcept;

    /// Process a MIDI message synchronously on the UI thread (also used by unit tests).
    void handleMessageOnUiThread(const juce::MidiMessage& message);

    static bool isButtonAction(MidiActionTarget action);
    static bool isContinuousAction(MidiActionTarget action);
    static bool isMomentaryAction(MidiActionTarget action);
    static bool isJogAction(MidiActionTarget action);
    static bool isHotCueUnifiedAction(MidiActionTarget action);

    void handleIncomingMidiMessage(juce::MidiInput* source, const juce::MidiMessage& message) override;

private:
    struct PickupTrack
    {
        bool   armed        = false; // true once we need pickup matching
        bool   initialized  = false;
        double targetNorm   = 0.5;
        double lastPhysNorm = 0.0;
        bool   hasLastPhys  = false;
    };

    void handleAbsoluteControl(const MidiMappingEntry& mapping, int rawValue, int indexKey);
    void accumulateJog(const MidiMappingEntry& mapping, int rawValue);

    std::unique_ptr<juce::MidiInput> midiInput;
    std::unique_ptr<juce::MidiOutput> midiOutput;
    std::vector<MidiMappingEntry> mappings;
    std::vector<MidiOutputEntry> outputMappings;
    std::function<void(MidiActionTarget, int, bool)> actionCallback;
    std::function<void(int deck, double deltaSeconds, bool shiftFast)> jogCallback;
    std::function<void(MidiActionTarget, const PickupStatus&)> pickupCallback;
    std::function<void(int channel, int messageType, int number, int value)> learnCallback;

    bool shiftHeld = false;
    std::map<int, bool> heldActions; // keyed by mapping index
    std::map<int, PickupTrack> pickupTracks; // keyed by mapping index
    double pendingJogSeconds[2] = { 0.0, 0.0 };

    // Learn-mode CC hysteresis state (require >= 3 steps before completing learn).
    bool learnCcTracking = false;
    int  learnCcChannel  = -1;
    int  learnCcNumber   = -1;
    int  learnCcStartVal = 0;

    JUCE_DECLARE_WEAK_REFERENCEABLE(MidiMapper)
    juce::WeakReference<MidiMapper> weakSelf { this };
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MidiMapper)
};

inline bool isHotCueUnifiedAction(MidiActionTarget action)
{
    const int v = static_cast<int>(action);
    return (v >= static_cast<int>(MidiActionTarget::Deck1_HotCue_1)
            && v <= static_cast<int>(MidiActionTarget::Deck2_HotCue_6));
}

inline bool isJogAction(MidiActionTarget action)
{
    return action == MidiActionTarget::Deck1_JogWheel
        || action == MidiActionTarget::Deck2_JogWheel;
}

inline bool isMomentaryAction(MidiActionTarget action)
{
    return action == MidiActionTarget::Deck1_Cue
        || action == MidiActionTarget::Deck2_Cue
        || action == MidiActionTarget::Deck1_PadFx
        || action == MidiActionTarget::Deck2_PadFx
        || action == MidiActionTarget::Deck1_ReleaseFx
        || action == MidiActionTarget::Deck2_ReleaseFx
        || action == MidiActionTarget::Deck1_NudgeBack
        || action == MidiActionTarget::Deck1_NudgeForward
        || action == MidiActionTarget::Deck2_NudgeBack
        || action == MidiActionTarget::Deck2_NudgeForward
        || action == MidiActionTarget::Shift;
}

inline bool isContinuousAction(MidiActionTarget action)
{
    return action == MidiActionTarget::Deck1_Volume
        || action == MidiActionTarget::Deck2_Volume
        || action == MidiActionTarget::Deck1_Filter
        || action == MidiActionTarget::Deck2_Filter
        || action == MidiActionTarget::Deck1_SpeedRel
        || action == MidiActionTarget::Deck2_SpeedRel
        || action == MidiActionTarget::Crossfader
        || action == MidiActionTarget::Deck1_EqLow
        || action == MidiActionTarget::Deck2_EqLow
        || action == MidiActionTarget::Deck1_EqMid
        || action == MidiActionTarget::Deck2_EqMid
        || action == MidiActionTarget::Deck1_EqHigh
        || action == MidiActionTarget::Deck2_EqHigh
        || action == MidiActionTarget::Deck1_JogWheel
        || action == MidiActionTarget::Deck2_JogWheel
        || action == MidiActionTarget::Deck1_BeatFxWet
        || action == MidiActionTarget::Deck2_BeatFxWet
        || action == MidiActionTarget::Deck1_BeatFxSelect
        || action == MidiActionTarget::Deck2_BeatFxSelect
        || action == MidiActionTarget::Deck1_BeatFxDivision
        || action == MidiActionTarget::Deck2_BeatFxDivision
        || action == MidiActionTarget::MasterVolume
        || action == MidiActionTarget::HeadphoneVolume
        || action == MidiActionTarget::HeadphoneMix;
}

inline bool isButtonAction(MidiActionTarget action)
{
    return action != MidiActionTarget::None
        && action != MidiActionTarget::Deck1_VuMeter
        && action != MidiActionTarget::Deck2_VuMeter
        && ! isContinuousAction(action);
}

} // namespace Midi
