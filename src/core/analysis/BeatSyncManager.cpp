#include "BeatSyncManager.h"
#ifndef VD_HEADLESS_TESTS
#include "../../ui/decks/DeckGUI.h"
#endif

//==============================================================================

BeatSyncManager::BeatSyncManager()
{
	startTimer(kTimerIntervalMs);
}

BeatSyncManager::~BeatSyncManager()
{
	stopTimer();
}

//==============================================================================

void BeatSyncManager::setDeck(int idx, DJAudioPlayer* player, DeckGUI* deckGUI)
{
	if (idx < 0 || idx > 1) return;
	players[idx]  = player;
	deckGUIs[idx] = deckGUI;
}

//==============================================================================

BeatSyncManager::MasterDeck BeatSyncManager::getMaster() const
{
	return currentMaster;
}

bool BeatSyncManager::isMaster(int deckIdx) const
{
	if (deckIdx == 0) return currentMaster == MasterDeck::Deck1;
	if (deckIdx == 1) return currentMaster == MasterDeck::Deck2;
	return false;
}

void BeatSyncManager::setMaster(MasterDeck which)
{
	if (currentMaster == which) return;

	int newMasterIdx = -1;
	if (which == MasterDeck::Deck1) newMasterIdx = 0;
	else if (which == MasterDeck::Deck2) newMasterIdx = 1;

	if (newMasterIdx >= 0 && syncEngaged[newMasterIdx])
		disengageSync(newMasterIdx);

	// Clear stale "MASTER" status from previous master.
	for (int i = 0; i < 2; ++i)
	{
		if (i != newMasterIdx && statusText[i] == "MASTER")
			statusText[i] = "";
	}

	currentMaster = which;
	if (newMasterIdx >= 0)
		statusText[newMasterIdx] = "MASTER";

	// Re-target any currently engaged slaves to the new master.
	for (int i = 0; i < 2; ++i)
	{
		if (syncEngaged[i] && i != newMasterIdx)
			applySlaveSpeed(i, 0.0);
	}

	refreshDeckUIs();
}

//==============================================================================

bool BeatSyncManager::isSynced(int deckIdx) const
{
	if (deckIdx < 0 || deckIdx > 1) return false;
	return syncEngaged[deckIdx];
}

bool BeatSyncManager::engageSync(int slaveDeckIdx)
{
	if (slaveDeckIdx < 0 || slaveDeckIdx > 1) return false;

	// Plan 09 (H21): If there is no master, pick the other deck if it is
	// playing; otherwise this deck becomes the master.
	if (currentMaster == MasterDeck::None)
	{
		const int other = otherIndex(slaveDeckIdx);
		if (players[other] != nullptr && players[other]->isLoaded() && players[other]->isPlaying())
		{
			setMaster(other == 0 ? MasterDeck::Deck1 : MasterDeck::Deck2);
		}
		else
		{
			setMaster(slaveDeckIdx == 0 ? MasterDeck::Deck1 : MasterDeck::Deck2);
			return true;
		}
	}

	if (isMaster(slaveDeckIdx))
	{
		statusText[slaveDeckIdx] = "MASTER";
		refreshDeckUIs();
		return false;
	}

	const int mIdx = masterIndex();
	if (mIdx < 0 || players[mIdx] == nullptr || players[slaveDeckIdx] == nullptr)
	{
		statusText[slaveDeckIdx] = "NO BPM";
		refreshDeckUIs();
		return false;
	}

	if (! players[mIdx]->isLoaded() || ! players[slaveDeckIdx]->isLoaded())
	{
		statusText[slaveDeckIdx] = "NO BPM";
		refreshDeckUIs();
		return false;
	}

	const auto mGrid = players[mIdx]->getGridSnapshot();
	const auto sGrid = players[slaveDeckIdx]->getGridSnapshot();

	if (! mGrid.isValid() || ! sGrid.isValid())
	{
		statusText[slaveDeckIdx] = "NO BPM";
		refreshDeckUIs();
		return false;
	}

	// Auto-resolve multiplier using the single unified range [0.5, 2.0].
	slaveMultiplier[slaveDeckIdx] = autoResolveMultiplier(mGrid.bpm, sGrid.bpm);

	const double ratio = computeSpeedRatio(slaveDeckIdx);
	if (ratio < kSyncMinSpeed - 1e-9 || ratio > kSyncMaxSpeed + 1e-9)
	{
		statusText[slaveDeckIdx] = "OUT OF RANGE";
		refreshDeckUIs();
		return false;
	}

	syncEngaged[slaveDeckIdx]          = true;
	phaseOffsetBeats[slaveDeckIdx]     = 0.0;
	pendingBeatJumpAlign[slaveDeckIdx] = false;
	statusText[slaveDeckIdx]           = tempoOnly[slaveDeckIdx] ? "TEMPO" : "SYNCED";

	applySlaveSpeed(slaveDeckIdx, 0.0);

	if (! tempoOnly[slaveDeckIdx])
	{
		phaseAlignSlave(slaveDeckIdx);
		pendingRealign[slaveDeckIdx] = true;
	}

	refreshDeckUIs();
	return true;
}

void BeatSyncManager::disengageSync(int slaveDeckIdx)
{
	if (slaveDeckIdx < 0 || slaveDeckIdx > 1) return;
	if (! syncEngaged[slaveDeckIdx]) return;

	syncEngaged[slaveDeckIdx]          = false;
	lastAppliedSpeed[slaveDeckIdx]     = 0.0;
	lastPhaseErrorMs[slaveDeckIdx]     = 0.0;
	pendingRealign[slaveDeckIdx]       = false;
	pendingBeatJumpAlign[slaveDeckIdx] = false;
	phaseOffsetBeats[slaveDeckIdx]     = 0.0;
	statusText[slaveDeckIdx]           = isMaster(slaveDeckIdx) ? "MASTER" : "";
	refreshDeckUIs();
}

//==============================================================================

double BeatSyncManager::getSlaveMultiplier(int deckIdx) const
{
	if (deckIdx < 0 || deckIdx > 1) return 1.0;
	return slaveMultiplier[deckIdx];
}

void BeatSyncManager::setSlaveMultiplier(int deckIdx, double mult)
{
	if (deckIdx < 0 || deckIdx > 1) return;
	if (mult != 0.5 && mult != 1.0 && mult != 2.0) return;

	slaveMultiplier[deckIdx] = mult;

	if (syncEngaged[deckIdx])
	{
		const double ratio = computeSpeedRatio(deckIdx);
		if (ratio < kSyncMinSpeed - 1e-9 || ratio > kSyncMaxSpeed + 1e-9)
		{
			statusText[deckIdx] = "OUT OF RANGE";
		}
		else
		{
			statusText[deckIdx] = tempoOnly[deckIdx] ? "TEMPO" : "SYNCED";
			applySlaveSpeed(deckIdx, 0.0);
			if (! tempoOnly[deckIdx])
				phaseAlignSlave(deckIdx);
		}
	}
	refreshDeckUIs();
}

void BeatSyncManager::setTempoOnly(int deckIdx, bool enabled)
{
	if (deckIdx < 0 || deckIdx > 1) return;
	tempoOnly[deckIdx] = enabled;
	if (syncEngaged[deckIdx])
		statusText[deckIdx] = enabled ? "TEMPO" : "SYNCED";
	refreshDeckUIs();
}

bool BeatSyncManager::isTempoOnly(int deckIdx) const
{
	if (deckIdx < 0 || deckIdx > 1) return false;
	return tempoOnly[deckIdx];
}

void BeatSyncManager::nudgePhaseOffsetBeats(int deckIdx, double deltaBeats)
{
	if (deckIdx < 0 || deckIdx > 1) return;
	if (! std::isfinite(deltaBeats)) return;
	phaseOffsetBeats[deckIdx] += deltaBeats;
}

double BeatSyncManager::getPhaseOffsetBeats(int deckIdx) const
{
	if (deckIdx < 0 || deckIdx > 1) return 0.0;
	return phaseOffsetBeats[deckIdx];
}

void BeatSyncManager::setDeckLatencyMs(int deckIdx, double ms)
{
	if (deckIdx < 0 || deckIdx > 1) return;
	deckLatencyMs[deckIdx] = std::isfinite(ms) ? ms : 0.0;
}

double BeatSyncManager::getDeckLatencyMs(int deckIdx) const
{
	if (deckIdx < 0 || deckIdx > 1) return 0.0;
	return deckLatencyMs[deckIdx];
}

//==============================================================================

double BeatSyncManager::getTargetBpm(int deckIdx) const
{
	if (deckIdx < 0 || deckIdx > 1) return 0.0;
	if (! syncEngaged[deckIdx])     return 0.0;
	const int mIdx = masterIndex();
	if (mIdx < 0 || players[mIdx] == nullptr) return 0.0;
	return players[mIdx]->getCurrentBpm();
}

juce::String BeatSyncManager::getStatus(int deckIdx) const
{
	if (deckIdx < 0 || deckIdx > 1) return {};
	return statusText[deckIdx];
}

double BeatSyncManager::getPhaseErrorMs(int deckIdx) const
{
	if (deckIdx < 0 || deckIdx > 1) return 0.0;
	return lastPhaseErrorMs[deckIdx];
}

//==============================================================================

void BeatSyncManager::onTrackLoaded(int deckIdx)
{
	if (deckIdx < 0 || deckIdx > 1) return;

	if (syncEngaged[deckIdx])
		disengageSync(deckIdx);

	// Plan 09 (H21): if the master is replaced, hand mastership to the other
	// playing deck (keeping its tempo) instead of dropping sync blindly.
	if (isMaster(deckIdx))
	{
		const int other = otherIndex(deckIdx);
		if (players[other] != nullptr && players[other]->isLoaded() && players[other]->isPlaying())
		{
			setMaster(other == 0 ? MasterDeck::Deck1 : MasterDeck::Deck2);
		}
		else
		{
			if (syncEngaged[other])
				disengageSync(other);
			setMaster(MasterDeck::None);
		}
	}

	slaveMultiplier[deckIdx]      = 1.0;
	lastAppliedSpeed[deckIdx]     = 0.0;
	lastPhaseErrorMs[deckIdx]     = 0.0;
	phaseOffsetBeats[deckIdx]     = 0.0;
	pendingRealign[deckIdx]       = false;
	pendingBeatJumpAlign[deckIdx] = false;
	statusText[deckIdx]           = isMaster(deckIdx) ? "MASTER" : "";
	refreshDeckUIs();
}

void BeatSyncManager::onBpmUpdated(int deckIdx)
{
	if (deckIdx < 0 || deckIdx > 1) return;

	if (syncEngaged[deckIdx] && (statusText[deckIdx] == "OUT OF RANGE" || statusText[deckIdx] == "NO BPM"))
	{
		const int mIdx = masterIndex();
		if (mIdx >= 0 && players[mIdx] != nullptr && players[deckIdx] != nullptr)
		{
			const auto mGrid = players[mIdx]->getGridSnapshot();
			const auto sGrid = players[deckIdx]->getGridSnapshot();
			if (mGrid.isValid() && sGrid.isValid())
			{
				slaveMultiplier[deckIdx] = autoResolveMultiplier(mGrid.bpm, sGrid.bpm);
				const double ratio = computeSpeedRatio(deckIdx);
				if (ratio >= kSyncMinSpeed - 1e-9 && ratio <= kSyncMaxSpeed + 1e-9)
				{
					statusText[deckIdx] = tempoOnly[deckIdx] ? "TEMPO" : "SYNCED";
					applySlaveSpeed(deckIdx, 0.0);
					if (! tempoOnly[deckIdx])
						phaseAlignSlave(deckIdx);
				}
			}
		}
	}
	refreshDeckUIs();
}

void BeatSyncManager::onAfterJump(int deckIdx)
{
	if (deckIdx < 0 || deckIdx > 1) return;
	if (! syncEngaged[deckIdx] || tempoOnly[deckIdx]) return;
	pendingBeatJumpAlign[deckIdx] = true;
}

void BeatSyncManager::realignIfSynced(int deckIdx)
{
	if (deckIdx < 0 || deckIdx > 1) return;
	if (! syncEngaged[deckIdx] || tempoOnly[deckIdx]) return;
	phaseAlignSlave(deckIdx);
	pendingRealign[deckIdx]       = false;
	pendingBeatJumpAlign[deckIdx] = false;
}

//==============================================================================

void BeatSyncManager::timerCallback()
{
	tickSync();
}

void BeatSyncManager::tickSync()
{
	checkMasterHandoff();

	const int mIdx = masterIndex();
	if (mIdx < 0 || players[mIdx] == nullptr)
		return;

	for (int i = 0; i < 2; ++i)
	{
		if (i == mIdx || ! syncEngaged[i] || players[i] == nullptr)
			continue;

		const bool bothPlaying = players[mIdx]->isPlaying() && players[i]->isPlaying();

		if (pendingRealign[i])
		{
			pendingRealign[i] = false;
			if (! tempoOnly[i])
				phaseAlignSlave(i);
		}

		if (tempoOnly[i] || ! bothPlaying)
		{
			lastPhaseErrorMs[i] = 0.0;
			applySlaveSpeed(i, 0.0);
			continue;
		}

		// Measure phase error in master-time beats (scaled by slaveMultiplier).
		const double errBeats = computePhaseErrorBeats(i, 1.0);
		const double masterEffBpm = players[mIdx]->getCurrentBpm();
		const double spb = BeatMath::secondsPerBeat(masterEffBpm);
		const double errMs = errBeats * spb * 1000.0;
		lastPhaseErrorMs[i] = errMs;

		if (pendingBeatJumpAlign[i])
		{
			pendingBeatJumpAlign[i] = false;
			phaseAlignSlave(i);
			lastPhaseErrorMs[i] = 0.0;
			applySlaveSpeed(i, 0.0);
			if (statusText[i] != "SYNCED")
			{
				statusText[i] = "SYNCED";
				refreshDeckUIs();
			}
			continue;
		}

		if (std::abs(errMs) > kDriftThresholdMs)
		{
			// Plan 09 (H21): > 30 ms drift -> show DRIFTING and jump once on the next beat
			// instead of bending audibly for a long time.
			if (statusText[i] != "DRIFTING")
			{
				statusText[i] = "DRIFTING";
				refreshDeckUIs();
			}
			phaseAlignSlave(i);
			applySlaveSpeed(i, 0.0);
			continue;
		}

		// Small error (<= 30 ms): proportional PLL tempo correction capped at ±0.5 %.
		// Negative errBeats means slave is behind master -> speed up slightly.
		const double correction = juce::jlimit(-kMaxPhaseCorrectionFrac,
		                                       kMaxPhaseCorrectionFrac,
		                                       -errBeats * 0.25);
		applySlaveSpeed(i, correction);

		if (statusText[i] != "SYNCED")
		{
			statusText[i] = "SYNCED";
			refreshDeckUIs();
		}
	}
}

void BeatSyncManager::checkMasterHandoff()
{
	const int mIdx = masterIndex();
	if (mIdx < 0 || players[mIdx] == nullptr)
		return;

	// If the current master stopped while the other deck is playing, hand
	// mastership to the playing deck and keep its current tempo.
	if (! players[mIdx]->isPlaying())
	{
		const int other = otherIndex(mIdx);
		if (players[other] != nullptr && players[other]->isLoaded() && players[other]->isPlaying())
		{
			setMaster(other == 0 ? MasterDeck::Deck1 : MasterDeck::Deck2);
		}
	}
}

//==============================================================================

double BeatSyncManager::computePhaseErrorBeats(int slaveDeckIdx, double windowBeats) const
{
	const int mIdx = masterIndex();
	if (mIdx < 0 || players[mIdx] == nullptr || players[slaveDeckIdx] == nullptr)
		return 0.0;

	const auto mGrid = players[mIdx]->getGridSnapshot();
	const auto sGrid = players[slaveDeckIdx]->getGridSnapshot();
	if (! mGrid.isValid() || ! sGrid.isValid())
		return 0.0;

	const double mLatSecs = deckLatencyMs[mIdx] * 0.001;
	const double sLatSecs = deckLatencyMs[slaveDeckIdx] * 0.001;

	const double mPosSecs = players[mIdx]->getCurrentPositionSeconds() - mLatSecs;
	const double sPosSecs = players[slaveDeckIdx]->getCurrentPositionSeconds() - sLatSecs;

	const double mult = slaveMultiplier[slaveDeckIdx] > 0.0 ? slaveMultiplier[slaveDeckIdx] : 1.0;

	const double mBeats = BeatMath::secondsToBeat(mPosSecs, mGrid);
	// Respect half/double multiplier: slave's raw beat rate relative to master is scaled by mult.
	const double sBeatsEff = BeatMath::secondsToBeat(sPosSecs, sGrid) * mult - phaseOffsetBeats[slaveDeckIdx];

	return BeatMath::signedPhaseError(sBeatsEff, mBeats, windowBeats);
}

void BeatSyncManager::applySlaveSpeed(int slaveDeckIdx, double correctionFrac)
{
	if (slaveDeckIdx < 0 || slaveDeckIdx > 1) return;
	if (players[slaveDeckIdx] == nullptr)     return;

	const double baseRatio = computeSpeedRatio(slaveDeckIdx);
	if (baseRatio <= 0.0) return;

	if (baseRatio < kSyncMinSpeed - 1e-9 || baseRatio > kSyncMaxSpeed + 1e-9)
	{
		if (statusText[slaveDeckIdx] != "OUT OF RANGE")
		{
			statusText[slaveDeckIdx] = "OUT OF RANGE";
			refreshDeckUIs();
		}
		return;
	}

	const double targetRatio = juce::jlimit(kSyncMinSpeed, kSyncMaxSpeed,
	                                        baseRatio * (1.0 + correctionFrac));

	if (std::abs(targetRatio - lastAppliedSpeed[slaveDeckIdx]) < kSpeedEpsilon)
		return;

	players[slaveDeckIdx]->setSpeed(targetRatio);
	lastAppliedSpeed[slaveDeckIdx] = targetRatio;
}

//==============================================================================

void BeatSyncManager::phaseAlignSlave(int slaveDeckIdx)
{
	if (slaveDeckIdx < 0 || slaveDeckIdx > 1) return;
	const int mIdx = masterIndex();
	if (mIdx < 0 || players[mIdx] == nullptr || players[slaveDeckIdx] == nullptr)
		return;

	const auto mGrid = players[mIdx]->getGridSnapshot();
	const auto sGrid = players[slaveDeckIdx]->getGridSnapshot();
	if (! mGrid.isValid() || ! sGrid.isValid())
		return;

	const double sLen = players[slaveDeckIdx]->getLengthInSeconds();
	if (sLen <= 0.0)
		return;

	const double mLatSecs = deckLatencyMs[mIdx] * 0.001;
	const double sLatSecs = deckLatencyMs[slaveDeckIdx] * 0.001;

	const double mPosSecs = players[mIdx]->getCurrentPositionSeconds() - mLatSecs;
	const double sPosSecs = players[slaveDeckIdx]->getCurrentPositionSeconds() - sLatSecs;

	const double N    = static_cast<double>(juce::jmax(1, snapBeats));
	const double mult = slaveMultiplier[slaveDeckIdx] > 0.0 ? slaveMultiplier[slaveDeckIdx] : 1.0;

	// Master phase in [0, N) beats, plus any user-nudged phase offset.
	const double mBeats = BeatMath::secondsToBeat(mPosSecs, mGrid);
	const double targetPhi = BeatMath::wrapPositive(mBeats + phaseOffsetBeats[slaveDeckIdx], N);

	// Respect half/double multiplier: convert slave beats into master-equivalent beats.
	const double sBeatsEff = BeatMath::secondsToBeat(sPosSecs, sGrid) * mult;
	const double newSBeatsEff = std::round((sBeatsEff - targetPhi) / N) * N + targetPhi;
	const double newSBeatsRaw = newSBeatsEff / mult;

	double newSPosSecs = BeatMath::beatToSeconds(newSBeatsRaw, sGrid) + sLatSecs;

	// If the snap landed before the start of the file, advance one window.
	if (newSPosSecs < 0.0)
		newSPosSecs += (N / mult) * BeatMath::secondsPerBeat(sGrid.bpm);

	newSPosSecs = juce::jlimit(0.0, juce::jmax(0.0, sLen - 1e-3), newSPosSecs);
	players[slaveDeckIdx]->setPosition(newSPosSecs);
}

//==============================================================================

double BeatSyncManager::computeSpeedRatio(int slaveDeckIdx) const
{
	if (slaveDeckIdx < 0 || slaveDeckIdx > 1) return 0.0;
	const int mIdx = masterIndex();
	if (mIdx < 0 || players[mIdx] == nullptr || players[slaveDeckIdx] == nullptr)
		return 0.0;

	const double masterEffectiveBpm = players[mIdx]->getCurrentBpm();
	const auto sGrid = players[slaveDeckIdx]->getGridSnapshot();
	if (masterEffectiveBpm <= 0.0 || ! sGrid.isValid())
		return 0.0;

	const double mult = slaveMultiplier[slaveDeckIdx] > 0.0 ? slaveMultiplier[slaveDeckIdx] : 1.0;
	return masterEffectiveBpm / (sGrid.bpm * mult);
}

//==============================================================================

double BeatSyncManager::autoResolveMultiplier(double masterBpm, double slaveBpm)
{
	if (masterBpm <= 0.0 || slaveBpm <= 0.0) return 1.0;

	const double candidates[3] = { 0.5, 1.0, 2.0 };
	double bestMult     = 1.0;
	double bestDistance = std::numeric_limits<double>::max();

	for (double mult : candidates)
	{
		const double ratio = masterBpm / (slaveBpm * mult);
		if (ratio < kSyncMinSpeed - 1e-9 || ratio > kSyncMaxSpeed + 1e-9)
			continue;

		const double distance = std::abs(ratio - 1.0);
		if (distance < bestDistance)
		{
			bestDistance = distance;
			bestMult     = mult;
		}
	}

	return bestMult;
}

//==============================================================================

void BeatSyncManager::refreshDeckUIs()
{
	if (onStateChanged)
		onStateChanged();

#ifndef VD_HEADLESS_TESTS
	for (int i = 0; i < 2; ++i)
	{
		if (deckGUIs[i] != nullptr)
			deckGUIs[i]->syncStateChanged();
	}
#endif
}

int BeatSyncManager::masterIndex() const
{
	if (currentMaster == MasterDeck::Deck1) return 0;
	if (currentMaster == MasterDeck::Deck2) return 1;
	return -1;
}

int BeatSyncManager::otherIndex(int idx)
{
	return idx == 0 ? 1 : 0;
}

//==============================================================================

void BeatSyncManager::setSnapBeats(int beats)
{
	if (beats != 1 && beats != 2 && beats != 4) return;
	if (snapBeats == beats) return;
	snapBeats = beats;

	for (int i = 0; i < 2; ++i)
	{
		if (syncEngaged[i] && ! tempoOnly[i])
			phaseAlignSlave(i);
	}
}

int BeatSyncManager::getSnapBeats() const
{
	return snapBeats;
}
