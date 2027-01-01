#pragma once

#include <array>
#include <functional>
#include "Actions.h"
#include "DeckState.h"
#include "../analysis/BeatMath.h"
#include "../audio/DJAudioPlayer.h"
#include "../audio/AudioEngine.h"

namespace Control
{

/**
 * Pure non-UI controller for a single DJ deck.
 *
 * Owns deck transport rules (H10), hot cues (value-based array instead of
 * button-pointer maps), movable transport cue point, loop actions, beat jump,
 * tempo, EQ, filter, quantize state, and FX control state.
 */
class DeckController
{
public:
    static constexpr int    kNumHotCues       = 6;
    static constexpr double kEndOfTrackRelPos = 0.9995;
    static constexpr double kCueHitWindowSecs = 0.010;
    static constexpr double kDefaultJogScale  = 0.01;
    static constexpr double kNudgeAmount      = 0.04; // ±4% temporary speed bend

    DeckController(int deckIndex, DJAudioPlayer* player, AudioEngine* audioEngine = nullptr);

    int getDeckIndex() const noexcept { return deckIndex; }

    /// Execute a deck-targeted action.
    void perform(const Action& action);

    /// Build a snapshot of the current deck state derived from the engine.
    DeckState getState() const;

    /// Notify controller when the deck's loading state changes.
    void onLoadingStateChanged(DJAudioPlayer::LoadingState newState);

    /// Check for end-of-track auto-advance (call from timer or test).
    void tick();

    // ── Direct state accessors / setters (used by load/cache & UI sync) ────

    const std::array<CuePoint, kNumHotCues>& getHotCues() const noexcept { return hotCues; }
    void setHotCueValue(int index, double relativePos, float hue);
    void clearAllHotCues() noexcept;

    double getTransportCuePos() const noexcept { return transportCuePos; }
    void setTransportCuePos(double relativePos) noexcept;

    double getEqValue(int band) const noexcept;
    void setEqValue(int band, double value);

    double getFilterValue() const noexcept { return filterValue; }
    double getTempoRatio() const noexcept { return tempoRatio; }
    double getTrimDb() const noexcept { return trimDb; }

    int getQuantizeIndex() const noexcept { return quantizeIndex; }
    void setQuantizeIndex(int comboBoxIndex) noexcept { quantizeIndex = comboBoxIndex; }
    double getQuantizeIntervalSecs() const;
    double getQuantizeIntervalBeats() const noexcept;

    bool isCuePreviewing() const noexcept { return cuePreviewing; }
    bool isPlayQueuedWhileLoading() const noexcept { return playQueuedWhileLoading; }

    bool isBeatFxOn() const noexcept { return beatFxOn; }
    double getBeatFxWet() const noexcept { return beatFxWet; }
    int getBeatFxIndex() const noexcept { return beatFxIndex; }
    int getBeatFxDivision() const noexcept { return beatFxDivision; }

    /// Cancel any pending quantized action.
    void clearPendingAction() noexcept;
    bool hasPendingAction() const noexcept { return pendingAction.valid; }

    // ── Optional hooks wired by DeckGUI / MainComponent / tests ────────────

    std::function<void()>    onSaveHotCues;
    std::function<void()>    onCuePointChanged;
    std::function<void()>    onHotCuesChanged;
    std::function<void()>    onSyncToggle;
    std::function<void()>    onMasterToggle;
    std::function<void()>    onDisengageSync;
    std::function<bool()>    queryIsSynced;
    std::function<bool()>    queryIsMaster;
    std::function<bool()>    hasQueuedTrack;
    std::function<void()>    onAutoAdvance;
    std::function<void()>    onLoadRequested;
    std::function<void(int)> onBrowseMove;
    std::function<void(int, double)> onTempoChanged;
    std::function<void(int, bool)>   onPadFxChanged;
    std::function<void(int, bool)>   onReleaseFxChanged;
    std::function<void(bool)>        onBeatFxOnChanged;
    std::function<void(int)>         onBeatFxSelectChanged;
    std::function<void(double)>      onBeatFxWetChanged;
    std::function<void(int)>         onBeatFxDivisionChanged;
    std::function<void()>            onPendingActionChanged;

    /// Move an active loop forward/backward by the given number of beats.
    void moveLoop(double beats);

    /// Returns true if the current deck has an active pending quantized action
    /// for the given action ID and index.
    bool isActionPending(ActionId id, int index = 0) const noexcept;

    std::function<void()>    onAfterJump;
    std::function<void()>    onRequestPhaseAlign;
    std::function<void(double)> onNudgePhaseOffsetBeats;

private:
    struct PendingAction
    {
        bool     valid          = false;
        Action   action         {};
        double   fireAtRealTime = 0.0;
        float    hotCueHue      = 0.0f;
    };

    void handlePlayPause();
    void handleCuePress();
    void handleCueRelease();
    void handleHotCue(int index);
    void handleHotCueClear(int index);
    void handleLoopIn();
    void handleLoopOut();
    void handleReloop();
    void handleLoopHalve();
    void handleLoopDouble();
    void handleLoopClear();
    void handleAutoLoop(int beats);
    void handleBeatJump(int beats);
    void handleNudge(double direction, bool pressed);
    void handleTempo(double value, bool isRelative);
    void handleEq(int band, double value);
    void handleFilter(double value);
    void handleTrim(double value);
    void handleJog(double deltaSeconds, bool shiftFast = false);

    void queueOrExecute(const Action& action, float hotCueHue = 0.0f);
    void executeActionImmediate(const Action& action, float hotCueHue = 0.0f);
    double getNextQuantizeBoundarySecs(double currentSecs) const;
    double snapToNearestBeatRel(double relPos) const;
    bool isTrackLoaded() const noexcept;
    bool isTrackLoading() const noexcept;
    bool isTrackEnded() const noexcept;

    int            deckIndex   = 0;
    DJAudioPlayer* player      = nullptr;
    AudioEngine*   audioEngine = nullptr;

    std::array<CuePoint, kNumHotCues> hotCues {};
    double transportCuePos        = -1.0;
    bool   cuePreviewing          = false;
    bool   playQueuedWhileLoading = false;

    double eqValues[3]  = { 1.0, 1.0, 1.0 };
    double filterValue  = 0.0;
    double tempoRatio   = 1.0;
    double trimDb       = 0.0;

    int    quantizeIndex  = 1; // 1 = Off
    bool   beatFxOn       = false;
    double beatFxWet      = 1.0;
    int    beatFxIndex    = 0;
    int    beatFxDivision = 2;

    PendingAction pendingAction;
    double        jogBendTimerSecs = 0.0;
    bool          jogBendActive    = false;
};

} // namespace Control
