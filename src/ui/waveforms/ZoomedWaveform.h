#pragma once

#include <functional>
#include "WaveformDisplay.h"

/**
 * High-resolution zoomed waveform strip (Plan 12, H35 / H36 / H42).
 *
 * Key design choices:
 *   - No full-track image: keeps only a viewport-sized cache and shifts/fills
 *     the newly exposed vertical columns as the playhead moves.
 *   - Shared time scale in seconds (default 8.0 s, range 1..32 s), corrected
 *     for tempo so beats at the same effective BPM share the same spacing.
 *   - Smooth monitor-synced updates via juce::VBlankAttachment with
 *     inter-block position estimation.
 *   - Direct dragging: the point under the mouse stays under the mouse.
 */
class ZoomedWaveform : public WaveformDisplay
{
public:
	static constexpr double kDefaultWindowSeconds = 8.0;
	static constexpr double kMinWindowSeconds     = 1.0;
	static constexpr double kMaxWindowSeconds     = 32.0;

	explicit ZoomedWaveform(juce::Colour _colour);
	~ZoomedWaveform() override;

	//==============================================================================
	// Shared zoom & stacked alignment

	void   setWindowSeconds(double seconds);
	double getWindowSeconds() const noexcept { return windowSeconds; }

	/// Set true for Deck 1 (top strip: beat lines point toward bottom edge),
	/// false for Deck 2 (bottom strip: beat lines point toward top edge).
	void setIsTopDeck(bool top) noexcept { isTopDeck = top; repaint(); }

	/// Provide a position/speed poller used by VBlankAttachment for smooth
	/// inter-block estimation when the deck is playing.
	struct PlaybackSnapshot {
		double positionSecs = 0.0;
		double lengthSecs   = 0.0;
		double speedRatio   = 1.0;
		bool   isPlaying    = false;
	};
	void setPlaybackSnapshotProvider(std::function<PlaybackSnapshot()> provider);

	void setWaveformData(WaveformDataPtr data) override;
	void setPositionRelative(double pos) override;

	// Shared zoom callback (MainComponent forwards changes to both decks).
	std::function<void(double newWindowSeconds)> onZoomChanged;

	// Direct dragging / scratching callbacks (Plan 12, H36).
	std::function<void(double deltaSecs)> onDragDeltaSeconds;
	std::function<void(double speed)>     onScratchSpeed;

protected:
	void paint(juce::Graphics&) override;
	void resized() override;
	void mouseDown(const juce::MouseEvent& e) override;
	void mouseDrag(const juce::MouseEvent& e) override;
	void mouseUp(const juce::MouseEvent& e) override;
	void mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) override;

private:
	void onVBlank();
	void updateViewportCache(int W, int H, double centerTimeSecs, double visibleWinSecs);
	void drawColumnRange(juce::Graphics& cg,
	                     int xStart,
	                     int xEnd,
	                     int W,
	                     int H,
	                     double centerTimeSecs,
	                     double visibleWinSecs);

	double windowSeconds = kDefaultWindowSeconds;
	bool   isTopDeck     = true;

	// Viewport-sized scrolling cache (replaces the 32 000 px strip).
	juce::Image viewportCache;
	bool   viewportCacheDirty   = true;
	double cachedCenterTimeSecs = 0.0;
	double cachedVisibleWinSecs = kDefaultWindowSeconds;

	// VBlank + inter-block position estimation.
	std::function<PlaybackSnapshot()> snapshotProvider;
	juce::VBlankAttachment vblankAttachment;
	double lastObservedPosSecs  = -1.0;
	double lastObservedWallSecs = 0.0;
	double estimatedPosSecs     = 0.0;

	// Direct drag tracking.
	double dragLastX        = 0.0;
	double dragLastWallSecs = 0.0;

	JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ZoomedWaveform)
};
