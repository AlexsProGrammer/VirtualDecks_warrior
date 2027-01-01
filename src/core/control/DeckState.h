#pragma once

#include <array>

namespace Control
{

/// Unified transport state per deck (H10).
/// Derived directly from the audio engine and controller state.
enum class TransportState
{
    Empty,
    Loading,
    Stopped,
    Playing,
    Previewing,
    Ended
};

/// Value-based hot cue entry (replaces raw button-pointer maps).
struct CuePoint
{
    double relativePos = -1.0; // 0..1, negative = unset
    float  hue         = 0.0f; // 0..1 HSL hue

    bool isSet() const noexcept { return relativePos >= 0.0 && relativePos <= 1.0; }
    void clear() noexcept       { relativePos = -1.0; hue = 0.0f; }
};

/// Read-only snapshot of a deck's state used by UI and MIDI LEDs.
struct DeckState
{
    TransportState transport              = TransportState::Empty;
    bool           playQueuedWhileLoading = false;

    double positionRelative = 0.0;
    double lengthSeconds    = 0.0;
    float  rmsLevel         = -100.0f;
    bool   clipping         = false;

    double speedRatio  = 1.0;
    bool   keyLockOn   = false;
    double detectedBpm = 0.0;
    double currentBpm  = 0.0;
    double trimDb      = 0.0;

    double eqLow  = 1.0;
    double eqMid  = 1.0;
    double eqHigh = 1.0;
    double filter = 0.0;

    double loopInRelative  = -1.0;
    double loopOutRelative = -1.0;
    bool   loopActive      = false;

    double transportCuePos = -1.0;
    bool   cuePreviewing   = false;
    bool   headphoneCueOn  = false;
    bool   inHeadphones    = false;

    bool synced        = false;
    bool master        = false;
    int  quantizeIndex = 1; // 1 = Off

    bool   beatFxOn       = false;
    double beatFxWet      = 1.0;
    int    beatFxIndex    = 0;
    int    beatFxDivision = 2;

    std::array<CuePoint, 6> hotCues {};

    bool isPlaying() const noexcept
    {
        return transport == TransportState::Playing || transport == TransportState::Previewing;
    }

    bool shouldShowPlaying() const noexcept
    {
        return transport == TransportState::Playing
            || (transport == TransportState::Loading && playQueuedWhileLoading);
    }
};

} // namespace Control
