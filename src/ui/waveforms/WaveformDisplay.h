#pragma once

#include <JuceHeader.h>
#include <array>
#include <functional>
#include <vector>
#include "../../core/data/Track.h"
#include "../../core/analysis/WaveformBandAnalyzer.h"
#include "../../core/control/DeckState.h"

//==============================================================================

/**
 * Shared overview waveform component (Plan 12, H42 / M24).
 *
 * Renders the shared multi-resolution WaveformData without juce::AudioThumbnail:
 *   - Caches the static waveform image, rebuilding only on data/size change.
 *   - Shows a placeholder and fills left-to-right while analyzing.
 *   - Shades the already-played portion of the track.
 *   - Displays the hover timestamp at the mouse cursor.
 *   - Draws value-based cue markers with consistent colours and numbers.
 *   - Emits direct mouse interaction callbacks (no timer polling needed).
 */
class WaveformDisplay : public juce::Slider
{
public:
	/// Consistent cue colour palette used across overview, zoomed view, and buttons.
	static juce::Colour cueColourForIndex(int index, float storedHue) noexcept
	{
		if (storedHue > 0.001f)
			return juce::Colour::fromHSL(storedHue, 0.90f, 0.56f, 1.0f);
		static constexpr float kDefaultHues[6] = { 0.00f, 0.08f, 0.16f, 0.36f, 0.56f, 0.78f };
		const float h = kDefaultHues[juce::jlimit(0, 5, index)];
		return juce::Colour::fromHSL(h, 0.90f, 0.56f, 1.0f);
	}

	explicit WaveformDisplay(juce::Colour _colour);
	~WaveformDisplay() override;

	//==============================================================================

	double getPosition() const noexcept { return position; }
	double getTotalLengthSeconds() const noexcept { return totalLengthSecs; }
	bool   isSliderDragged() const noexcept { return sliderIsDragged; }
	bool   isFileLoaded() const noexcept { return isLoaded; }

	//==============================================================================

	virtual void loadTrack(const track& track);
	void setTotalLengthSeconds(double lengthSecs);
	virtual void setPositionRelative(double pos);
	void setCuePoints(const std::array<Control::CuePoint, 6>& cues);
	void setBeatGrid(double bpm, double offsetSecs, double speed);
	void setLoopRegion(double inRelative, double outRelative, bool active);
	void setTransportCuePoint(double relativePos);
	void setPlayingState(bool playing) noexcept { deckIsPlaying = playing; }
	void setClickJumpsWhilePlaying(bool jump) noexcept { clickJumpsWhilePlaying = jump; }

	/// Install shared multi-resolution waveform data (may be partial while analyzing).
	virtual void setWaveformData(WaveformDataPtr data);

	// Direct mouse interaction callbacks (Plan 12, H36)
	std::function<void()>             onDragStart;
	std::function<void(double relPos)> onSeekRelative;
	std::function<void()>             onDragEnd;

protected:
	void paint(juce::Graphics&) override;
	void resized() override;
	void mouseMove(const juce::MouseEvent& e) override;
	void mouseExit(const juce::MouseEvent& e) override;
	void mouseDown(const juce::MouseEvent& e) override;
	void mouseDrag(const juce::MouseEvent& e) override;
	void mouseUp(const juce::MouseEvent& e) override;

	/// Draw a single vertical pixel column for a BandFrame centered at cy.
	static void drawBandColumn(juce::Graphics& g,
	                           int x,
	                           float cy,
	                           float maxHalfH,
	                           const BandFrame& f) noexcept;

	/// Helper to format seconds as M:SS or M:SS.d for hover tooltip.
	static juce::String formatTime(double secs);

	/// Cached rendered overview waveform image.
	juce::Image waveformCache;

	/// Flag: waveformCache needs to be redrawn on next paint.
	bool waveformCacheDirty = true;

	double trackDefaultBpm = 0.0;
	double totalLengthSecs = 0.0;
	juce::String songNameLoaded;

	double position = 0.0;
	double prevY    = 0.0;
	double prevX    = 0.0;

	/// Numbered value-based hot cues (index 0..5 + value copy, no pointers).
	struct IndexedCue {
		int index = 0;
		Control::CuePoint cue;
	};
	std::vector<IndexedCue> cueTargets;

	juce::Colour theme;

	bool sliderIsDragged = false;
	bool isLoaded        = false;
	bool mouseEntered    = false;

	double beatGridBpm        = 0.0;
	double beatGridOffsetSecs = 0.0;
	double speedRatio         = 1.0;

	double loopInRel       = -1.0;
	double loopOutRel      = -1.0;
	bool   loopIsActive    = false;
	double transportCueRel = -1.0;

	// Plan 11 (H34): protect playing deck against accidental single-click seeks.
	bool deckIsPlaying          = false;
	bool clickJumpsWhilePlaying = false;
	bool awaitingDragSeek       = false;
	int  mouseDownX             = 0;

	WaveformDataPtr waveformData;

private:
	JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(WaveformDisplay)
};
