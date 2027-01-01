#pragma once

#include <JuceHeader.h>
#include <array>
#include <cmath>
#include <functional>
#include <memory>
#include <vector>
#include "../audio/TrackBuffer.h"

/**
 * One frame of 3-band waveform analysis data.
 *
 * Each frame holds normalised 0..255 low/mid/high band energies and peak
 * amplitude. Storage is 4 bytes/frame.
 */
struct BandFrame {
	juce::uint8 low  = 0;   ///< Low-band  energy 0..255 (< 500 Hz)
	juce::uint8 mid  = 0;   ///< Mid-band  energy 0..255 (500..5000 Hz)
	juce::uint8 high = 0;   ///< High-band energy 0..255 (> 5000 Hz)
	juce::uint8 amp  = 0;   ///< Peak amplitude 0..255 (for column height)
};

/// One level-of-detail mipmap of waveform frames.
struct WaveformLevel {
	double framesPerSecond = 0.0;
	std::vector<BandFrame> frames;

	bool empty() const noexcept { return frames.empty() || framesPerSecond <= 0.0; }
};

/**
 * Multi-resolution waveform shared across overview, zoomed view, and jog wheel.
 *
 * Levels:
 *   - level[0]: ~150 frames/sec (tight zoom / beatmatching)
 *   - level[1]: ~40 frames/sec  (medium zoom)
 *   - level[2]: ~5 frames/sec   (overview strip)
 */
struct WaveformData {
	static constexpr int kFormatVersion = 2;
	static constexpr std::array<double, 3> kLevelRates = { 150.0, 40.0, 5.0 };

	double durationSeconds = 0.0;
	std::array<WaveformLevel, 3> levels;
	bool   isComplete    = true;
	double filledSeconds = 0.0;

	bool empty() const noexcept
	{
		return levels[0].empty() && levels[1].empty() && levels[2].empty();
	}

	/**
	 * Choose the best LOD level for a target horizontal scale (`pixelsPerSecond`).
	 * Picks the coarsest level that still provides at least ~0.8 frames/pixel,
	 * falling back to level[0] when zoomed in tightly.
	 */
	const WaveformLevel& selectLevel(double pixelsPerSecond) const noexcept
	{
		const double target = pixelsPerSecond * 0.8;
		if (! levels[2].empty() && levels[2].framesPerSecond >= target)
			return levels[2];
		if (! levels[1].empty() && levels[1].framesPerSecond >= target)
			return levels[1];
		if (! levels[0].empty())
			return levels[0];
		if (! levels[1].empty())
			return levels[1];
		return levels[2];
	}

	//==========================================================================
	// Shared pure coordinate math for zoomed waveforms (Plan 12, H35 / H36)

	/// Effective track seconds visible across the viewport, corrected for tempo.
	/// At +5% (speedRatio = 1.05), 5% more track fits in the same pixel width
	/// so beats at the same effective BPM share the same pixel spacing.
	static double visibleWindowSeconds(double baseWindowSecs, double speedRatio) noexcept
	{
		const double safeBase  = baseWindowSecs > 0.1 ? baseWindowSecs : 8.0;
		const double safeSpeed = speedRatio > 0.05 ? speedRatio : 1.0;
		return safeBase * safeSpeed;
	}

	/// Map a track time (seconds) to an X pixel coordinate inside [0, widthPx].
	static double timeToPixel(double timeSecs,
	                          double centerTimeSecs,
	                          double baseWindowSecs,
	                          double speedRatio,
	                          double widthPx) noexcept
	{
		if (widthPx <= 0.0)
			return 0.0;
		const double win  = visibleWindowSeconds(baseWindowSecs, speedRatio);
		const double left = centerTimeSecs - win * 0.5;
		return ((timeSecs - left) / win) * widthPx;
	}

	/// Map an X pixel coordinate inside [0, widthPx] back to track time (seconds).
	static double pixelToTime(double pixelX,
	                          double centerTimeSecs,
	                          double baseWindowSecs,
	                          double speedRatio,
	                          double widthPx) noexcept
	{
		if (widthPx <= 0.0)
			return centerTimeSecs;
		const double win  = visibleWindowSeconds(baseWindowSecs, speedRatio);
		const double left = centerTimeSecs - win * 0.5;
		return left + (pixelX / widthPx) * win;
	}

	/// Convert a mouse drag distance (pixels) to a track time delta (seconds).
	/// Pulling right (positive deltaPixels) moves the waveform right under the
	/// cursor, which moves the playhead earlier (negative time delta).
	static double dragDeltaSeconds(double deltaPixels,
	                               double baseWindowSecs,
	                               double speedRatio,
	                               double widthPx) noexcept
	{
		if (widthPx <= 0.0)
			return 0.0;
		const double win = visibleWindowSeconds(baseWindowSecs, speedRatio);
		return (-deltaPixels / widthPx) * win;
	}

	/**
	 * Sample the level at a given track time (nearest/max across [t0, t1]).
	 */
	static BandFrame sampleRange(const WaveformLevel& level,
	                             double t0Secs,
	                             double t1Secs) noexcept
	{
		BandFrame out;
		if (level.empty())
			return out;

		const int n = static_cast<int>(level.frames.size());
		const int i0 = juce::jlimit(0, n - 1, static_cast<int>(std::floor(t0Secs * level.framesPerSecond)));
		const int i1 = juce::jlimit(i0, n - 1, static_cast<int>(std::floor(t1Secs * level.framesPerSecond)));

		int maxLow = 0, maxMid = 0, maxHigh = 0, maxAmp = 0;
		for (int i = i0; i <= i1; ++i)
		{
			const auto& f = level.frames[(size_t) i];
			maxLow  = juce::jmax(maxLow,  (int) f.low);
			maxMid  = juce::jmax(maxMid,  (int) f.mid);
			maxHigh = juce::jmax(maxHigh, (int) f.high);
			maxAmp  = juce::jmax(maxAmp,  (int) f.amp);
		}
		out.low  = (juce::uint8) maxLow;
		out.mid  = (juce::uint8) maxMid;
		out.high = (juce::uint8) maxHigh;
		out.amp  = (juce::uint8) maxAmp;
		return out;
	}
};

/// Shared, immutable container handed from the analyzer worker to UI components.
using WaveformDataPtr = std::shared_ptr<const WaveformData>;

/**
 * Offline 3-band RMS/peak multi-resolution waveform analyzer (Plan 12, H42).
 *
 * Prefers computing directly from the already-decoded in-memory TrackBuffer
 * (Plan 03) so loading never decodes the audio file twice. Falls back to
 * streaming from disk only when no TrackBuffer is available (e.g. tracks > 20 min).
 *
 * Results are cached as `.bands` version 2 via TrackDataCache.
 */
class WaveformBandAnalyzer {
public:
	/// Output frame rate of the finest level.
	static constexpr double kFinestFps = 150.0;

	/// Hard cap on finest-level frame count to bound RAM on huge tracks.
	static constexpr int kMaxFinestFrames = 180000; // 20 min @ 150 fps

	/**
	 * Build a complete WaveformData directly from an in-memory TrackBuffer.
	 * Safe to call from any thread; checks ThreadPoolJob::shouldExit().
	 */
	static WaveformData computeFromBuffer(const TrackBuffer& buffer);

	/**
	 * Look the result up in the v2 cache; if missing, schedule a background
	 * analysis (preferring `trackBuffer` over reading `file` from disk).
	 *
	 * @param file        Audio file (fallback when `trackBuffer` is null)
	 * @param fileHash    Content hash for cache keying (may be empty to skip cache)
	 * @param trackBuffer Pre-decoded TrackBuffer from DJAudioPlayer (preferred)
	 * @param onReady     Invoked on the message thread with the finished WaveformData
	 * @param onProgress  Optional message-thread callback for progressive left-to-right fill
	 */
	static void analyzeAsync(juce::File file,
	                         juce::String fileHash,
	                         TrackBufferPtr trackBuffer,
	                         std::function<void(WaveformDataPtr)> onReady,
	                         std::function<void(WaveformDataPtr)> onProgress = {});

private:
	JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(WaveformBandAnalyzer)
};
