
#pragma once

#include <JuceHeader.h>
#include "../../core/data/Track.h"
#include "../../core/analysis/WaveformBandAnalyzer.h"
#include "../../core/control/DeckState.h"
//==============================================================================

/**
 * Definition of a WaveformDisplay Component
 *
 * A component to display the loaded audio file's waveform.
 * Playback functionality is included to set the current player position.
 * Communicates with DJAudioPlayer controls via the DeckGUI interface
 *
 */
class WaveformDisplay : public juce::Slider,
	public juce::ChangeListener
{
public:

	//==============================================================================

	/**
	   * Class Constructor for WaveformDisplay, initializes member variables and configure component details.
	   *
	   * @param juce::AudioFormatManager reference that manages audio formats
	   * @param AudioThumbnailCache reference that manages a cache of juce::AudioThumbnail objects
	   * @param juce::Colour that defines the theme colour of the component
   */
	WaveformDisplay(juce::AudioFormatManager& formatManagerToUse, juce::AudioThumbnailCache& cacheToUse, juce::Colour _colour);

	/**
	  * Class destructor for WaveformDisplay
	*/
	~WaveformDisplay() override;

	//==============================================================================

	 /**
		* @return Position of the playhead
	*/
	double getPosition();

	/**
		* @return If component is dragged
	*/
	bool isSliderDragged();

	/**
		* @return If audio file is loaded into component
	*/
	bool isFileLoaded();

	//==============================================================================

	/**
		 * Loads component with track
		 *
		 * @param track object
	 */
	void loadTrack(track track);

	//==============================================================================

	/**
		* Set the relative position of the playhead
		*
		* @param double between 0 and 1
	*/
	void setPositionRelative(double pos);

	/**
		* Set the cue point values to render (value-based, no raw pointers).
		*/
	void setCuePoints(const std::array<Control::CuePoint, 6>& cues);

	/**
	 * Set the beat grid parameters for visualization.
	 *
	 * @param bpm Beats per minute (0 to disable grid lines)
	 * @param offsetSecs Grid offset in seconds
	 * @param speed Current playback speed ratio
	 */
	void setBeatGrid(double bpm, double offsetSecs, double speed);

	/**
	 * Set the loop region for visualization.
	 *
	 * @param inRelative Loop-in position (0 to 1), or -1 if not set
	 * @param outRelative Loop-out position (0 to 1), or -1 if not set
	 * @param active True if the loop is currently active
	 */
	void setLoopRegion(double inRelative, double outRelative, bool active);

	/**
	 * Set the movable transport CUE marker position.
	 *
	 * @param relativePos Relative position (0 to 1), or -1 if unset
	 */
	void setTransportCuePoint(double relativePos);

	/**
	 * Tell the overview waveform whether its deck is currently playing (Plan 11, H34).
	 */
	void setPlayingState(bool playing) noexcept { deckIsPlaying = playing; }

	/**
	 * Configure whether a single click on the overview waveform jumps while playing.
	 */
	void setClickJumpsWhilePlaying(bool jump) noexcept { clickJumpsWhilePlaying = jump; }

	/**
	 * Install the 3-band waveform colour data computed by WaveformBandAnalyzer.
	 * When set, paint() renders per-pixel-column RGB tinting (low=R, mid=G,
	 * high=B). Pass nullptr (or default-construct) to revert to theme colour.
	 * Virtual so subclasses can invalidate their own caches when data changes.
	 *
	 * @param data Shared pointer to immutable BandData; ownership shared.
	 */
	virtual void setBandData(BandDataPtr data);

	//============================================================================== 

private:

	//============================================================================== 

	/**
	   * Paints the WaveformDisplay Component.
	   *
	   * @param juce::Graphics object for the component to draw itself on
   */
	void paint(juce::Graphics&) override;

	/**
		* Set bounds of member components
	*/
	void resized() override;

	//============================================================================== 

	/**
		* Called when change is detected in audioThumb member
		*
		* @param juce::ChangeBroadcaster pointer
	*/
	void changeListenerCallback(juce::ChangeBroadcaster* source) override;

	//============================================================================== 

	/**
		* Called when mouse is moving in component
		*
		* @param juce::MouseEvent reference triggered by user
	*/
	void mouseMove(const juce::MouseEvent& e);

	/**
		* Called when mouse has exited component
		*
		* @param juce::MouseEvent reference triggered by user
	*/
	void mouseExit(const juce::MouseEvent& e);

	/**
		* Called when mouse is clicked on component
		*
		* @param juce::MouseEvent reference triggered by user
	*/
	void mouseDown(const juce::MouseEvent& e);

	/**
		* Called when mouse is dragging on component
		*
		* @param juce::MouseEvent reference triggered by user
	*/
	void mouseDrag(const juce::MouseEvent& e);

	/**
		* Called when mouse click on component has been lifted
		*
		* @param juce::MouseEvent reference triggered by user
	*/
	void mouseUp(const juce::MouseEvent& e);

	//============================================================================== 

	/**
		* Loads component with audio URL of file
		*
		* @param juce::URL object
	*/
	void loadURL(juce::URL audioURL);

	//============================================================================== 


	/// Tracks if mouse has entered component
	bool mouseEntered = false;

	JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(WaveformDisplay);

protected:

	/// Cached rendered waveform image. Rebuilt only when thumbnail data changes or component resizes.
	juce::Image waveformCache;

	/// Flag: waveformCache needs to be redrawn on next paint.
	bool waveformCacheDirty = true;

	/// Default (file) BPM stored when a track is loaded.
	double trackDefaultBpm = 0.0;

	/// Song name of the loaded audio file
	juce::String songNameLoaded;

	/// AudioThumbnail to draw waveform
	juce::AudioThumbnail audioThumb;

	/// Position of the audio song
	double position = 0;

	/// Previous mouse Y value
	double prevY = 0;

	/// Previous mouse X value
	double prevX = 0;

	/// Data structure to store cue points
	/// Value-based hot cue points to render (no pointers into DeckGUI).
	std::vector<Control::CuePoint> cueTargets;

	/// juce::Colour to color the waveform
	juce::Colour theme;

	/// Flags if the slider is dragged
	bool sliderIsDragged = false;

	/// Flags if the file is loaded
	bool isLoaded = false;

	/// Beat grid BPM for visualization
	double beatGridBpm = 0.0;

	/// Beat grid offset in seconds
	double beatGridOffsetSecs = 0.0;

	/// Current playback speed ratio
	double speedRatio = 1.0;

	/// Loop-in relative position (-1 if not set)
	double loopInRel = -1.0;

	/// Loop-out relative position (-1 if not set)
	double loopOutRel = -1.0;

	/// Whether loop is currently active
	bool loopIsActive = false;

	/// Movable transport CUE point relative position (-1 if unset)
	double transportCueRel = -1.0;

	/// Plan 11 (H34): protect playing deck against accidental single-click seeks.
	bool deckIsPlaying = false;
	bool clickJumpsWhilePlaying = false;
	bool awaitingDragSeek = false;
	int  mouseDownX = 0;

	/// Optional 3-band colour data for the waveform (nullptr → fall back to theme colour).
	BandDataPtr bandData;

	/// Pre-built filled paths (one per band) in normalised coords:
	///   x ∈ [0, numFrames], y ∈ [-1, +1]. Built once in setBandData() and
	///   reused via AffineTransform on every paint - keeps draw cost O(3 fillPaths).
	juce::Path bandPathLow, bandPathMid, bandPathHigh;

	/**
	 * Draw the cached band paths onto `bounds`, mapping the time window
	 * [t0Sec, t1Sec] of the loaded track to that rectangle. Called by both
	 * WaveformDisplay (full track) and ZoomedWaveform (sub-window).
	 */
	void drawBandWaveform(juce::Graphics& g,
	                      juce::Rectangle<int> bounds,
	                      double t0Sec,
	                      double t1Sec) const;

private:
	/**
	 * Rebuild bandPathLow/Mid/High from the current bandData. No-op when
	 * bandData is empty. Called from setBandData() only.
	 */
	void rebuildBandPaths();
};
