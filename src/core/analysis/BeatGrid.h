#pragma once

#include <JuceHeader.h>
#include <cmath>
#include <vector>

/// Returns true for finite BPM values in the plausible musical range [20, 400].
inline bool isPlausibleBpm(double bpm) noexcept
{
	return std::isfinite(bpm) && bpm >= 20.0 && bpm <= 400.0;
}

/**
 * Single constant-tempo section of a beat grid.
 *
 * Storing the grid as a list of sections prepares for future support of
 * tempo-changing tracks (live recordings, transitions).
 */
struct BeatGridSection {
	/// Start position of this section in seconds
	double startSecs = 0.0;

	/// Beats per minute (0.0 if unknown)
	double bpm = 0.0;

	/// Time position of the first beat in seconds
	double gridOffsetSecs = 0.0;
};

/**
 * Data structure representing a beat grid for a track.
 *
 * Stores BPM, the time offset of the first beat, and flags indicating
 * whether the values were manually overridden by the user.
 */
struct BeatGrid {
	/// Beats per minute (0.0 if unknown)
	double bpm = 0.0;

	/// Time position of the first beat in seconds
	double gridOffsetSecs = 0.0;

	/// True if the user manually set the BPM
	bool isManualBpm = false;

	/// True if the user manually adjusted the grid offset
	bool isManualOffset = false;

	/// True if the estimated bar downbeat (beat 1 of 4) is low-confidence
	bool downbeatUncertain = false;

	/// Grid sections (currently always contains a single constant-tempo entry)
	std::vector<BeatGridSection> sections;

	/// Keep sections[0] in sync with bpm/gridOffsetSecs.
	void syncSingleSection()
	{
		if (sections.empty())
			sections.push_back(BeatGridSection {});
		sections[0].startSecs      = 0.0;
		sections[0].bpm            = bpm;
		sections[0].gridOffsetSecs = gridOffsetSecs;
	}
};
