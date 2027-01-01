#pragma once

#include <JuceHeader.h>
#include <functional>
#include <memory>
#include <vector>
#include "../analysis/BeatGrid.h"

struct BandFrame; // forward-declared to avoid pulling WaveformBandAnalyzer.h here

/**
 * Data returned from the track data cache.
 *
 * Consolidates detected BPM, detection confidence, and the
 * beat grid (which may include manual overrides) into a single
 * structure keyed by file content hash.
 */
struct CuePoint {
	/// Relative track position for the cue (0.0 .. 1.0). -1.0 means unset.
	double relativePos = -1.0;

	/// Colour hue for the cue marker.
	float hue = 0.0f;
};

struct DetectedGridData {
	/// Auto-detected BPM (0.0 if detection failed / not yet analysed)
	double bpm = 0.0;

	/// Auto-detected first-beat offset in seconds
	double offsetSecs = 0.0;

	/// Alternative half/double tempo candidate (0.0 if none)
	double altBpm = 0.0;

	/// Confidence of the detection (0.0 to 1.0)
	double confidence = 0.0;

	/// Analysis version that produced these values (0 for legacy cache files)
	int version = 0;

	/// True if the estimated bar start (beat 1 of 4) is uncertain
	bool downbeatUncertain = false;
};

struct ManualGridData {
	/// True if the user manually overrode BPM
	bool hasBpm = false;
	double bpm = 0.0;

	/// True if the user manually overrode first-beat offset
	bool hasOffset = false;
	double offsetSecs = 0.0;

	bool hasAny() const noexcept { return hasBpm || hasOffset; }
};

struct TrackData {
	/// Current JSON schema format version (Plan 10, Step 3).
	static constexpr int kFormatVersion = 1;

	/// Current BPM analysis version. Bump when the detector improves so old
	/// tracks are re-analysed once without wiping user cues/loops/manual grids.
	static constexpr int kAnalysisVersion = 2;

	/// Analysis version that produced detectedBpm (0 for legacy cache files).
	int analysisVersion = 0;

	/// Auto-detected BPM (0.0 if not yet analysed)
	double detectedBpm = 0.0;

	/// Confidence of the detection (0.0 to 1.0)
	double confidence = 0.0;

	/// Separated detected grid metadata (H20)
	DetectedGridData detected;

	/// Optional manual grid overrides (H20)
	ManualGridData manual;

	/// Effective beat grid (manual values where present, otherwise detected)
	BeatGrid beatGrid;

	/// Recompute effective beatGrid from detected + manual overrides.
	void resolveEffectiveBeatGrid()
	{
		beatGrid.bpm            = (manual.hasBpm && isPlausibleBpm(manual.bpm))
		                          ? manual.bpm : (isPlausibleBpm(detected.bpm) ? detected.bpm : 0.0);
		beatGrid.gridOffsetSecs = manual.hasOffset ? manual.offsetSecs : detected.offsetSecs;
		beatGrid.isManualBpm    = manual.hasBpm;
		beatGrid.isManualOffset = manual.hasOffset;
		beatGrid.downbeatUncertain = manual.hasOffset ? false : detected.downbeatUncertain;
		beatGrid.syncSingleSection();

		// Keep legacy mirrors in sync
		detectedBpm     = detected.bpm;
		confidence      = detected.confidence;
		analysisVersion = detected.version;
	}

	/// Per-track hot cue metadata.
	std::array<CuePoint, 6> hotCues {};

	/// Saved loop start/end as relative positions.
	double loopInRelative = -1.0;
	double loopOutRelative = -1.0;

	/// Whether the loop was active when saved.
	bool loopActive = false;

	/// Saved transport CUE point relative position (0.0 .. 1.0). -1.0 means unset.
	double cuePointRelative = -1.0;

	/// Per-track trim gain in dB (-12.0 to +12.0). Defaults to 0.0 for old cache files.
	double trimDb = 0.0;
};

/**
 * Persistent cache for per-track analysis data, keyed by file content hash.
 *
 * Data is stored as JSON files in ~/.otodecks/trackdata/<fileHash>.json.
 * This replaces the old identity-based BeatGridConfig for new data.
 */
class TrackDataCache {
public:
	/**
	 * Validate a track data hash (M30): must be 1..16 hex chars, optionally
	 * prefixed with "a2-". Rejects path traversal and malformed names.
	 */
	static bool isValidHash(const juce::String& fileHash);

	/**
	 * Copy legacy v1 track data (and bands file, if present) to the new v2
	 * hash when the new hash has no cached data yet (M13).
	 * Returns true if legacy data was migrated.
	 */
	static bool migrateFromLegacyHash(const juce::String& newHash,
	                                  const juce::String& legacyHash);

	/**
	 * Load cached track data for a given file hash.
	 *
	 * @param fileHash The content hash of the audio file
	 * @return TrackData with saved values, or defaults if no cache exists
	 */
	static TrackData load(const juce::String& fileHash);

	/**
	 * Save track data for a given file hash.
	 *
	 * @param fileHash The content hash of the audio file
	 * @param data The TrackData to persist
	 */
	static void save(const juce::String& fileHash, const TrackData& data);

	/**
	 * Check whether cached data exists for a given file hash.
	 *
	 * @param fileHash The content hash of the audio file
	 * @return true if a cache file exists on disk
	 */
	static bool exists(const juce::String& fileHash);

	//==============================================================================
	// Async API - use these from the message thread to avoid blocking on disk I/O.

	/**
	 * Asynchronously load track data on a background worker. The callback is
	 * invoked on the message thread once the JSON has been read and parsed.
	 *
	 * @param fileHash The content hash of the audio file
	 * @param onLoaded Callback invoked on the message thread with the loaded data
	 */
	static void loadAsync(const juce::String& fileHash,
	                      std::function<void(TrackData)> onLoaded);

	/**
	 * Asynchronously read-modify-write track data on a background worker.
	 * The mutator runs on the worker thread (after the existing data has been
	 * loaded) and may freely mutate the TrackData; the worker writes the
	 * result back to disk. Fire-and-forget - no completion callback.
	 *
	 * Sequential calls for the same hash are serialized by the single-worker
	 * pool, so concurrent updates from rapid slider movement are safe.
	 *
	 * @param fileHash The content hash of the audio file
	 * @param mutator  Function applied to the TrackData on the worker thread
	 */
	static void updateAsync(const juce::String& fileHash,
	                        std::function<void(TrackData&)> mutator);

	//==============================================================================
	// Waveform band data (3-band RGB per-frame) - stored as a separate binary
	// blob next to the JSON track data, keyed by the same content hash.

	/**
	 * Load cached waveform band data for a track. Returns nullptr if the cache
	 * file does not exist or fails to parse. Safe to call from any thread.
	 *
	 * @param fileHash Content hash of the audio file
	 * @return Shared pointer to immutable band data, or nullptr on miss/failure
	 */
	static std::shared_ptr<const std::vector<BandFrame>> loadBands(const juce::String& fileHash);

	/**
	 * Persist waveform band data for a track. Overwrites any existing cache
	 * file. Safe to call from any thread.
	 *
	 * @param fileHash Content hash of the audio file
	 * @param bands    Frames to persist (typically produced by WaveformBandAnalyzer)
	 */
	static void saveBands(const juce::String& fileHash, const std::vector<BandFrame>& bands);

private:
	static juce::File getCacheDirectory();
	static juce::File getCacheFile(const juce::String& fileHash);
	static juce::File getBandsFile(const juce::String& fileHash);
};
