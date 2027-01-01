#include "DeckController.h"
#include <cmath>
#include <cstdlib>

namespace Control
{

DeckController::DeckController(int idx, DJAudioPlayer* p, AudioEngine* engine)
    : deckIndex(idx), player(p), audioEngine(engine)
{
}

bool DeckController::isTrackLoaded() const noexcept
{
    return player != nullptr && player->isLoaded();
}

bool DeckController::isTrackLoading() const noexcept
{
    return player != nullptr && player->getLoadingState() == DJAudioPlayer::LoadingState::Loading;
}

bool DeckController::isTrackEnded() const noexcept
{
    if (player == nullptr || ! player->isLoaded())
        return false;
    return ! player->isPlaying() && player->getPositionRelative() >= kEndOfTrackRelPos;
}

DeckState DeckController::getState() const
{
    DeckState s;
    s.playQueuedWhileLoading = playQueuedWhileLoading;
    s.eqLow                  = eqValues[0];
    s.eqMid                  = eqValues[1];
    s.eqHigh                 = eqValues[2];
    s.filter                 = filterValue;
    s.transportCuePos        = transportCuePos;
    s.cuePreviewing          = cuePreviewing;
    s.quantizeIndex          = quantizeIndex;
    s.beatFxOn               = beatFxOn;
    s.beatFxWet              = beatFxWet;
    s.beatFxIndex            = beatFxIndex;
    s.beatFxDivision         = beatFxDivision;
    s.hotCues                = hotCues;
    s.trimDb                 = trimDb;

    if (audioEngine != nullptr)
    {
        s.headphoneCueOn = audioEngine->isHeadphoneCueOn(deckIndex);
        s.inHeadphones   = audioEngine->isDeckInHeadphones(deckIndex);
    }

    if (queryIsSynced) s.synced = queryIsSynced();
    if (queryIsMaster) s.master = queryIsMaster();

    if (player == nullptr)
    {
        s.transport = TransportState::Empty;
        return s;
    }

    s.positionRelative = player->getPositionRelative();
    s.lengthSeconds    = player->getLengthInSeconds();
    s.rmsLevel         = player->getRMSLevel();
    s.clipping         = player->isClipping();
    s.speedRatio       = player->getSpeedRatio();
    s.detectedBpm      = player->getDetectedBpm();
    s.currentBpm       = player->getCurrentBpm();
    s.trimDb           = player->getTrimDb();
    s.loopInRelative   = player->getLoopInRelative();
    s.loopOutRelative  = player->getLoopOutRelative();
    s.loopActive       = player->isLooping();

    if (isTrackLoading())
        s.transport = TransportState::Loading;
    else if (! player->isLoaded())
        s.transport = TransportState::Empty;
    else if (cuePreviewing)
        s.transport = TransportState::Previewing;
    else if (player->isPlaying())
        s.transport = TransportState::Playing;
    else if (player->getPositionRelative() >= kEndOfTrackRelPos)
        s.transport = TransportState::Ended;
    else
        s.transport = TransportState::Stopped;

    return s;
}

void DeckController::perform(const Action& action)
{
    switch (action.id)
    {
        case ActionId::PlayPause:
            if (action.pressed)
                handlePlayPause();
            break;
        case ActionId::Cue:
            if (action.pressed)
                handleCuePress();
            else
                handleCueRelease();
            break;
        case ActionId::HeadphoneCue:
            if (action.pressed && audioEngine != nullptr)
                audioEngine->toggleHeadphoneCue(deckIndex);
            break;
        case ActionId::HotCue:
            if (action.pressed)
                handleHotCue(action.index);
            break;
        case ActionId::HotCueClear:
            if (action.pressed)
                handleHotCueClear(action.index);
            break;
        case ActionId::LoopIn:
            if (action.pressed)
                handleLoopIn();
            break;
        case ActionId::LoopOut:
            if (action.pressed)
                handleLoopOut();
            break;
        case ActionId::Reloop:
            if (action.pressed)
                handleReloop();
            break;
        case ActionId::LoopHalve:
            if (action.pressed)
                handleLoopHalve();
            break;
        case ActionId::LoopDouble:
            if (action.pressed)
                handleLoopDouble();
            break;
        case ActionId::LoopClear:
            if (action.pressed)
                handleLoopClear();
            break;
        case ActionId::AutoLoop:
            if (action.pressed)
                handleAutoLoop(action.index);
            break;
        case ActionId::BeatJump:
            if (action.pressed)
                handleBeatJump(action.index);
            break;
        case ActionId::Nudge:
            handleNudge(action.value, action.pressed);
            break;
        case ActionId::Jog:
            handleJog(action.value, action.index != 0);
            break;
        case ActionId::Tempo:
            handleTempo(action.value, action.relative);
            break;
        case ActionId::TempoReset:
            if (action.pressed)
                handleTempo(0.5, false); // normalized 0.5 => ratio 1.0
            break;
        case ActionId::Sync:
            if (action.pressed && onSyncToggle)
                onSyncToggle();
            break;
        case ActionId::Master:
            if (action.pressed && onMasterToggle)
                onMasterToggle();
            break;
        case ActionId::Quantize:
            quantizeIndex = juce::jmax(1, action.index);
            break;
        case ActionId::Trim:
            handleTrim(action.value);
            break;
        case ActionId::EqLow:
            handleEq(0, action.value);
            break;
        case ActionId::EqMid:
            handleEq(1, action.value);
            break;
        case ActionId::EqHigh:
            handleEq(2, action.value);
            break;
        case ActionId::Filter:
            handleFilter(action.value);
            break;
        case ActionId::PadFx:
            if (onPadFxChanged)
                onPadFxChanged(action.index, action.pressed);
            break;
        case ActionId::BeatFxOn:
            if (action.pressed)
            {
                beatFxOn = ! beatFxOn;
                if (onBeatFxOnChanged)
                    onBeatFxOnChanged(beatFxOn);
            }
            break;
        case ActionId::BeatFxSelect:
            beatFxIndex = juce::jmax(0, action.index);
            if (onBeatFxSelectChanged)
                onBeatFxSelectChanged(beatFxIndex);
            break;
        case ActionId::BeatFxWet:
            beatFxWet = juce::jlimit(0.0, 1.0, action.value);
            if (onBeatFxWetChanged)
                onBeatFxWetChanged(beatFxWet);
            break;
        case ActionId::BeatFxDivision:
            beatFxDivision = juce::jlimit(0, 6, action.index);
            if (onBeatFxDivisionChanged)
                onBeatFxDivisionChanged(beatFxDivision);
            break;
        case ActionId::ReleaseFx:
            if (onReleaseFxChanged)
                onReleaseFxChanged(action.index, action.pressed);
            break;
        case ActionId::LoadSelected:
            if (action.pressed && onLoadRequested)
                onLoadRequested();
            break;
        case ActionId::BrowseMove:
            if (onBrowseMove)
                onBrowseMove(static_cast<int>(action.value));
            break;
        default:
            break;
    }
}

void DeckController::handlePlayPause()
{
    if (player == nullptr)
        return;

    // Special case (H10): Play during loading queues start on load completion.
    if (isTrackLoading())
    {
        playQueuedWhileLoading = ! playQueuedWhileLoading;
        return;
    }

    // Special case (H10): Play without a track does nothing and never arms next load.
    if (! isTrackLoaded())
    {
        playQueuedWhileLoading = false;
        return;
    }

    // Special case (H37): Pressing Play while CUE is held keeps playing after release.
    if (cuePreviewing)
    {
        cuePreviewing = false;
        if (audioEngine != nullptr)
            audioEngine->setCuePreview(deckIndex, false);
        if (! player->isPlaying())
            player->start();
        if (onCuePointChanged)
            onCuePointChanged();
        return;
    }

    Action a;
    a.id = ActionId::PlayPause;
    a.deck = deckIndex;
    queueOrExecute(a);
}

void DeckController::handleCuePress()
{
    if (player == nullptr || ! player->isLoaded())
        return;

    const double trackLen = player->getLengthInSeconds();
    const double curRel   = player->getPositionRelative();

    // 1) Playing: jump to cue point and stop.
    if (player->isPlaying())
    {
        const double targetRel = (transportCuePos >= 0.0) ? transportCuePos : 0.0;
        player->setPositionRelative(targetRel);
        player->stop();
        cuePreviewing = false;
        if (audioEngine != nullptr)
            audioEngine->setCuePreview(deckIndex, false);
        if (onCuePointChanged)
            onCuePointChanged();
        return;
    }

    // 2) Stopped at cue (within 10 ms): start hold-to-preview.
    const bool hasCue = (transportCuePos >= 0.0 && transportCuePos <= 1.0);
    const bool atCue  = hasCue && trackLen > 0.0
                      && (std::abs(curRel - transportCuePos) * trackLen <= kCueHitWindowSecs);

    if (atCue)
    {
        cuePreviewing = true;
        player->setPositionRelative(transportCuePos);
        player->start();
        if (audioEngine != nullptr)
            audioEngine->setCuePreview(deckIndex, true);
        if (onCuePointChanged)
            onCuePointChanged();
        return;
    }

    // 3) Stopped elsewhere (or no cue set): set a new movable cue point here.
    double newCueRel = curRel;
    if (getQuantizeIntervalSecs() > 0.0)
        newCueRel = snapToNearestBeatRel(curRel);

    transportCuePos = juce::jlimit(0.0, 1.0, newCueRel);
    if (onCuePointChanged)
        onCuePointChanged();
    if (onSaveHotCues)
        onSaveHotCues();
}

void DeckController::handleCueRelease()
{
    if (player == nullptr)
        return;

    if (cuePreviewing)
    {
        player->stop();
        if (transportCuePos >= 0.0)
            player->setPositionRelative(transportCuePos);
        cuePreviewing = false;
        if (audioEngine != nullptr)
            audioEngine->setCuePreview(deckIndex, false);
        if (onCuePointChanged)
            onCuePointChanged();
    }
}

void DeckController::handleHotCue(int index)
{
    if (index < 0 || index >= kNumHotCues || player == nullptr || ! player->isLoaded())
        return;

    Action a;
    a.id = ActionId::HotCue;
    a.deck = deckIndex;
    a.index = index;
    const float hue = static_cast<float>(std::rand()) / static_cast<float>(RAND_MAX);
    queueOrExecute(a, hue);
}

void DeckController::handleHotCueClear(int index)
{
    if (index < 0 || index >= kNumHotCues)
        return;

    if (pendingAction.valid && pendingAction.action.id == ActionId::HotCue
        && pendingAction.action.index == index)
        clearPendingAction();

    hotCues[index].clear();
    if (onHotCuesChanged)
        onHotCuesChanged();
    if (onSaveHotCues)
        onSaveHotCues();
}

void DeckController::handleLoopIn()
{
    Action a; a.id = ActionId::LoopIn; a.deck = deckIndex;
    queueOrExecute(a);
}

void DeckController::handleLoopOut()
{
    Action a; a.id = ActionId::LoopOut; a.deck = deckIndex;
    queueOrExecute(a);
}

void DeckController::handleReloop()
{
    if (player == nullptr) return;
    player->toggleReloop();
    if (onSaveHotCues) onSaveHotCues();
}

void DeckController::handleLoopHalve()
{
    Action a; a.id = ActionId::LoopHalve; a.deck = deckIndex;
    queueOrExecute(a);
}

void DeckController::handleLoopDouble()
{
    Action a; a.id = ActionId::LoopDouble; a.deck = deckIndex;
    queueOrExecute(a);
}

void DeckController::handleLoopClear()
{
    if (player == nullptr) return;
    player->clearLoop();
    if (onSaveHotCues) onSaveHotCues();
}

void DeckController::handleAutoLoop(int beats)
{
    if (player == nullptr || beats <= 0) return;
    const double bpm = player->getDetectedBpm();
    const double len = player->getLengthInSeconds();
    if (bpm <= 0.0 || len <= 0.0) return;

    const double loopDurSecs = beats * (60.0 / bpm);
    const double curSecs = player->getPositionRelative() * len;
    player->setLoopIn();
    player->setPositionRelative(juce::jlimit(0.0, 1.0, (curSecs + loopDurSecs) / len));
    player->setLoopOut();
    player->setPositionRelative(juce::jlimit(0.0, 1.0, curSecs / len));
    if (onSaveHotCues) onSaveHotCues();
}

void DeckController::handleBeatJump(int beats)
{
    Action a; a.id = ActionId::BeatJump; a.deck = deckIndex; a.index = beats;
    queueOrExecute(a);
}

void DeckController::handleJog(double deltaSeconds, bool shiftFast)
{
    if (player == nullptr || ! player->isLoaded()) return;

    if (player->isPlaying())
    {
        // Bend tempo briefly while playing (H25).
        const double bend = juce::jlimit(-0.12, 0.12, deltaSeconds * 0.6);
        player->setSpeed(juce::jmax(0.5, tempoRatio * (1.0 + bend)));
        jogBendActive    = true;
        jogBendTimerSecs = juce::Time::getMillisecondCounterHiRes() / 1000.0 + 0.12;
        return;
    }

    // Stopped: seek in seconds (Shift moves 4x faster).
    const double len = player->getLengthInSeconds();
    if (len <= 0.0) return;
    const double scale = shiftFast ? 4.0 : 1.0;
    const double curSecs = player->getPositionRelative() * len;
    const double nextSecs = juce::jlimit(0.0, len, curSecs + deltaSeconds * scale);
    player->setPositionRelative(nextSecs / len);
}

void DeckController::handleTempo(double value, bool isRelative)
{
    double newRatio = isRelative
        ? juce::jlimit(kManualTempoMin, kManualTempoMax, tempoRatio + value)
        : normalizedToTempo(value);

    // Changing tempo by hand on a synced deck disengages sync first.
    if (queryIsSynced && queryIsSynced() && onDisengageSync)
        onDisengageSync();

    tempoRatio = newRatio;
    if (player != nullptr)
        player->setSpeed(tempoRatio);
    if (onTempoChanged)
        onTempoChanged(deckIndex, tempoRatio);
}

void DeckController::handleEq(int band, double value)
{
    if (band < 0 || band > 2) return;
    const double eqVal = normalizedToEq(value);
    eqValues[band] = eqVal;
    if (player == nullptr) return;
    if (band == 0) player->setLBFilter(eqVal);
    else if (band == 1) player->setMBFilter(eqVal);
    else player->setHBFilter(eqVal);
}

void DeckController::handleFilter(double value)
{
    filterValue = normalizedToFilter(value);
    if (player != nullptr)
        player->setFilter(filterValue);
}

void DeckController::handleTrim(double value)
{
    trimDb = normalizedToTrimDb(value);
    if (player != nullptr)
        player->setTrimDb(trimDb);
}

void DeckController::handleNudge(double direction, bool pressed)
{
    if (player == nullptr)
        return;

    if (pressed)
    {
        const double dir = juce::jlimit(-1.0, 1.0, direction);
        const double nudged = juce::jmax(0.5, tempoRatio * (1.0 + dir * kNudgeAmount));
        player->setSpeed(nudged);
    }
    else
    {
        player->setSpeed(tempoRatio);
    }
}

void DeckController::onLoadingStateChanged(DJAudioPlayer::LoadingState newState)
{
    if (newState == DJAudioPlayer::LoadingState::Loaded)
    {
        if (playQueuedWhileLoading)
        {
            playQueuedWhileLoading = false;
            if (player != nullptr)
                player->start();
        }
    }
    else if (newState == DJAudioPlayer::LoadingState::Failed)
    {
        playQueuedWhileLoading = false;
    }
}

void DeckController::tick()
{
    const double now = juce::Time::getMillisecondCounterHiRes() / 1000.0;

    if (jogBendActive && now >= jogBendTimerSecs)
    {
        jogBendActive = false;
        if (player != nullptr)
            player->setSpeed(tempoRatio);
    }

    if (pendingAction.valid)
    {
        if (now >= pendingAction.fireAtRealTime)
        {
            auto act = pendingAction.action;
            const float hue = pendingAction.hotCueHue;
            clearPendingAction();
            executeActionImmediate(act, hue);
        }
    }

    if (player != nullptr && ! isTrackLoading() && player->isLoaded()
        && player->getPositionRelative() >= kEndOfTrackRelPos && ! player->isPlaying())
    {
        if (hasQueuedTrack && hasQueuedTrack() && onAutoAdvance)
        {
            playQueuedWhileLoading = true;
            onAutoAdvance();
        }
    }
}

void DeckController::setHotCueValue(int index, double relativePos, float hue)
{
    if (index < 0 || index >= kNumHotCues) return;
    hotCues[index].relativePos = relativePos;
    hotCues[index].hue = hue;
    if (onHotCuesChanged)
        onHotCuesChanged();
}

void DeckController::clearAllHotCues() noexcept
{
    for (auto& c : hotCues)
        c.clear();
    if (onHotCuesChanged)
        onHotCuesChanged();
}

void DeckController::setTransportCuePos(double relativePos) noexcept
{
    transportCuePos = (relativePos >= 0.0 && relativePos <= 1.0) ? relativePos : -1.0;
    if (onCuePointChanged)
        onCuePointChanged();
}

double DeckController::getEqValue(int band) const noexcept
{
    if (band < 0 || band > 2) return 1.0;
    return eqValues[band];
}

void DeckController::setEqValue(int band, double value)
{
    if (band < 0 || band > 2) return;
    eqValues[band] = juce::jlimit(kEqMin, kEqMax, value);
    if (player == nullptr) return;
    if (band == 0) player->setLBFilter(eqValues[band]);
    else if (band == 1) player->setMBFilter(eqValues[band]);
    else player->setHBFilter(eqValues[band]);
}

void DeckController::clearPendingAction() noexcept
{
    if (! pendingAction.valid) return;
    pendingAction = PendingAction{};
    if (onPendingActionChanged)
        onPendingActionChanged();
}

bool DeckController::isActionPending(ActionId id, int index) const noexcept
{
    return pendingAction.valid
        && pendingAction.action.id == id
        && pendingAction.action.index == index;
}

double DeckController::getQuantizeIntervalSecs() const
{
    if (player == nullptr || quantizeIndex <= 1) return 0.0;
    const double bpm = player->getDetectedBpm();
    if (bpm <= 0.0) return 0.0;
    const double beatSecs = 60.0 / bpm;
    switch (quantizeIndex)
    {
        case 2: return beatSecs;        // 1 beat
        case 3: return beatSecs * 0.5;  // 1/2 beat
        case 4: return beatSecs * 0.25; // 1/4 beat
        case 5: return beatSecs * 0.125;// 1/8 beat
        default: return 0.0;
    }
}

double DeckController::getNextQuantizeBoundarySecs(double currentSecs) const
{
    const double interval = getQuantizeIntervalSecs();
    if (interval <= 0.0 || player == nullptr) return currentSecs;

    const auto& grid = player->getBeatGrid();
    const double offset = grid.gridOffsetSecs;
    const double relative = currentSecs - offset;
    const double steps = std::floor(relative / interval) + 1.0;
    const double boundary = offset + steps * interval;
    return juce::jmax(currentSecs, boundary);
}

double DeckController::snapToNearestBeatRel(double relPos) const
{
    if (player == nullptr) return relPos;
    const double len = player->getLengthInSeconds();
    const double bpm = player->getDetectedBpm();
    if (len <= 0.0 || bpm <= 0.0) return relPos;

    const auto& grid = player->getBeatGrid();
    const double beatSecs = 60.0 / bpm;
    const double curSecs = relPos * len;
    const double n = std::round((curSecs - grid.gridOffsetSecs) / beatSecs);
    const double snapped = grid.gridOffsetSecs + n * beatSecs;
    return juce::jlimit(0.0, 1.0, snapped / len);
}

void DeckController::queueOrExecute(const Action& action, float hotCueHue)
{
    if (pendingAction.valid && pendingAction.action.id == action.id
        && pendingAction.action.index == action.index)
    {
        clearPendingAction();
        return;
    }

    const double interval = getQuantizeIntervalSecs();
    if (interval <= 0.0 || player == nullptr || ! player->isPlaying())
    {
        clearPendingAction();
        executeActionImmediate(action, hotCueHue);
        return;
    }

    clearPendingAction();
    const double currentSecs  = player->getPositionRelative() * player->getLengthInSeconds();
    const double nextBoundary = getNextQuantizeBoundarySecs(currentSecs);
    const double sr           = juce::jmax(0.0001, player->getSpeedRatio());
    const double now          = juce::Time::getMillisecondCounterHiRes() / 1000.0;

    pendingAction.valid          = true;
    pendingAction.action         = action;
    pendingAction.fireAtRealTime = now + (nextBoundary - currentSecs) / sr;
    pendingAction.hotCueHue      = hotCueHue;
    if (onPendingActionChanged)
        onPendingActionChanged();
}

void DeckController::executeActionImmediate(const Action& action, float hotCueHue)
{
    if (player == nullptr) return;

    switch (action.id)
    {
        case ActionId::PlayPause:
            if (player->isPlaying())
            {
                player->stop();
            }
            else
            {
                if (player->getPositionRelative() >= kEndOfTrackRelPos)
                    player->setPositionRelative(transportCuePos >= 0.0 ? transportCuePos : 0.0);
                player->start();
            }
            break;
        case ActionId::HotCue:
        {
            const int idx = action.index;
            if (idx < 0 || idx >= kNumHotCues) break;
            if (hotCues[idx].isSet())
            {
                player->setPositionRelative(hotCues[idx].relativePos);
                if (! player->isPlaying())
                    player->start();
            }
            else
            {
                hotCues[idx].relativePos = player->getPositionRelative();
                hotCues[idx].hue         = hotCueHue;
                if (onHotCuesChanged) onHotCuesChanged();
                if (onSaveHotCues) onSaveHotCues();
            }
            break;
        }
        case ActionId::LoopIn:
            player->setLoopIn();
            if (onSaveHotCues) onSaveHotCues();
            break;
        case ActionId::LoopOut:
            player->setLoopOut();
            if (onSaveHotCues) onSaveHotCues();
            break;
        case ActionId::LoopHalve:
            player->halveLoop();
            if (onSaveHotCues) onSaveHotCues();
            break;
        case ActionId::LoopDouble:
            player->doubleLoop();
            if (onSaveHotCues) onSaveHotCues();
            break;
        case ActionId::BeatJump:
            player->beatJump(action.index);
            break;
        default:
            break;
    }
}

} // namespace Control
