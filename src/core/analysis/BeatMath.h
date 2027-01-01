#pragma once

#include <cmath>
#include <cstdint>
#include "BeatGrid.h"

/**
 * Immutable beat-grid snapshot shared with the audio thread via an atomic
 * pointer so tempo and first-beat offset are always read together as one unit.
 */
struct BeatGridSnapshot
{
	double   bpm           = 0.0;
	double   firstBeatSecs = 0.0;
	int      beatsPerBar   = 4;
	uint64_t version       = 0;

	bool isValid() const noexcept
	{
		return isPlausibleBpm(bpm) && std::isfinite(firstBeatSecs) && beatsPerBar > 0;
	}
};

/**
 * Single shared helper for all beat-grid math (seconds <-> beats, boundaries,
 * bar position, quantize divisions). Header-only, allocation-free, safe on
 * the audio thread.
 */
struct BeatMath
{
	static constexpr double kMinBpm      = 20.0;
	static constexpr double kMaxBpm      = 400.0;
	static constexpr double kEpsilon     = 1e-9;

	static bool isValidBpm(double bpm) noexcept
	{
		return isPlausibleBpm(bpm);
	}

	static double secondsPerBeat(double bpm) noexcept
	{
		return isValidBpm(bpm) ? (60.0 / bpm) : 0.0;
	}

	static double secondsToBeat(double secs, double bpm, double firstBeatSecs) noexcept
	{
		if (! isValidBpm(bpm) || ! std::isfinite(secs) || ! std::isfinite(firstBeatSecs))
			return 0.0;
		return (secs - firstBeatSecs) * (bpm / 60.0);
	}

	static double secondsToBeat(double secs, const BeatGridSnapshot& grid) noexcept
	{
		return secondsToBeat(secs, grid.bpm, grid.firstBeatSecs);
	}

	static double beatToSeconds(double beat, double bpm, double firstBeatSecs) noexcept
	{
		if (! isValidBpm(bpm) || ! std::isfinite(beat) || ! std::isfinite(firstBeatSecs))
			return 0.0;
		return firstBeatSecs + beat * (60.0 / bpm);
	}

	static double beatToSeconds(double beat, const BeatGridSnapshot& grid) noexcept
	{
		return beatToSeconds(beat, grid.bpm, grid.firstBeatSecs);
	}

	/// Wrap any beat value into [0, windowBeats).
	static double wrapPositive(double value, double windowBeats) noexcept
	{
		if (! std::isfinite(value) || ! std::isfinite(windowBeats) || windowBeats <= 0.0)
			return 0.0;
		double r = std::fmod(value, windowBeats);
		if (r < 0.0)
			r += windowBeats;
		if (r >= windowBeats)
			r = 0.0;
		return r;
	}

	/// Position within the bar in [0, beatsPerBar).
	static double positionInBar(double beat, int beatsPerBar = 4) noexcept
	{
		if (beatsPerBar <= 0)
			return 0.0;
		return wrapPositive(beat, static_cast<double>(beatsPerBar));
	}

	/// Next boundary strictly after currentBeat (snapped to divisionBeats grid).
	static double nextBoundaryBeat(double currentBeat, double divisionBeats) noexcept
	{
		if (! std::isfinite(currentBeat) || ! std::isfinite(divisionBeats) || divisionBeats <= 0.0)
			return currentBeat;
		const double step = std::floor((currentBeat / divisionBeats) + kEpsilon) + 1.0;
		return step * divisionBeats;
	}

	/// Nearest boundary to currentBeat on the divisionBeats grid.
	static double nearestBoundaryBeat(double currentBeat, double divisionBeats) noexcept
	{
		if (! std::isfinite(currentBeat) || ! std::isfinite(divisionBeats) || divisionBeats <= 0.0)
			return currentBeat;
		const double step = std::round(currentBeat / divisionBeats);
		return step * divisionBeats;
	}

	static double nextBoundarySeconds(double currentSecs, double bpm, double firstBeatSecs, double divisionBeats) noexcept
	{
		if (! isValidBpm(bpm) || divisionBeats <= 0.0)
			return currentSecs;
		const double curBeat = secondsToBeat(currentSecs, bpm, firstBeatSecs);
		return beatToSeconds(nextBoundaryBeat(curBeat, divisionBeats), bpm, firstBeatSecs);
	}

	static double nearestBoundarySeconds(double currentSecs, double bpm, double firstBeatSecs, double divisionBeats) noexcept
	{
		if (! isValidBpm(bpm) || divisionBeats <= 0.0)
			return currentSecs;
		const double curBeat = secondsToBeat(currentSecs, bpm, firstBeatSecs);
		return beatToSeconds(nearestBoundaryBeat(curBeat, divisionBeats), bpm, firstBeatSecs);
	}

	/// Wrapped signed phase error (slaveBeat - masterBeat) in [-window/2, +window/2).
	static double signedPhaseError(double slavePhase, double masterPhase, double windowBeats) noexcept
	{
		if (! std::isfinite(windowBeats) || windowBeats <= 0.0)
			return 0.0;
		double err = std::fmod(slavePhase - masterPhase, windowBeats);
		const double half = windowBeats * 0.5;
		while (err > half)  err -= windowBeats;
		while (err < -half) err += windowBeats;
		return err;
	}

	/**
	 * Map the simplified Plan 09 quantize ComboBox ID to beats:
	 *   1 = Off     (0.0)
	 *   2 = 1 Bar   (4.0)
	 *   3 = 1/2 Bar (2.0)
	 *   4 = 1 Beat  (1.0)
	 *   5 = 1/2     (0.5)
	 *   6 = 1/4     (0.25)
	 *   7 = 1/8     (0.125)
	 */
	static double quantizeComboIdToBeats(int comboId) noexcept
	{
		switch (comboId)
		{
			case 2:  return 4.0;
			case 3:  return 2.0;
			case 4:  return 1.0;
			case 5:  return 0.5;
			case 6:  return 0.25;
			case 7:  return 0.125;
			default: return 0.0;
		}
	}

	static const char* quantizeComboIdToLabel(int comboId) noexcept
	{
		switch (comboId)
		{
			case 2:  return "1 Bar";
			case 3:  return "1/2 Bar";
			case 4:  return "1 Beat";
			case 5:  return "1/2 Beat";
			case 6:  return "1/4 Beat";
			case 7:  return "1/8 Beat";
			default: return "Off";
		}
	}
};
