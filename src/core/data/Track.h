
#pragma once
#include <JuceHeader.h>
#include <cmath>

/**
 * Format a duration or position in seconds as "M:SS" or "H:MM:SS" using
 * whole-number arithmetic so durations >= 1 hour never wrap seconds (Plan 13, M22).
 */
inline juce::String formatTime(double seconds)
{
	if (! std::isfinite(seconds))
		return "0:00";
	const int total = juce::jmax(0, (int) std::floor(seconds));
	const int h = total / 3600;
	const int m = (total / 60) % 60;
	const int s = total % 60;
	return h > 0 ? juce::String::formatted("%d:%02d:%02d", h, m, s)
	             : juce::String::formatted("%d:%02d", m, s);
}

/**
 * Definition of a track struct
 *
 * A track object that is representative of a custom audio file,
 * containing a title string, song length double, url of audio file,
 * as well as a double to string conversion function of song lengths.
 *
 */
struct track {

	//==============================================================================

	/// Title of song
	juce::String title;

	/// Length of song in seconds
	double lengthInSeconds = 0.0;

	/// juce::URL of the track object
	juce::URL url;

	/// Identity hash of track
	juce::String identity;

	/// Content-based file hash for persistent data retrieval
	juce::String fileHash;

	/// Detected or cached BPM (0.0 if unknown/pending)
	double bpm = 0.0;

	/// Audio tag metadata (Plan 11, H38)
	juce::String artist;
	juce::String album;
	juce::String genre;
	juce::String key;

	/// Runtime flag: true when a background existence check found the file missing
	bool fileMissing = false;

	//==============================================================================

	/**
		* Converts a Song length/position in seconds into string format
		*
		* @param Song length/position in seconds
		* @param If given function is called regularly
		* @return A song length in a string format
	*/
	static std::string getLengthString(double songLength, bool regularUpdate = false) {
		if (! std::isfinite(songLength) || songLength < 0.0)
			songLength = 0.0;

		if (! regularUpdate)
			return formatTime(songLength).toStdString();

		const int totalCenti = juce::jmax(0, (int) std::floor(songLength * 100.0 + 1e-6));
		const int totalSecs  = totalCenti / 100;
		const int centi      = totalCenti % 100;
		const int min        = (totalSecs / 60) % 60;
		const int sec        = totalSecs % 60;

		return juce::String::formatted("%02d:%02d:%02d", min, sec, centi).toStdString();
	};

	//==============================================================================
};
