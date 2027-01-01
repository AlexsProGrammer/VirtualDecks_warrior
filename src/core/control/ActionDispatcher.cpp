#include "ActionDispatcher.h"

namespace Control
{

namespace
{
enum class MidiValueKind
{
    PressOnly,   // fire only when isPress && value > 0 (or button action)
    Hold,        // pass pressed = isPress
    Normalized,  // value / 127.0 -> 0..1
    JogSigned    // (value - 64) * 0.001
};

struct MidiMapEntry
{
    Midi::MidiActionTarget target;
    ActionId               id;
    int                    deck;
    int                    index;
    MidiValueKind          kind;
};

static constexpr std::array<MidiMapEntry, 59> kMidiActionMap = {{
    { Midi::MidiActionTarget::Deck1_Play,         ActionId::PlayPause,    0, 0, MidiValueKind::PressOnly  },
    { Midi::MidiActionTarget::Deck2_Play,         ActionId::PlayPause,    1, 0, MidiValueKind::PressOnly  },
    { Midi::MidiActionTarget::Deck1_HeadphoneCue, ActionId::HeadphoneCue, 0, 0, MidiValueKind::PressOnly  },
    { Midi::MidiActionTarget::Deck2_HeadphoneCue, ActionId::HeadphoneCue, 1, 0, MidiValueKind::PressOnly  },
    { Midi::MidiActionTarget::Deck1_Cue,          ActionId::Cue,          0, 0, MidiValueKind::Hold       },
    { Midi::MidiActionTarget::Deck2_Cue,          ActionId::Cue,          1, 0, MidiValueKind::Hold       },

    { Midi::MidiActionTarget::Deck1_HotCueSet_1,  ActionId::HotCue,       0, 0, MidiValueKind::PressOnly  },
    { Midi::MidiActionTarget::Deck1_HotCueSet_2,  ActionId::HotCue,       0, 1, MidiValueKind::PressOnly  },
    { Midi::MidiActionTarget::Deck1_HotCueSet_3,  ActionId::HotCue,       0, 2, MidiValueKind::PressOnly  },
    { Midi::MidiActionTarget::Deck1_HotCueSet_4,  ActionId::HotCue,       0, 3, MidiValueKind::PressOnly  },
    { Midi::MidiActionTarget::Deck1_HotCueSet_5,  ActionId::HotCue,       0, 4, MidiValueKind::PressOnly  },
    { Midi::MidiActionTarget::Deck1_HotCueSet_6,  ActionId::HotCue,       0, 5, MidiValueKind::PressOnly  },
    { Midi::MidiActionTarget::Deck1_HotCueJump_1, ActionId::HotCue,       0, 0, MidiValueKind::PressOnly  },
    { Midi::MidiActionTarget::Deck1_HotCueJump_2, ActionId::HotCue,       0, 1, MidiValueKind::PressOnly  },
    { Midi::MidiActionTarget::Deck1_HotCueJump_3, ActionId::HotCue,       0, 2, MidiValueKind::PressOnly  },
    { Midi::MidiActionTarget::Deck1_HotCueJump_4, ActionId::HotCue,       0, 3, MidiValueKind::PressOnly  },
    { Midi::MidiActionTarget::Deck1_HotCueJump_5, ActionId::HotCue,       0, 4, MidiValueKind::PressOnly  },
    { Midi::MidiActionTarget::Deck1_HotCueJump_6, ActionId::HotCue,       0, 5, MidiValueKind::PressOnly  },

    { Midi::MidiActionTarget::Deck2_HotCueSet_1,  ActionId::HotCue,       1, 0, MidiValueKind::PressOnly  },
    { Midi::MidiActionTarget::Deck2_HotCueSet_2,  ActionId::HotCue,       1, 1, MidiValueKind::PressOnly  },
    { Midi::MidiActionTarget::Deck2_HotCueSet_3,  ActionId::HotCue,       1, 2, MidiValueKind::PressOnly  },
    { Midi::MidiActionTarget::Deck2_HotCueSet_4,  ActionId::HotCue,       1, 3, MidiValueKind::PressOnly  },
    { Midi::MidiActionTarget::Deck2_HotCueSet_5,  ActionId::HotCue,       1, 4, MidiValueKind::PressOnly  },
    { Midi::MidiActionTarget::Deck2_HotCueSet_6,  ActionId::HotCue,       1, 5, MidiValueKind::PressOnly  },
    { Midi::MidiActionTarget::Deck2_HotCueJump_1, ActionId::HotCue,       1, 0, MidiValueKind::PressOnly  },
    { Midi::MidiActionTarget::Deck2_HotCueJump_2, ActionId::HotCue,       1, 1, MidiValueKind::PressOnly  },
    { Midi::MidiActionTarget::Deck2_HotCueJump_3, ActionId::HotCue,       1, 2, MidiValueKind::PressOnly  },
    { Midi::MidiActionTarget::Deck2_HotCueJump_4, ActionId::HotCue,       1, 3, MidiValueKind::PressOnly  },
    { Midi::MidiActionTarget::Deck2_HotCueJump_5, ActionId::HotCue,       1, 4, MidiValueKind::PressOnly  },
    { Midi::MidiActionTarget::Deck2_HotCueJump_6, ActionId::HotCue,       1, 5, MidiValueKind::PressOnly  },

    { Midi::MidiActionTarget::Deck1_Volume,       ActionId::Volume,       0, 0, MidiValueKind::Normalized },
    { Midi::MidiActionTarget::Deck2_Volume,       ActionId::Volume,       1, 0, MidiValueKind::Normalized },
    { Midi::MidiActionTarget::Deck1_Filter,       ActionId::Filter,       0, 0, MidiValueKind::Normalized },
    { Midi::MidiActionTarget::Deck2_Filter,       ActionId::Filter,       1, 0, MidiValueKind::Normalized },
    { Midi::MidiActionTarget::Deck1_SpeedRel,     ActionId::Tempo,        0, 0, MidiValueKind::Normalized },
    { Midi::MidiActionTarget::Deck2_SpeedRel,     ActionId::Tempo,        1, 0, MidiValueKind::Normalized },
    { Midi::MidiActionTarget::Crossfader,         ActionId::Crossfader,  -1, 0, MidiValueKind::Normalized },

    { Midi::MidiActionTarget::Deck1_EqLow,        ActionId::EqLow,        0, 0, MidiValueKind::Normalized },
    { Midi::MidiActionTarget::Deck2_EqLow,        ActionId::EqLow,        1, 0, MidiValueKind::Normalized },
    { Midi::MidiActionTarget::Deck1_EqMid,        ActionId::EqMid,        0, 0, MidiValueKind::Normalized },
    { Midi::MidiActionTarget::Deck2_EqMid,        ActionId::EqMid,        1, 0, MidiValueKind::Normalized },
    { Midi::MidiActionTarget::Deck1_EqHigh,       ActionId::EqHigh,       0, 0, MidiValueKind::Normalized },
    { Midi::MidiActionTarget::Deck2_EqHigh,       ActionId::EqHigh,       1, 0, MidiValueKind::Normalized },

    { Midi::MidiActionTarget::Deck1_JogWheel,     ActionId::Jog,          0, 0, MidiValueKind::JogSigned  },
    { Midi::MidiActionTarget::Deck2_JogWheel,     ActionId::Jog,          1, 0, MidiValueKind::JogSigned  },
    { Midi::MidiActionTarget::Deck1_BeatFxOn,     ActionId::BeatFxOn,     0, 0, MidiValueKind::PressOnly  },
    { Midi::MidiActionTarget::Deck2_BeatFxOn,     ActionId::BeatFxOn,     1, 0, MidiValueKind::PressOnly  },
    { Midi::MidiActionTarget::Deck1_BeatFxWet,    ActionId::BeatFxWet,    0, 0, MidiValueKind::Normalized },
    { Midi::MidiActionTarget::Deck2_BeatFxWet,    ActionId::BeatFxWet,    1, 0, MidiValueKind::Normalized },
    { Midi::MidiActionTarget::Deck1_LoopIn,       ActionId::LoopIn,       0, 0, MidiValueKind::PressOnly  },
    { Midi::MidiActionTarget::Deck2_LoopIn,       ActionId::LoopIn,       1, 0, MidiValueKind::PressOnly  },
    { Midi::MidiActionTarget::Deck1_LoopOut,      ActionId::LoopOut,      0, 0, MidiValueKind::PressOnly  },
    { Midi::MidiActionTarget::Deck2_LoopOut,      ActionId::LoopOut,      1, 0, MidiValueKind::PressOnly  },
    { Midi::MidiActionTarget::Deck1_Reloop,       ActionId::Reloop,       0, 0, MidiValueKind::PressOnly  },
    { Midi::MidiActionTarget::Deck2_Reloop,       ActionId::Reloop,       1, 0, MidiValueKind::PressOnly  },
    { Midi::MidiActionTarget::Deck1_Sync,         ActionId::Sync,         0, 0, MidiValueKind::PressOnly  },
    { Midi::MidiActionTarget::Deck2_Sync,         ActionId::Sync,         1, 0, MidiValueKind::PressOnly  },
    { Midi::MidiActionTarget::Deck1_Master,       ActionId::Master,       0, 0, MidiValueKind::PressOnly  },
    { Midi::MidiActionTarget::Deck2_Master,       ActionId::Master,       1, 0, MidiValueKind::PressOnly  }
}};
} // namespace

ActionDispatcher::ActionDispatcher(AudioEngine* engine, DeckController* deck0, DeckController* deck1)
    : audioEngine(engine), decks { deck0, deck1 }
{
}

bool ActionDispatcher::midiTargetToAction(Midi::MidiActionTarget target, int value, bool isPress, Action& outAction) noexcept
{
    for (const auto& entry : kMidiActionMap)
    {
        if (entry.target != target)
            continue;

        outAction.id       = entry.id;
        outAction.deck     = entry.deck;
        outAction.index    = entry.index;
        outAction.relative = (entry.kind == MidiValueKind::JogSigned);

        switch (entry.kind)
        {
            case MidiValueKind::PressOnly:
                if (! isPress && value <= 0)
                    return false;
                outAction.pressed = true;
                outAction.value   = 1.0;
                return true;
            case MidiValueKind::Hold:
                outAction.pressed = isPress;
                outAction.value   = isPress ? 1.0 : 0.0;
                return true;
            case MidiValueKind::Normalized:
                outAction.pressed = true;
                outAction.value   = juce::jlimit(0.0, 1.0, value / 127.0);
                return true;
            case MidiValueKind::JogSigned:
                outAction.pressed = true;
                outAction.value   = (value - 64) * 0.001;
                return true;
        }
    }
    return false;
}

void ActionDispatcher::perform(const Action& action)
{
    switch (action.id)
    {
        case ActionId::Crossfader:
            applyCrossfader(action.value);
            if (onMixerControlChanged) onMixerControlChanged(action.id, crossfader);
            break;

        case ActionId::MasterVolume:
            masterVolume = juce::jlimit(0.0, 1.0, action.value);
            if (audioEngine != nullptr)
                audioEngine->setMasterGain(static_cast<float>(masterVolume));
            if (onMixerControlChanged) onMixerControlChanged(action.id, masterVolume);
            break;

        case ActionId::HeadphoneVolume:
            headphoneVolume = juce::jlimit(0.0, 1.0, action.value);
            if (onMixerControlChanged) onMixerControlChanged(action.id, headphoneVolume);
            break;

        case ActionId::HeadphoneMix:
            headphoneMix = juce::jlimit(0.0, 1.0, action.value);
            if (audioEngine != nullptr)
                audioEngine->setCueMasterMix(static_cast<float>(headphoneMix));
            if (onMixerControlChanged) onMixerControlChanged(action.id, headphoneMix);
            break;

        case ActionId::Volume:
            if (action.deck == 0 || action.deck == 1)
            {
                deckVolume[action.deck] = juce::jlimit(0.0, 1.0, action.value);
                if (audioEngine != nullptr)
                    audioEngine->getPlayer(action.deck).setGain(deckVolume[action.deck], true);
                if (onMixerControlChanged) onMixerControlChanged(action.id, deckVolume[action.deck]);
            }
            break;

        case ActionId::EqLow:
            applyEqWithLink(action.deck, 0, action.value);
            break;
        case ActionId::EqMid:
            applyEqWithLink(action.deck, 1, action.value);
            break;
        case ActionId::EqHigh:
            applyEqWithLink(action.deck, 2, action.value);
            break;

        default:
            if ((action.deck == 0 || action.deck == 1) && decks[action.deck] != nullptr)
                decks[action.deck]->perform(action);
            break;
    }

    if (onActionPerformed)
        onActionPerformed(action);
}

void ActionDispatcher::applyEqWithLink(int deckIdx, int band, double normalizedValue)
{
    if ((deckIdx != 0 && deckIdx != 1) || band < 0 || band > 2)
        return;

    const double eqVal = normalizedToEq(normalizedValue);
    if (decks[deckIdx] != nullptr)
        decks[deckIdx]->setEqValue(band, eqVal);

    if (! eqLinkEnabled[band])
        return;

    // Delta-based inverse mirroring across decks (H26).
    const double delta    = eqVal - eqLinkBaseline[deckIdx][band];
    const int    otherIdx = (deckIdx == 0) ? 1 : 0;
    const double mirror   = juce::jlimit(kEqMin, kEqMax, eqLinkBaseline[otherIdx][band] - delta);

    if (decks[otherIdx] != nullptr)
        decks[otherIdx]->setEqValue(band, mirror);
}

void ActionDispatcher::applyCrossfader(double normalizedValue)
{
    crossfader = normalizedToCrossfader(normalizedValue);
    if (audioEngine == nullptr)
        return;

    double leftG = 1.0, rightG = 1.0;
    AudioEngine::computeCrossfaderGains(crossfader, audioEngine->getCrossfaderCurve(), leftG, rightG);
    audioEngine->getPlayer(0).setGain(leftG, false);
    audioEngine->getPlayer(1).setGain(rightG, false);
}

void ActionDispatcher::setEqLink(int band, bool enabled)
{
    if (band < 0 || band > 2) return;
    eqLinkEnabled[band] = enabled;
    if (enabled)
    {
        for (int d = 0; d < 2; ++d)
            eqLinkBaseline[d][band] = (decks[d] != nullptr) ? decks[d]->getEqValue(band) : 1.0;
    }
}

bool ActionDispatcher::toggleEqLink(int band)
{
    if (band < 0 || band > 2) return false;
    setEqLink(band, ! eqLinkEnabled[band]);
    return eqLinkEnabled[band];
}

bool ActionDispatcher::isEqLinkEnabled(int band) const noexcept
{
    if (band < 0 || band > 2) return false;
    return eqLinkEnabled[band];
}

} // namespace Control
