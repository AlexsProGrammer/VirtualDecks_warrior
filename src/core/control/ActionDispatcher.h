#pragma once

#include <array>
#include <functional>
#include "Actions.h"
#include "DeckController.h"
#include "../audio/AudioEngine.h"
#include "../midi/MidiMapper.h"

namespace Control
{

/**
 * Shared entry point for every input source (mouse, MIDI, keyboard).
 *
 * Routes deck-specific actions to the matching DeckController, handles
 * mixer controls, enforces shared EQ link mirroring across decks (H26),
 * and exposes a table-driven conversion from MidiActionTarget to Action.
 */
class ActionDispatcher
{
public:
    ActionDispatcher(AudioEngine* engine, DeckController* deck0, DeckController* deck1);

    /// Perform an action from any source (mouse, MIDI, or keyboard).
    void perform(const Action& action);

    /// Convert a MIDI mapping target + message into a shared Action.
    /// Returns false if the target has no action (e.g. None or VU meter).
    static bool midiTargetToAction(Midi::MidiActionTarget target, int value, bool isPress, Action& outAction, bool shiftHeld = false) noexcept;

    // ── EQ Link (shared across mouse, MIDI, keyboard) ──────────────────────

    void setEqLink(int band, bool enabled);
    bool toggleEqLink(int band);
    bool isEqLinkEnabled(int band) const noexcept;

    // ── Mixer getters ──────────────────────────────────────────────────────

    double getCrossfader() const noexcept { return crossfader; }
    double getDeckVolume(int deck) const noexcept { return (deck == 0 || deck == 1) ? deckVolume[deck] : 1.0; }
    double getMasterVolume() const noexcept { return masterVolume; }
    double getHeadphoneVolume() const noexcept { return headphoneVolume; }
    double getHeadphoneMix() const noexcept { return headphoneMix; }

    DeckController* getDeck(int deck) const noexcept { return (deck == 0 || deck == 1) ? decks[deck] : nullptr; }

    /// Fired after any action is processed so UI components can mirror state
    /// externally (with dontSendNotification).
    std::function<void(const Action&)> onActionPerformed;

    /// Fired when mixer-level headphone/master controls change.
    std::function<void(ActionId, double)> onMixerControlChanged;

private:
    void applyEqWithLink(int deckIdx, int band, double normalizedValue);
    void applyCrossfader(double normalizedValue);

    AudioEngine* audioEngine = nullptr;
    std::array<DeckController*, 2> decks { nullptr, nullptr };

    bool   eqLinkEnabled[3]       = { false, false, false };
    double eqLinkBaseline[2][3]   = { { 1.0, 1.0, 1.0 }, { 1.0, 1.0, 1.0 } };

    double crossfader      = 0.0; // -1..+1
    double deckVolume[2]   = { 1.0, 1.0 };
    double masterVolume    = 1.0;
    double headphoneVolume = 1.0;
    double headphoneMix    = 0.0;
};

} // namespace Control
