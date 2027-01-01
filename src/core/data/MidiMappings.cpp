#include "MidiMappings.h"
#include "SafeFileWriter.h"
#include <array>

namespace MidiMappings
{
    static constexpr const char* kRootTag          = "MidiMappings";
    static constexpr const char* kVersionAttr      = "version";
    static constexpr const char* kInputMappingsTag = "InputMappings";
    static constexpr const char* kOutputMappingsTag = "OutputMappings";
    static constexpr const char* kEntryTag         = "Entry";
    static constexpr const char* kDeviceAttr       = "device";
    static constexpr const char* kOutputDeviceAttr = "outputDevice";
    static constexpr const char* kChannelAttr      = "channel";
    static constexpr const char* kTypeAttr         = "type";
    static constexpr const char* kNumberAttr       = "number";
    static constexpr const char* kActionAttr       = "action";
    static constexpr const char* kOnValueAttr      = "onValue";
    static constexpr const char* kOffValueAttr     = "offValue";
    static constexpr const char* kModeAttr         = "mode";
    static constexpr const char* kEncoderAttr      = "encoder";
    static constexpr const char* kInvertAttr       = "invert";
    static constexpr const char* kSensitivityAttr  = "sensitivity";
    static constexpr const char* kTicksPerTurnAttr = "ticksPerTurn";
    static constexpr const char* kPickupAttr       = "pickup";
    static constexpr const char* kShiftAttr        = "shift";

    struct TargetInfo
    {
        Midi::MidiActionTarget target;
        const char*            xmlName;
        const char*            displayName;
        bool                   isOutputChoice;
    };

    static constexpr std::array<TargetInfo, 114> kTargetTable = {{
        { Midi::MidiActionTarget::None,                "None",                 "None",                           true  },
        { Midi::MidiActionTarget::Deck1_Play,          "Deck1_Play",           "Deck1 Play/Pause (BTN)",         true  },
        { Midi::MidiActionTarget::Deck2_Play,          "Deck2_Play",           "Deck2 Play/Pause (BTN)",         true  },
        { Midi::MidiActionTarget::Deck1_HeadphoneCue,  "Deck1_HeadphoneCue",   "Deck1 Headphone Cue (BTN)",      true  },
        { Midi::MidiActionTarget::Deck1_Cue,           "Deck1_Cue",            "Deck1 Cue - Hold Preview (BTN)", false },
        { Midi::MidiActionTarget::Deck2_HeadphoneCue,  "Deck2_HeadphoneCue",   "Deck2 Headphone Cue (BTN)",      true  },
        { Midi::MidiActionTarget::Deck2_Cue,           "Deck2_Cue",            "Deck2 Cue - Hold Preview (BTN)", false },

        { Midi::MidiActionTarget::Deck1_HotCue_1,      "Deck1_HotCue_1",       "Deck1 HotCue 1 (BTN)",           true  },
        { Midi::MidiActionTarget::Deck1_HotCue_2,      "Deck1_HotCue_2",       "Deck1 HotCue 2 (BTN)",           true  },
        { Midi::MidiActionTarget::Deck1_HotCue_3,      "Deck1_HotCue_3",       "Deck1 HotCue 3 (BTN)",           true  },
        { Midi::MidiActionTarget::Deck1_HotCue_4,      "Deck1_HotCue_4",       "Deck1 HotCue 4 (BTN)",           true  },
        { Midi::MidiActionTarget::Deck1_HotCue_5,      "Deck1_HotCue_5",       "Deck1 HotCue 5 (BTN)",           true  },
        { Midi::MidiActionTarget::Deck1_HotCue_6,      "Deck1_HotCue_6",       "Deck1 HotCue 6 (BTN)",           true  },
        { Midi::MidiActionTarget::Deck2_HotCue_1,      "Deck2_HotCue_1",       "Deck2 HotCue 1 (BTN)",           true  },
        { Midi::MidiActionTarget::Deck2_HotCue_2,      "Deck2_HotCue_2",       "Deck2 HotCue 2 (BTN)",           true  },
        { Midi::MidiActionTarget::Deck2_HotCue_3,      "Deck2_HotCue_3",       "Deck2 HotCue 3 (BTN)",           true  },
        { Midi::MidiActionTarget::Deck2_HotCue_4,      "Deck2_HotCue_4",       "Deck2 HotCue 4 (BTN)",           true  },
        { Midi::MidiActionTarget::Deck2_HotCue_5,      "Deck2_HotCue_5",       "Deck2 HotCue 5 (BTN)",           true  },
        { Midi::MidiActionTarget::Deck2_HotCue_6,      "Deck2_HotCue_6",       "Deck2 HotCue 6 (BTN)",           true  },

        { Midi::MidiActionTarget::Deck1_HotCueSet_1,   "Deck1_HotCueSet_1",    "Deck1 HotCue Set 1 (BTN)",       true  },
        { Midi::MidiActionTarget::Deck1_HotCueSet_2,   "Deck1_HotCueSet_2",    "Deck1 HotCue Set 2 (BTN)",       true  },
        { Midi::MidiActionTarget::Deck1_HotCueSet_3,   "Deck1_HotCueSet_3",    "Deck1 HotCue Set 3 (BTN)",       true  },
        { Midi::MidiActionTarget::Deck1_HotCueSet_4,   "Deck1_HotCueSet_4",    "Deck1 HotCue Set 4 (BTN)",       true  },
        { Midi::MidiActionTarget::Deck1_HotCueSet_5,   "Deck1_HotCueSet_5",    "Deck1 HotCue Set 5 (BTN)",       true  },
        { Midi::MidiActionTarget::Deck1_HotCueSet_6,   "Deck1_HotCueSet_6",    "Deck1 HotCue Set 6 (BTN)",       true  },
        { Midi::MidiActionTarget::Deck1_HotCueJump_1,  "Deck1_HotCueJump_1",   "Deck1 HotCue Jump 1 (BTN)",      true  },
        { Midi::MidiActionTarget::Deck1_HotCueJump_2,  "Deck1_HotCueJump_2",   "Deck1 HotCue Jump 2 (BTN)",      true  },
        { Midi::MidiActionTarget::Deck1_HotCueJump_3,  "Deck1_HotCueJump_3",   "Deck1 HotCue Jump 3 (BTN)",      true  },
        { Midi::MidiActionTarget::Deck1_HotCueJump_4,  "Deck1_HotCueJump_4",   "Deck1 HotCue Jump 4 (BTN)",      true  },
        { Midi::MidiActionTarget::Deck1_HotCueJump_5,  "Deck1_HotCueJump_5",   "Deck1 HotCue Jump 5 (BTN)",      true  },
        { Midi::MidiActionTarget::Deck1_HotCueJump_6,  "Deck1_HotCueJump_6",   "Deck1 HotCue Jump 6 (BTN)",      true  },
        { Midi::MidiActionTarget::Deck2_HotCueSet_1,   "Deck2_HotCueSet_1",    "Deck2 HotCue Set 1 (BTN)",       true  },
        { Midi::MidiActionTarget::Deck2_HotCueSet_2,   "Deck2_HotCueSet_2",    "Deck2 HotCue Set 2 (BTN)",       true  },
        { Midi::MidiActionTarget::Deck2_HotCueSet_3,   "Deck2_HotCueSet_3",    "Deck2 HotCue Set 3 (BTN)",       true  },
        { Midi::MidiActionTarget::Deck2_HotCueSet_4,   "Deck2_HotCueSet_4",    "Deck2 HotCue Set 4 (BTN)",       true  },
        { Midi::MidiActionTarget::Deck2_HotCueSet_5,   "Deck2_HotCueSet_5",    "Deck2 HotCue Set 5 (BTN)",       true  },
        { Midi::MidiActionTarget::Deck2_HotCueSet_6,   "Deck2_HotCueSet_6",    "Deck2 HotCue Set 6 (BTN)",       true  },
        { Midi::MidiActionTarget::Deck2_HotCueJump_1,  "Deck2_HotCueJump_1",   "Deck2 HotCue Jump 1 (BTN)",      true  },
        { Midi::MidiActionTarget::Deck2_HotCueJump_2,  "Deck2_HotCueJump_2",   "Deck2 HotCue Jump 2 (BTN)",      true  },
        { Midi::MidiActionTarget::Deck2_HotCueJump_3,  "Deck2_HotCueJump_3",   "Deck2 HotCue Jump 3 (BTN)",      true  },
        { Midi::MidiActionTarget::Deck2_HotCueJump_4,  "Deck2_HotCueJump_4",   "Deck2 HotCue Jump 4 (BTN)",      true  },
        { Midi::MidiActionTarget::Deck2_HotCueJump_5,  "Deck2_HotCueJump_5",   "Deck2 HotCue Jump 5 (BTN)",      true  },
        { Midi::MidiActionTarget::Deck2_HotCueJump_6,  "Deck2_HotCueJump_6",   "Deck2 HotCue Jump 6 (BTN)",      true  },

        { Midi::MidiActionTarget::Deck1_Volume,        "Deck1_Volume",         "Deck1 Volume (KNOB)",            false },
        { Midi::MidiActionTarget::Deck2_Volume,        "Deck2_Volume",         "Deck2 Volume (KNOB)",            false },
        { Midi::MidiActionTarget::Deck1_Filter,        "Deck1_Filter",         "Deck1 Filter (KNOB)",            false },
        { Midi::MidiActionTarget::Deck2_Filter,        "Deck2_Filter",         "Deck2 Filter (KNOB)",            false },
        { Midi::MidiActionTarget::Deck1_SpeedRel,      "Deck1_SpeedRel",       "Deck1 Speed (KNOB)",             false },
        { Midi::MidiActionTarget::Deck2_SpeedRel,      "Deck2_SpeedRel",       "Deck2 Speed (KNOB)",             false },
        { Midi::MidiActionTarget::Crossfader,          "Crossfader",           "Crossfader (KNOB)",              false },
        { Midi::MidiActionTarget::Deck1_EqLow,         "Deck1_EqLow",          "Deck1 EQ Low (KNOB)",            false },
        { Midi::MidiActionTarget::Deck2_EqLow,         "Deck2_EqLow",          "Deck2 EQ Low (KNOB)",            false },
        { Midi::MidiActionTarget::Deck1_EqMid,         "Deck1_EqMid",          "Deck1 EQ Mid (KNOB)",            false },
        { Midi::MidiActionTarget::Deck2_EqMid,         "Deck2_EqMid",          "Deck2 EQ Mid (KNOB)",            false },
        { Midi::MidiActionTarget::Deck1_EqHigh,        "Deck1_EqHigh",         "Deck1 EQ High (KNOB)",           false },
        { Midi::MidiActionTarget::Deck2_EqHigh,        "Deck2_EqHigh",         "Deck2 EQ High (KNOB)",           false },
        { Midi::MidiActionTarget::Deck1_JogWheel,      "Deck1_JogWheel",       "Deck1 Jog Wheel (ENC)",          false },
        { Midi::MidiActionTarget::Deck2_JogWheel,      "Deck2_JogWheel",       "Deck2 Jog Wheel (ENC)",          false },
        { Midi::MidiActionTarget::Deck1_BeatFxOn,      "Deck1_BeatFxOn",       "Deck1 Beat FX On/Off (BTN)",     true  },
        { Midi::MidiActionTarget::Deck2_BeatFxOn,      "Deck2_BeatFxOn",       "Deck2 Beat FX On/Off (BTN)",     true  },
        { Midi::MidiActionTarget::Deck1_BeatFxWet,     "Deck1_BeatFxWet",      "Deck1 Beat FX Wet (KNOB)",       false },
        { Midi::MidiActionTarget::Deck2_BeatFxWet,     "Deck2_BeatFxWet",      "Deck2 Beat FX Wet (KNOB)",       false },
        { Midi::MidiActionTarget::Deck1_BeatFxSelect,  "Deck1_BeatFxSelect",   "Deck1 Beat FX Select (KNOB)",    false },
        { Midi::MidiActionTarget::Deck2_BeatFxSelect,  "Deck2_BeatFxSelect",   "Deck2 Beat FX Select (KNOB)",    false },
        { Midi::MidiActionTarget::Deck1_BeatFxDivision,"Deck1_BeatFxDivision", "Deck1 Beat FX Division (KNOB)",  false },
        { Midi::MidiActionTarget::Deck2_BeatFxDivision,"Deck2_BeatFxDivision", "Deck2 Beat FX Division (KNOB)",  false },
        { Midi::MidiActionTarget::Deck1_PadFx,         "Deck1_PadFx",          "Deck1 Pad FX (HOLD)",            false },
        { Midi::MidiActionTarget::Deck2_PadFx,         "Deck2_PadFx",          "Deck2 Pad FX (HOLD)",            false },
        { Midi::MidiActionTarget::Deck1_ReleaseFx,     "Deck1_ReleaseFx",      "Deck1 Release FX (HOLD)",        false },
        { Midi::MidiActionTarget::Deck2_ReleaseFx,     "Deck2_ReleaseFx",      "Deck2 Release FX (HOLD)",        false },
        { Midi::MidiActionTarget::Deck1_LoopIn,        "Deck1_LoopIn",         "Deck1 Loop In (BTN)",            false },
        { Midi::MidiActionTarget::Deck2_LoopIn,        "Deck2_LoopIn",         "Deck2 Loop In (BTN)",            false },
        { Midi::MidiActionTarget::Deck1_LoopOut,       "Deck1_LoopOut",        "Deck1 Loop Out (BTN)",           false },
        { Midi::MidiActionTarget::Deck2_LoopOut,       "Deck2_LoopOut",        "Deck2 Loop Out (BTN)",           false },
        { Midi::MidiActionTarget::Deck1_Reloop,        "Deck1_Reloop",         "Deck1 Reloop (BTN)",             true  },
        { Midi::MidiActionTarget::Deck2_Reloop,        "Deck2_Reloop",         "Deck2 Reloop (BTN)",             true  },
        { Midi::MidiActionTarget::Deck1_LoopHalve,     "Deck1_LoopHalve",      "Deck1 Loop x1/2 (BTN)",          false },
        { Midi::MidiActionTarget::Deck2_LoopHalve,     "Deck2_LoopHalve",      "Deck2 Loop x1/2 (BTN)",          false },
        { Midi::MidiActionTarget::Deck1_LoopDouble,    "Deck1_LoopDouble",     "Deck1 Loop x2 (BTN)",            false },
        { Midi::MidiActionTarget::Deck2_LoopDouble,    "Deck2_LoopDouble",     "Deck2 Loop x2 (BTN)",            false },
        { Midi::MidiActionTarget::Deck1_LoopClear,     "Deck1_LoopClear",      "Deck1 Loop Clear (BTN)",         false },
        { Midi::MidiActionTarget::Deck2_LoopClear,     "Deck2_LoopClear",      "Deck2 Loop Clear (BTN)",         false },
        { Midi::MidiActionTarget::Deck1_AutoLoop1,     "Deck1_AutoLoop1",      "Deck1 Auto Loop 1 (BTN)",        false },
        { Midi::MidiActionTarget::Deck1_AutoLoop2,     "Deck1_AutoLoop2",      "Deck1 Auto Loop 2 (BTN)",        false },
        { Midi::MidiActionTarget::Deck1_AutoLoop4,     "Deck1_AutoLoop4",      "Deck1 Auto Loop 4 (BTN)",        false },
        { Midi::MidiActionTarget::Deck1_AutoLoop8,     "Deck1_AutoLoop8",      "Deck1 Auto Loop 8 (BTN)",        false },
        { Midi::MidiActionTarget::Deck2_AutoLoop1,     "Deck2_AutoLoop1",      "Deck2 Auto Loop 1 (BTN)",        false },
        { Midi::MidiActionTarget::Deck2_AutoLoop2,     "Deck2_AutoLoop2",      "Deck2 Auto Loop 2 (BTN)",        false },
        { Midi::MidiActionTarget::Deck2_AutoLoop4,     "Deck2_AutoLoop4",      "Deck2 Auto Loop 4 (BTN)",        false },
        { Midi::MidiActionTarget::Deck2_AutoLoop8,     "Deck2_AutoLoop8",      "Deck2 Auto Loop 8 (BTN)",        false },
        { Midi::MidiActionTarget::Deck1_BeatJumpBack,  "Deck1_BeatJumpBack",   "Deck1 Beat Jump - (BTN)",        false },
        { Midi::MidiActionTarget::Deck1_BeatJumpForward,"Deck1_BeatJumpForward","Deck1 Beat Jump + (BTN)",       false },
        { Midi::MidiActionTarget::Deck2_BeatJumpBack,  "Deck2_BeatJumpBack",   "Deck2 Beat Jump - (BTN)",        false },
        { Midi::MidiActionTarget::Deck2_BeatJumpForward,"Deck2_BeatJumpForward","Deck2 Beat Jump + (BTN)",       false },
        { Midi::MidiActionTarget::Deck1_NudgeBack,     "Deck1_NudgeBack",      "Deck1 Nudge - (HOLD)",           false },
        { Midi::MidiActionTarget::Deck1_NudgeForward,  "Deck1_NudgeForward",   "Deck1 Nudge + (HOLD)",           false },
        { Midi::MidiActionTarget::Deck2_NudgeBack,     "Deck2_NudgeBack",      "Deck2 Nudge - (HOLD)",           false },
        { Midi::MidiActionTarget::Deck2_NudgeForward,  "Deck2_NudgeForward",   "Deck2 Nudge + (HOLD)",           false },
        { Midi::MidiActionTarget::Deck1_Sync,          "Deck1_Sync",           "Deck1 Sync (BTN)",               true  },
        { Midi::MidiActionTarget::Deck2_Sync,          "Deck2_Sync",           "Deck2 Sync (BTN)",               true  },
        { Midi::MidiActionTarget::Deck1_Master,        "Deck1_Master",         "Deck1 Master (BTN)",             true  },
        { Midi::MidiActionTarget::Deck2_Master,        "Deck2_Master",         "Deck2 Master (BTN)",             true  },
        { Midi::MidiActionTarget::Deck1_Quantize,      "Deck1_Quantize",       "Deck1 Quantize On/Off (BTN)",    false },
        { Midi::MidiActionTarget::Deck2_Quantize,      "Deck2_Quantize",       "Deck2 Quantize On/Off (BTN)",    false },
        { Midi::MidiActionTarget::BrowseUp,            "BrowseUp",             "Browse Up (BTN)",                false },
        { Midi::MidiActionTarget::BrowseDown,          "BrowseDown",           "Browse Down (BTN)",              false },
        { Midi::MidiActionTarget::Deck1_LoadSelected,  "Deck1_LoadSelected",   "Deck1 Load Selected (BTN)",      false },
        { Midi::MidiActionTarget::Deck2_LoadSelected,  "Deck2_LoadSelected",   "Deck2 Load Selected (BTN)",      false },
        { Midi::MidiActionTarget::MasterVolume,        "MasterVolume",         "Master Volume (KNOB)",           false },
        { Midi::MidiActionTarget::HeadphoneVolume,     "HeadphoneVolume",      "Headphone Volume (KNOB)",        false },
        { Midi::MidiActionTarget::HeadphoneMix,        "HeadphoneMix",         "Headphone Mix (KNOB)",           false },
        { Midi::MidiActionTarget::Shift,               "Shift",                "Shift Layer (HOLD)",             false },
        { Midi::MidiActionTarget::Deck1_VuMeter,       "Deck1_VuMeter",        "Deck1 VU Meter (CC)",            true  },
        { Midi::MidiActionTarget::Deck2_VuMeter,       "Deck2_VuMeter",        "Deck2 VU Meter (CC)",            true  },
    }};

    static bool isValidInputEntry(int channel, int messageType, int number) noexcept
    {
        return channel >= 0 && channel <= 16
            && (messageType == 0 || messageType == 1)
            && number >= 0 && number <= 127;
    }

    static bool isValidOutputEntry(int channel, int messageType, int number) noexcept
    {
        return channel >= 1 && channel <= 16
            && (messageType == 0 || messageType == 1)
            && number >= 0 && number <= 127;
    }

    static void backupV1IfNeeded(const juce::File& targetFile, const juce::XmlElement* existingRoot)
    {
        if (existingRoot == nullptr || ! targetFile.existsAsFile())
            return;

        const int ver = existingRoot->getIntAttribute(kVersionAttr, 1);
        if (ver < kCurrentVersion)
        {
            auto backupFile = targetFile.getSiblingFile("MidiMappings.v1.xml");
            if (! backupFile.existsAsFile())
                targetFile.copyFileTo(backupFile);
        }
    }

    static juce::String modeToString(Midi::ControlMode mode)
    {
        return mode == Midi::ControlMode::Relative ? "relative" : "absolute";
    }

    static Midi::ControlMode stringToMode(const juce::String& s)
    {
        return s.equalsIgnoreCase("relative") ? Midi::ControlMode::Relative : Midi::ControlMode::Absolute;
    }

    static juce::String encoderToString(Midi::EncoderType e)
    {
        switch (e)
        {
            case Midi::EncoderType::TwosComplement: return "twos_complement";
            case Midi::EncoderType::Offset64:       return "offset64";
            case Midi::EncoderType::SignBit:        return "sign_bit";
        }
        return "offset64";
    }

    static Midi::EncoderType stringToEncoder(const juce::String& s)
    {
        if (s.equalsIgnoreCase("twos_complement")) return Midi::EncoderType::TwosComplement;
        if (s.equalsIgnoreCase("sign_bit"))        return Midi::EncoderType::SignBit;
        return Midi::EncoderType::Offset64;
    }

    juce::File getMappingsFile()
    {
        return juce::File::getSpecialLocation(juce::File::userHomeDirectory)
            .getChildFile(".otodecks/MidiMappings.xml");
    }

    juce::String actionToString(Midi::MidiActionTarget action)
    {
        for (const auto& info : kTargetTable)
            if (info.target == action)
                return info.xmlName;
        return "None";
    }

    Midi::MidiActionTarget stringToAction(const juce::String& actionString)
    {
        // M18: Translate legacy CueMon names to HeadphoneCue.
        if (actionString == "Deck1_CueMon") return Midi::MidiActionTarget::Deck1_HeadphoneCue;
        if (actionString == "Deck2_CueMon") return Midi::MidiActionTarget::Deck2_HeadphoneCue;

        for (const auto& info : kTargetTable)
            if (actionString == info.xmlName)
                return info.target;
        return Midi::MidiActionTarget::None;
    }

    juce::String getDisplayName(Midi::MidiActionTarget action)
    {
        for (const auto& info : kTargetTable)
            if (info.target == action)
                return info.displayName;
        return "None";
    }

    std::vector<std::pair<Midi::MidiActionTarget, juce::String>> getAllInputChoices()
    {
        std::vector<std::pair<Midi::MidiActionTarget, juce::String>> choices;
        for (const auto& info : kTargetTable)
        {
            if (info.target == Midi::MidiActionTarget::Deck1_VuMeter
                || info.target == Midi::MidiActionTarget::Deck2_VuMeter)
                continue;
            choices.emplace_back(info.target, info.displayName);
        }
        return choices;
    }

    std::vector<std::pair<Midi::MidiActionTarget, juce::String>> getAllOutputChoices()
    {
        std::vector<std::pair<Midi::MidiActionTarget, juce::String>> choices;
        for (const auto& info : kTargetTable)
        {
            if (info.isOutputChoice)
                choices.emplace_back(info.target, info.displayName);
        }
        return choices;
    }

    bool saveOutputMappings(const std::vector<Midi::MidiOutputEntry>& entries,
                            const juce::String& outputDeviceId)
    {
        return saveOutputMappings(entries, outputDeviceId, getMappingsFile());
    }

    bool saveOutputMappings(const std::vector<Midi::MidiOutputEntry>& entries,
                            const juce::String& outputDeviceId,
                            const juce::File& targetFile)
    {
        targetFile.getParentDirectory().createDirectory();
        std::unique_ptr<juce::XmlElement> root;

        if (targetFile.existsAsFile())
        {
            root = juce::XmlDocument::parse(targetFile);
            backupV1IfNeeded(targetFile, root.get());
        }

        if (root == nullptr || ! root->hasTagName(kRootTag))
            root = std::make_unique<juce::XmlElement>(kRootTag);

        root->setAttribute(kVersionAttr, kCurrentVersion);
        root->setAttribute(kOutputDeviceAttr, outputDeviceId);

        if (root->getChildByName(kInputMappingsTag) == nullptr)
            root->addChildElement(new juce::XmlElement(kInputMappingsTag));

        auto* outputSection = root->getChildByName(kOutputMappingsTag);
        if (outputSection != nullptr)
            outputSection->deleteAllChildElements();
        else
        {
            outputSection = new juce::XmlElement(kOutputMappingsTag);
            root->addChildElement(outputSection);
        }

        for (const auto& entry : entries)
        {
            auto* child = new juce::XmlElement(kEntryTag);
            child->setAttribute(kChannelAttr, entry.channel);
            child->setAttribute(kTypeAttr, entry.messageType);
            child->setAttribute(kNumberAttr, entry.number);
            const juce::String actionName = (entry.target == Midi::MidiActionTarget::None && entry.unknownAction.isNotEmpty())
                ? entry.unknownAction
                : actionToString(entry.target);
            child->setAttribute(kActionAttr, actionName);
            child->setAttribute(kOnValueAttr, entry.onValue);
            child->setAttribute(kOffValueAttr, entry.offValue);
            outputSection->addChildElement(child);
        }

        return SafeFileWriter::writeFileSafely(targetFile, root->toString(juce::XmlElement::TextFormat{}));
    }

    std::vector<Midi::MidiOutputEntry> loadOutputMappings(juce::String& outOutputDeviceId,
                                                          int* outSkippedCount)
    {
        return loadOutputMappingsFromFile(getMappingsFile(), outOutputDeviceId, outSkippedCount);
    }

    std::vector<Midi::MidiOutputEntry> loadOutputMappingsFromFile(const juce::File& file,
                                                                 juce::String& outOutputDeviceId,
                                                                 int* outSkippedCount)
    {
        std::vector<Midi::MidiOutputEntry> result;
        outOutputDeviceId.clear();
        int skipped = 0;

        if (! file.existsAsFile())
        {
            if (outSkippedCount) *outSkippedCount = 0;
            return result;
        }

        auto root = juce::XmlDocument::parse(file);
        if (root == nullptr || ! root->hasTagName(kRootTag))
        {
            if (outSkippedCount) *outSkippedCount = 0;
            return result;
        }

        outOutputDeviceId = root->getStringAttribute(kOutputDeviceAttr, {});
        auto* outputSection = root->getChildByName(kOutputMappingsTag);
        if (outputSection == nullptr)
        {
            if (outSkippedCount) *outSkippedCount = 0;
            return result;
        }

        for (auto* child = outputSection->getFirstChildElement(); child != nullptr; child = child->getNextElement())
        {
            if (! child->hasTagName(kEntryTag))
                continue;

            const int channel     = static_cast<int>(child->getDoubleAttribute(kChannelAttr, -1.0));
            const int messageType = static_cast<int>(child->getDoubleAttribute(kTypeAttr, -1.0));
            const int number      = static_cast<int>(child->getDoubleAttribute(kNumberAttr, -1.0));

            if (! isValidOutputEntry(channel, messageType, number))
            {
                ++skipped;
                continue;
            }

            Midi::MidiOutputEntry entry;
            entry.channel     = channel;
            entry.messageType = messageType;
            entry.number      = number;
            const juce::String actionStr = child->getStringAttribute(kActionAttr, "None");
            entry.target      = stringToAction(actionStr);
            if (entry.target == Midi::MidiActionTarget::None && actionStr != "None" && actionStr.isNotEmpty())
                entry.unknownAction = actionStr;
            entry.onValue     = juce::jlimit(0, 127, static_cast<int>(child->getDoubleAttribute(kOnValueAttr, 127.0)));
            entry.offValue    = juce::jlimit(0, 127, static_cast<int>(child->getDoubleAttribute(kOffValueAttr, 0.0)));
            result.push_back(entry);
        }

        if (outSkippedCount) *outSkippedCount = skipped;
        return result;
    }

    bool saveMappings(const std::vector<Midi::MidiMappingEntry>& entries,
                      const juce::String& deviceId)
    {
        return saveMappings(entries, deviceId, getMappingsFile());
    }

    bool saveMappings(const std::vector<Midi::MidiMappingEntry>& entries,
                      const juce::String& deviceId,
                      const juce::File& targetFile)
    {
        targetFile.getParentDirectory().createDirectory();
        std::unique_ptr<juce::XmlElement> root;

        if (targetFile.existsAsFile())
        {
            root = juce::XmlDocument::parse(targetFile);
            backupV1IfNeeded(targetFile, root.get());
        }

        if (root == nullptr || ! root->hasTagName(kRootTag))
            root = std::make_unique<juce::XmlElement>(kRootTag);

        root->setAttribute(kVersionAttr, kCurrentVersion);
        root->setAttribute(kDeviceAttr, deviceId);

        if (root->getChildByName(kOutputMappingsTag) == nullptr)
            root->addChildElement(new juce::XmlElement(kOutputMappingsTag));

        auto* inputSection = root->getChildByName(kInputMappingsTag);
        if (inputSection != nullptr)
            inputSection->deleteAllChildElements();
        else
        {
            inputSection = new juce::XmlElement(kInputMappingsTag);
            root->addChildElement(inputSection);
        }

        for (const auto& entry : entries)
        {
            auto* child = new juce::XmlElement(kEntryTag);
            child->setAttribute(kChannelAttr, entry.channel);
            child->setAttribute(kTypeAttr, entry.messageType);
            child->setAttribute(kNumberAttr, entry.number);
            const juce::String actionName = (entry.target == Midi::MidiActionTarget::None && entry.unknownAction.isNotEmpty())
                ? entry.unknownAction
                : actionToString(entry.target);
            child->setAttribute(kActionAttr, actionName);

            // Optional v2 fields
            if (entry.mode != Midi::ControlMode::Absolute)
                child->setAttribute(kModeAttr, modeToString(entry.mode));
            if (entry.encoder != Midi::EncoderType::Offset64)
                child->setAttribute(kEncoderAttr, encoderToString(entry.encoder));
            if (entry.invert)
                child->setAttribute(kInvertAttr, true);
            if (entry.sensitivity != 1.0)
                child->setAttribute(kSensitivityAttr, entry.sensitivity);
            if (entry.ticksPerTurn != 128)
                child->setAttribute(kTicksPerTurnAttr, entry.ticksPerTurn);
            if (! entry.pickup)
                child->setAttribute(kPickupAttr, false);
            if (entry.shift)
                child->setAttribute(kShiftAttr, true);

            inputSection->addChildElement(child);
        }

        return SafeFileWriter::writeFileSafely(targetFile, root->toString(juce::XmlElement::TextFormat{}));
    }

    static std::vector<Midi::MidiMappingEntry> getDefaultMappings()
    {
        std::vector<Midi::MidiMappingEntry> defaults;
        for (int i = 0; i < 6; ++i)
            defaults.push_back({ 0, 0, 36 + i, static_cast<Midi::MidiActionTarget>(static_cast<int>(Midi::MidiActionTarget::Deck1_HotCue_1) + i) });
        for (int i = 0; i < 6; ++i)
            defaults.push_back({ 0, 0, 48 + i, static_cast<Midi::MidiActionTarget>(static_cast<int>(Midi::MidiActionTarget::Deck2_HotCue_1) + i) });
        defaults.push_back({ 0, 1, 7, Midi::MidiActionTarget::Deck1_Volume });
        defaults.push_back({ 0, 1, 11, Midi::MidiActionTarget::Deck2_Volume });
        defaults.push_back({ 0, 1, 1, Midi::MidiActionTarget::Crossfader });
        return defaults;
    }

    std::vector<Midi::MidiMappingEntry> getArduinoPresetMappings()
    {
        std::vector<Midi::MidiMappingEntry> preset;
        // Notes 60-63: Play and CUE for Deck 1 & 2 (channel 1)
        preset.push_back({ 1, 0, 60, Midi::MidiActionTarget::Deck1_Play });
        preset.push_back({ 1, 0, 61, Midi::MidiActionTarget::Deck2_Play });
        preset.push_back({ 1, 0, 62, Midi::MidiActionTarget::Deck1_Cue });
        preset.push_back({ 1, 0, 63, Midi::MidiActionTarget::Deck2_Cue });
        // CC 10-14 (Deck 1) & 20-24 (Deck 2): Filter, Volume, High, Mid, Low
        preset.push_back({ 1, 1, 10, Midi::MidiActionTarget::Deck1_Filter });
        preset.push_back({ 1, 1, 11, Midi::MidiActionTarget::Deck1_Volume });
        preset.push_back({ 1, 1, 12, Midi::MidiActionTarget::Deck1_EqHigh });
        preset.push_back({ 1, 1, 13, Midi::MidiActionTarget::Deck1_EqMid });
        preset.push_back({ 1, 1, 14, Midi::MidiActionTarget::Deck1_EqLow });
        preset.push_back({ 1, 1, 20, Midi::MidiActionTarget::Deck2_Filter });
        preset.push_back({ 1, 1, 21, Midi::MidiActionTarget::Deck2_Volume });
        preset.push_back({ 1, 1, 22, Midi::MidiActionTarget::Deck2_EqHigh });
        preset.push_back({ 1, 1, 23, Midi::MidiActionTarget::Deck2_EqMid });
        preset.push_back({ 1, 1, 24, Midi::MidiActionTarget::Deck2_EqLow });
        return preset;
    }

    bool hasLegacyHotCueSetMappings(const std::vector<Midi::MidiMappingEntry>& entries) noexcept
    {
        for (const auto& e : entries)
        {
            const int v = static_cast<int>(e.target);
            if ((v >= static_cast<int>(Midi::MidiActionTarget::Deck1_HotCueSet_1)
                 && v <= static_cast<int>(Midi::MidiActionTarget::Deck1_HotCueSet_6))
                || (v >= static_cast<int>(Midi::MidiActionTarget::Deck2_HotCueSet_1)
                    && v <= static_cast<int>(Midi::MidiActionTarget::Deck2_HotCueSet_6)))
                return true;
        }
        return false;
    }

    int convertLegacyHotCueSetToUnified(std::vector<Midi::MidiMappingEntry>& entries) noexcept
    {
        int converted = 0;
        for (auto& e : entries)
        {
            const int v = static_cast<int>(e.target);
            if (v >= static_cast<int>(Midi::MidiActionTarget::Deck1_HotCueSet_1)
                && v <= static_cast<int>(Midi::MidiActionTarget::Deck1_HotCueSet_6))
            {
                const int idx = v - static_cast<int>(Midi::MidiActionTarget::Deck1_HotCueSet_1);
                e.target = static_cast<Midi::MidiActionTarget>(static_cast<int>(Midi::MidiActionTarget::Deck1_HotCue_1) + idx);
                ++converted;
            }
            else if (v >= static_cast<int>(Midi::MidiActionTarget::Deck2_HotCueSet_1)
                     && v <= static_cast<int>(Midi::MidiActionTarget::Deck2_HotCueSet_6))
            {
                const int idx = v - static_cast<int>(Midi::MidiActionTarget::Deck2_HotCueSet_1);
                e.target = static_cast<Midi::MidiActionTarget>(static_cast<int>(Midi::MidiActionTarget::Deck2_HotCue_1) + idx);
                ++converted;
            }
        }
        return converted;
    }

    std::vector<Midi::MidiMappingEntry> loadMappings(juce::String& outDeviceId,
                                                     int* outSkippedCount)
    {
        auto file = getMappingsFile();
        if (! file.existsAsFile())
        {
            if (outSkippedCount) *outSkippedCount = 0;
            return getDefaultMappings();
        }

        return loadMappingsFromFile(file, outDeviceId, outSkippedCount);
    }

    std::vector<Midi::MidiMappingEntry> loadMappingsFromFile(const juce::File& file,
                                                             juce::String& outDeviceId,
                                                             int* outSkippedCount)
    {
        std::vector<Midi::MidiMappingEntry> result;
        outDeviceId.clear();
        int skipped = 0;

        if (! file.existsAsFile())
        {
            if (outSkippedCount) *outSkippedCount = 0;
            return result;
        }

        auto root = juce::XmlDocument::parse(file);
        if (root == nullptr || ! root->hasTagName(kRootTag))
        {
            if (outSkippedCount) *outSkippedCount = 0;
            return result;
        }

        outDeviceId = root->getStringAttribute(kDeviceAttr, {});
        auto* inputSection = root->getChildByName(kInputMappingsTag);
        if (inputSection == nullptr)
        {
            if (outSkippedCount) *outSkippedCount = 0;
            return result;
        }

        for (auto* child = inputSection->getFirstChildElement(); child != nullptr; child = child->getNextElement())
        {
            if (! child->hasTagName(kEntryTag))
                continue;

            const int channel     = static_cast<int>(child->getDoubleAttribute(kChannelAttr, -1.0));
            const int messageType = static_cast<int>(child->getDoubleAttribute(kTypeAttr, -1.0));
            const int number      = static_cast<int>(child->getDoubleAttribute(kNumberAttr, -1.0));

            if (! isValidInputEntry(channel, messageType, number))
            {
                ++skipped;
                continue;
            }

            Midi::MidiMappingEntry entry;
            entry.channel      = channel;
            entry.messageType  = messageType;
            entry.number       = number;
            const juce::String actionStr = child->getStringAttribute(kActionAttr, "None");
            entry.target       = stringToAction(actionStr);
            if (entry.target == Midi::MidiActionTarget::None && actionStr != "None" && actionStr.isNotEmpty())
                entry.unknownAction = actionStr;

            entry.mode         = stringToMode(child->getStringAttribute(kModeAttr, "absolute"));
            entry.encoder      = stringToEncoder(child->getStringAttribute(kEncoderAttr, "offset64"));
            entry.invert       = child->getBoolAttribute(kInvertAttr, false);
            entry.sensitivity  = juce::jlimit(0.05, 10.0, child->getDoubleAttribute(kSensitivityAttr, 1.0));
            entry.ticksPerTurn = juce::jlimit(1, 4096, child->getIntAttribute(kTicksPerTurnAttr, 128));
            entry.pickup       = child->getBoolAttribute(kPickupAttr, true);
            entry.shift        = child->getBoolAttribute(kShiftAttr, false);
            result.push_back(entry);
        }

        if (outSkippedCount) *outSkippedCount = skipped;
        return result;
    }

    bool exportMappings(const std::vector<Midi::MidiMappingEntry>& entries,
                        const juce::String& deviceId,
                        const juce::File& targetFile)
    {
        return saveMappings(entries, deviceId, targetFile);
    }

} // namespace MidiMappings
