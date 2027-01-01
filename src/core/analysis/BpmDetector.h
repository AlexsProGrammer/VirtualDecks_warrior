#pragma once

#include <JuceHeader.h>

/**
 * Result of a BPM and beat-grid analysis run.
 */
struct BpmResult {
	/// Detected BPM (0.0 if detection failed / no steady beat)
	double bpm = 0.0;

	/// Alternative half/double tempo candidate (0.0 if none)
	double altBpm = 0.0;

	/// Confidence of the detection (0.0 to 1.0)
	double confidence = 0.0;

	/// Detected first-beat offset in seconds (in [0, 60/bpm))
	double gridOffsetSecs = 0.0;

	/// Estimated bar start (beat 1 of 4) offset in seconds
	double downbeatOffsetSecs = 0.0;

	/// True if the estimated bar start is low-confidence
	bool downbeatUncertain = false;
};

/**
 * Single-pass spectral-flux BPM and beat-grid detector (Plan 08: H17, H18).
 *
 * 1. Mixes to mono and downsamples to ~11 kHz.
 * 2. Computes full-band and bass-weighted spectral flux at ~5.8 ms hop size.
 * 3. Finds coarse tempo via autocorrelation with a gentle 90-180 BPM prior.
 * 4. Refines tempo across the whole track in 0.01 BPM steps using phase-folded
 *    onset alignment (comparing half, same, and double tempo candidates).
 * 5. Detects the first-beat offset in 1 ms steps with bass weighting and
 *    attack walk-back, plus an uncertain-flagged bar downbeat estimate.
 */
class BpmDetector {
public:
	/**
	 * Analyse a full track and return the detected tempo and beat grid.
	 *
	 * @param reader AudioFormatReader for the track (caller owns it)
	 * @return BpmResult with detected BPM, offset, alternative tempo, confidence
	 */
	static BpmResult analyze(juce::AudioFormatReader* reader);

	/**
	 * Analyse a mono sample buffer directly (useful for TrackBuffer and tests).
	 *
	 * @param monoSamples Pointer to mono float audio
	 * @param numSamples  Number of samples
	 * @param sampleRate  Sample rate in Hz
	 * @return BpmResult with detected BPM, offset, alternative tempo, confidence
	 */
	static BpmResult analyzeSamples(const float* monoSamples, int numSamples, double sampleRate);

	/**
	 * Read BPM from audio file metadata via TagLib.
	 *
	 * @param filePath Absolute path to the audio file
	 * @return BPM value, or 0.0 if not found in metadata
	 */
	static double readBpmFromMetadata(const juce::String& filePath);
};
