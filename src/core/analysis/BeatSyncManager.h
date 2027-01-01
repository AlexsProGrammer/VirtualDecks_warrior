#pragma once

#include <JuceHeader.h>
#include <functional>
#include "BeatMath.h"
#include "../audio/DJAudioPlayer.h"

class DeckGUI;

//==============================================================================

/**
 * Definition of BeatSyncManager
 *
 * Coordinates beat-sync between the two DJ decks. Holds master/slave state,
 * computes BPM-matching speed ratios (with half/double aware resolution),
 * continuously tracks phase every 10 ms with a gentle ±0.5% PLL correction
 * (jumping once on the next beat if drift exceeds 30 ms), handles automatic
 * master selection/handoff, per-deck latency compensation, phase-offset
 * nudging, and optional tempo-only sync.
 */
class BeatSyncManager : public juce::Timer {
public:
	//==============================================================================

	enum class MasterDeck { None, Deck1, Deck2 };

	/// Single unified sync tempo ratio limits (Plan 09, H21).
	static constexpr double kSyncMinSpeed = 0.5;
	static constexpr double kSyncMaxSpeed = 2.0;

	/// Phase-locked loop constants (Plan 09, H21).
	static constexpr int    kTimerIntervalMs        = 10;
	static constexpr double kMaxPhaseCorrectionFrac = 0.005; // ±0.5 %
	static constexpr double kDriftThresholdMs       = 30.0;

	//==============================================================================

	BeatSyncManager();
	~BeatSyncManager() override;

	//==============================================================================

	void setDeck(int idx, DJAudioPlayer* player, DeckGUI* deckGUI);

	/// Optional UI-free notification callback (used in unit tests / controllers).
	std::function<void()> onStateChanged;

	//==============================================================================

	MasterDeck getMaster() const;
	bool isMaster(int deckIdx) const;
	void setMaster(MasterDeck which);

	//==============================================================================

	bool isSynced(int deckIdx) const;
	bool engageSync(int slaveDeckIdx);
	void disengageSync(int slaveDeckIdx);

	//==============================================================================

	double getSlaveMultiplier(int deckIdx) const;
	void setSlaveMultiplier(int deckIdx, double mult);

	/// Sync tempo only (user aligns beat phase by hand).
	void setTempoOnly(int deckIdx, bool enabled);
	bool isTempoOnly(int deckIdx) const;

	/// Shift a synced deck's target phase offset (e.g. from nudging).
	void nudgePhaseOffsetBeats(int deckIdx, double deltaBeats);
	double getPhaseOffsetBeats(int deckIdx) const;

	/// Per-deck processing latency compensation in milliseconds (e.g. key lock).
	void setDeckLatencyMs(int deckIdx, double ms);
	double getDeckLatencyMs(int deckIdx) const;

	//==============================================================================

	double getTargetBpm(int deckIdx) const;

	/// Short status string: "", "MASTER", "SYNCED", "DRIFTING", "TEMPO", "NO BPM", "OUT OF RANGE".
	juce::String getStatus(int deckIdx) const;

	/// Last measured phase error in milliseconds (slave relative to master).
	double getPhaseErrorMs(int deckIdx) const;

	//==============================================================================

	void onTrackLoaded(int deckIdx);
	void onBpmUpdated(int deckIdx);

	/// Notify manager after a hot cue, beat jump, or loop jump on a deck.
	void onAfterJump(int deckIdx);

	/// Re-align a synced slave deck to the master immediately (e.g. on Play).
	void realignIfSynced(int deckIdx);

	/// Public deterministic PLL step (called by the 10 ms timer and by unit tests).
	void tickSync();

	//==============================================================================

	void setSnapBeats(int beats);
	int getSnapBeats() const;

private:
	//==============================================================================

	void timerCallback() override;

	/// Compute the wrapped phase error (in slave beats) between slave and master,
	/// respecting slaveMultiplier, phaseOffsetBeats, and per-deck latency.
	double computePhaseErrorBeats(int slaveDeckIdx, double windowBeats) const;

	/// Apply speed ratio (plus optional PLL correction) to the given slave.
	void applySlaveSpeed(int slaveDeckIdx, double correctionFrac = 0.0);

	/// Snap the given slave's playhead to phase-align with the master,
	/// respecting half/double multiplier, phase offset, and latency.
	void phaseAlignSlave(int slaveDeckIdx);

	/// Compute the base speed ratio required for the slave to match the master.
	double computeSpeedRatio(int slaveDeckIdx) const;

	/// Pick a multiplier (0.5, 1.0, 2.0) so the resulting ratio lands closest
	/// to 1.0 within [kSyncMinSpeed, kSyncMaxSpeed].
	static double autoResolveMultiplier(double masterBpm, double slaveBpm);

	/// If the master stops or is replaced, hand mastership to the other playing deck.
	void checkMasterHandoff();

	void refreshDeckUIs();

	int masterIndex() const;
	static int otherIndex(int idx);

	/// Speed-change epsilon to avoid redundant atomic writes.
	static constexpr double kSpeedEpsilon = 1e-5;

	//==============================================================================

	DJAudioPlayer*  players[2]          = { nullptr, nullptr };
	DeckGUI*        deckGUIs[2]         = { nullptr, nullptr };
	MasterDeck      currentMaster       = MasterDeck::None;
	bool            syncEngaged[2]      = { false, false };
	bool            tempoOnly[2]        = { false, false };
	double          slaveMultiplier[2]  = { 1.0, 1.0 };
	double          phaseOffsetBeats[2] = { 0.0, 0.0 };
	double          deckLatencyMs[2]    = { 0.0, 0.0 };
	double          lastAppliedSpeed[2] = { 0.0, 0.0 };
	double          lastPhaseErrorMs[2] = { 0.0, 0.0 };
	juce::String    statusText[2];
	bool            pendingRealign[2]   = { false, false };
	bool            pendingBeatJumpAlign[2] = { false, false };
	int             snapBeats           = 4;

	JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(BeatSyncManager)
};
