#pragma once

#include <JuceHeader.h>
#include <functional>

/**
 * Utility for computing a stable, content-based hash of an audio file.
 *
 * Plan 10 (M13):
 *   - `computeHash` hashes only the audio byte range (skipping ID3v2/ID3v1/APE
 *     tags on MP3, metadata blocks on FLAC, and non-`mdat` atoms on MP4/M4A)
 *     and prefixes the hex result with `"a2-"`. Editing tags therefore keeps
 *     cues, loops and beat grids linked to the track.
 *   - `computeLegacyHash` preserves the old v1 hash (first+last 64 KB of the
 *     whole file + total size, no prefix) so existing trackdata can be
 *     migrated gradually on first access.
 */
class FileHasher {
public:
	/// Prefix identifying audio-only v2 hashes (no colon for Windows filenames).
	static constexpr const char* kAudioHashPrefix = "a2-";

	/**
	 * Compute the audio-only v2 hash of the given file (synchronous).
	 * Returns `"a2-<hex>"`, or empty string on failure.
	 */
	static juce::String computeHash(const juce::File& file);

	/**
	 * Compute the legacy v1 hash (first+last 64 KB of raw file + file size).
	 * Used only to migrate existing `~/.otodecks/trackdata/<hash>.json` files.
	 */
	static juce::String computeLegacyHash(const juce::File& file);

	/**
	 * Asynchronously compute the audio-only v2 hash on BackgroundJobs' hash pool.
	 * The callback is invoked on the message thread once the hash is ready.
	 */
	static void computeHashAsync(juce::File file,
	                             std::function<void(juce::String)> onDone);

	/**
	 * Determine the byte range [outStart, outEnd) containing audio payload
	 * for common formats (MP3, FLAC, MP4/M4A). Falls back to [0, fileSize).
	 */
	static bool computeAudioRange(const juce::File& file,
	                              juce::int64& outStart,
	                              juce::int64& outEnd);
};
