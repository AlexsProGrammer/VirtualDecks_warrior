#include "WaveformDisplay.h"
#include "../../utilities/UIConstants.h"
#include <cmath>

//==============================================================================

WaveformDisplay::WaveformDisplay(juce::Colour _colour)
	: theme(_colour)
{
}

WaveformDisplay::~WaveformDisplay() = default;

//==============================================================================

void WaveformDisplay::loadTrack(const track& t)
{
	isLoaded           = ! t.url.isEmpty();
	songNameLoaded     = isLoaded ? t.title : juce::String();
	trackDefaultBpm    = isLoaded ? t.bpm   : 0.0;
	totalLengthSecs    = isLoaded ? juce::jmax(0.0, t.lengthInSeconds) : 0.0;
	position           = 0.0;
	cueTargets.clear();
	waveformData       = nullptr;
	waveformCacheDirty = true;
	repaint();
}

void WaveformDisplay::setTotalLengthSeconds(double lengthSecs)
{
	const double safe = juce::jmax(0.0, lengthSecs);
	if (std::abs(totalLengthSecs - safe) > 1e-4)
	{
		totalLengthSecs    = safe;
		waveformCacheDirty = true;
		repaint();
	}
}

void WaveformDisplay::setPositionRelative(double pos)
{
	const double clamped = juce::jlimit(0.0, 1.0, pos);
	if (std::abs(clamped - position) > 1e-6)
	{
		position = clamped;
		repaint();
	}
}

void WaveformDisplay::setCuePoints(const std::array<Control::CuePoint, 6>& cues)
{
	cueTargets.clear();
	for (int i = 0; i < (int) cues.size(); ++i)
	{
		if (cues[(size_t) i].isSet())
			cueTargets.push_back({ i, cues[(size_t) i] });
	}
	repaint();
}

void WaveformDisplay::setBeatGrid(double bpm, double offsetSecs, double speed)
{
	if (beatGridBpm != bpm || beatGridOffsetSecs != offsetSecs || speedRatio != speed)
	{
		beatGridBpm        = bpm;
		beatGridOffsetSecs = offsetSecs;
		speedRatio         = speed;
		repaint();
	}
}

void WaveformDisplay::setLoopRegion(double inRelative, double outRelative, bool active)
{
	if (loopInRel != inRelative || loopOutRel != outRelative || loopIsActive != active)
	{
		loopInRel    = inRelative;
		loopOutRel   = outRelative;
		loopIsActive = active;
		repaint();
	}
}

void WaveformDisplay::setTransportCuePoint(double relativePos)
{
	const double clamped = (relativePos >= 0.0 && relativePos <= 1.0) ? relativePos : -1.0;
	if (transportCueRel != clamped)
	{
		transportCueRel = clamped;
		repaint();
	}
}

void WaveformDisplay::setWaveformData(WaveformDataPtr data)
{
	waveformData       = std::move(data);
	waveformCacheDirty = true; // M24: always invalidate cached image when new data arrives
	if (waveformData != nullptr && waveformData->durationSeconds > 0.0)
		totalLengthSecs = waveformData->durationSeconds;
	repaint();
}

//==============================================================================

void WaveformDisplay::drawBandColumn(juce::Graphics& g,
                                     int x,
                                     float cy,
                                     float maxHalfH,
                                     const BandFrame& f) noexcept
{
	constexpr float invByte = 1.0f / 255.0f;
	const float lowH  = (float) f.low  * invByte * maxHalfH;
	const float midH  = (float) f.mid  * invByte * maxHalfH;
	const float highH = (float) f.high * invByte * maxHalfH;

	// Pioneer-style 3-band stack: blue low, orange mid, white high.
	if (lowH > 0.5f)
	{
		g.setColour(juce::Colour::fromRGB(50, 130, 230));
		g.fillRect((float) x, cy - lowH, 1.0f, lowH * 2.0f);
	}
	if (midH > 0.5f)
	{
		g.setColour(juce::Colour::fromRGB(255, 145, 35).withAlpha(0.85f));
		g.fillRect((float) x, cy - midH, 1.0f, midH * 2.0f);
	}
	if (highH > 0.5f)
	{
		g.setColour(juce::Colour::fromRGB(245, 245, 245).withAlpha(0.85f));
		g.fillRect((float) x, cy - highH, 1.0f, highH * 2.0f);
	}
}

juce::String WaveformDisplay::formatTime(double secs)
{
	const double clamped = juce::jmax(0.0, secs);
	const int totalInt = (int) std::floor(clamped);
	const int mins = totalInt / 60;
	const int rem  = totalInt % 60;
	return juce::String(mins) + ":" + juce::String(rem).paddedLeft('0', 2);
}

//==============================================================================

void WaveformDisplay::paint(juce::Graphics& g)
{
	const int W = getWidth();
	const int H = getHeight();
	if (W <= 0 || H <= 0)
		return;

	g.fillAll(getLookAndFeel().findColour(juce::ResizableWindow::backgroundColourId));
	g.setColour(juce::Colours::grey);
	g.drawRect(getLocalBounds(), 1);

	if (! isLoaded)
	{
		g.setColour(theme);
		g.setFont(18.0f);
		g.drawText("File not loaded...", getLocalBounds(),
		           juce::Justification::centred, true);
		return;
	}

	// Rebuild overview image cache only when data or size changes.
	if (waveformCacheDirty || waveformCache.getWidth() != W || waveformCache.getHeight() != H)
	{
		waveformCache = juce::Image(juce::Image::RGB, W, H, true);
		juce::Graphics cg(waveformCache);
		cg.fillAll(getLookAndFeel().findColour(juce::ResizableWindow::backgroundColourId));

		const float cy       = (float) H * 0.5f;
		const float maxHalfH = (float) H * 0.44f;

		if (waveformData != nullptr && ! waveformData->empty() && totalLengthSecs > 0.0)
		{
			const double pxPerSec = (double) W / totalLengthSecs;
			const auto& level = waveformData->selectLevel(pxPerSec);
			const double filledRatio = waveformData->isComplete
				? 1.0
				: juce::jlimit(0.0, 1.0, waveformData->filledSeconds / totalLengthSecs);
			const int filledPx = (int) std::ceil(filledRatio * (double) W);

			for (int x = 0; x < filledPx; ++x)
			{
				const double t0 = ((double) x / (double) W) * totalLengthSecs;
				const double t1 = ((double) (x + 1) / (double) W) * totalLengthSecs;
				const BandFrame f = WaveformData::sampleRange(level, t0, t1);
				drawBandColumn(cg, x, cy, maxHalfH, f);
			}

			// Placeholder centre line for the portion still being analysed.
			if (filledPx < W)
			{
				cg.setColour(theme.withAlpha(0.28f));
				cg.fillRect(filledPx, (int) cy - 1, W - filledPx, 2);
			}
		}
		else
		{
			// Placeholder while waveform is computed in the background.
			cg.setColour(theme.withAlpha(0.25f));
			cg.fillRect(0, (int) cy - 1, W, 2);
		}

		waveformCacheDirty = false;
	}

	g.drawImageAt(waveformCache, 0, 0);

	// Shade the portion of the track already played.
	const float playheadX = (float) (position * (double) W);
	if (playheadX > 0.5f)
	{
		g.setColour(juce::Colours::black.withAlpha(0.42f));
		g.fillRect(0.0f, 0.0f, playheadX, (float) H);
	}

	// Track title and BPM overlay.
	g.setFont(juce::Font(juce::FontOptions(11.0f)));
	g.setColour(juce::Colours::white.withAlpha(0.88f));
	g.drawText(songNameLoaded, 5, 3, W * 3 / 4, 14, juce::Justification::left, true);
	if (trackDefaultBpm > 0.0)
	{
		const juce::String bpmText = juce::String(trackDefaultBpm, 1) + " BPM";
		g.drawText(bpmText, W * 3 / 4, 3, W / 4 - 4, 14, juce::Justification::right, false);
	}

	// Loop region highlight.
	if (loopInRel >= 0.0)
	{
		const float loopX1 = (float) (loopInRel * W);
		g.setColour(juce::Colours::blue);
		g.drawLine(loopX1, 0.0f, loopX1, (float) H, 2.0f);

		if (loopOutRel > loopInRel)
		{
			const float loopX2 = (float) (loopOutRel * W);
			g.setColour(loopIsActive ? juce::Colours::limegreen.withAlpha(0.25f)
			                         : juce::Colours::blue.withAlpha(0.20f));
			g.fillRect(loopX1, 0.0f, loopX2 - loopX1, (float) H);
			g.setColour(loopIsActive ? juce::Colours::limegreen : juce::Colours::blue);
			g.drawLine(loopX1, 0.0f, loopX1, (float) H, 2.0f);
			g.drawLine(loopX2, 0.0f, loopX2, (float) H, 2.0f);
		}
	}

	// Numbered hot cue markers using unified colours.
	g.setFont(juce::Font(juce::FontOptions(9.0f, juce::Font::bold)));
	for (const auto& entry : cueTargets)
	{
		const float cx = (float) (entry.cue.relativePos * W);
		const juce::Colour col = cueColourForIndex(entry.index, entry.cue.hue);
		g.setColour(col);
		g.drawLine(cx, 0.0f, cx, (float) H, 1.5f);
		g.fillRoundedRectangle(cx - 5.0f, (float) H - 12.0f, 10.0f, 11.0f, 2.0f);
		g.setColour(juce::Colours::black);
		g.drawText(juce::String(entry.index + 1),
		           juce::Rectangle<float>(cx - 5.0f, (float) H - 12.0f, 10.0f, 11.0f),
		           juce::Justification::centred, false);
	}

	// Dedicated transport CUE marker (amber line + top flag).
	if (transportCueRel >= 0.0 && transportCueRel <= 1.0)
	{
		const float cx = (float) (transportCueRel * W);
		const juce::Colour cueCol(0xffff9f1c);
		g.setColour(cueCol);
		g.drawLine(cx, 0.0f, cx, (float) H, 2.0f);
		juce::Path flag;
		flag.addTriangle(cx - 4.0f, 0.0f, cx + 4.0f, 0.0f, cx, 7.0f);
		g.fillPath(flag);
	}

	// Playhead line.
	g.setColour(juce::Colours::lightgreen);
	g.fillRect(playheadX, 0.0f, 1.5f, (float) H);

	// Mouse hover line + time tooltip.
	if (mouseEntered && prevX >= 0.0 && prevX <= (double) W)
	{
		g.setColour(juce::Colours::white.withAlpha(0.8f));
		g.drawVerticalLine((int) prevX, 0.0f, (float) H);

		if (totalLengthSecs > 0.0)
		{
			const double hoverSecs = (prevX / (double) W) * totalLengthSecs;
			const juce::String tip = formatTime(hoverSecs);
			const int tipW = 38;
			const int tipX = juce::jlimit(2, juce::jmax(2, W - tipW - 2), (int) prevX - tipW / 2);
			g.setColour(juce::Colours::black.withAlpha(0.78f));
			g.fillRoundedRectangle((float) tipX, (float) H - 16.0f, (float) tipW, 14.0f, 3.0f);
			g.setColour(juce::Colours::white);
			g.setFont(juce::Font(juce::FontOptions(10.0f)));
			g.drawText(tip, tipX, H - 16, tipW, 14, juce::Justification::centred, false);
		}
	}
}

void WaveformDisplay::resized()
{
	waveformCacheDirty = true;
}

//==============================================================================

void WaveformDisplay::mouseMove(const juce::MouseEvent& e)
{
	mouseEntered = true;
	if (isEnabled() && prevX != (double) e.x)
	{
		prevX = (double) e.x;
		repaint();
	}
}

void WaveformDisplay::mouseExit(const juce::MouseEvent& e)
{
	juce::ignoreUnused(e);
	mouseEntered = false;
	repaint(); // Plan 12 Step 5: clear stale hover marker
}

void WaveformDisplay::mouseDown(const juce::MouseEvent& e)
{
	if (! isEnabled() || getWidth() <= 0 || ! isLoaded)
		return;

	// Plan 11 (H34): when a deck is playing and single-click jumping is off,
	// ignore plain clicks and only jump on Ctrl/Cmd+click or after dragging.
	const bool forceJump = e.mods.isCtrlDown() || e.mods.isCommandDown();
	if (deckIsPlaying && ! clickJumpsWhilePlaying && ! forceJump)
	{
		awaitingDragSeek = true;
		mouseDownX = e.x;
		return;
	}

	awaitingDragSeek = false;
	sliderIsDragged  = true;
	const double rel = juce::jlimit(0.0, 1.0, (double) e.x / (double) getWidth());
	setValue(rel, juce::dontSendNotification);
	setPositionRelative(rel);
	if (onDragStart)
		onDragStart();
	if (onSeekRelative)
		onSeekRelative(rel);
}

void WaveformDisplay::mouseDrag(const juce::MouseEvent& e)
{
	if (! isEnabled() || getWidth() <= 0 || ! isLoaded)
		return;

	prevX = (double) e.x;
	if (awaitingDragSeek)
	{
		if (std::abs(e.x - mouseDownX) < 4)
			return;
		awaitingDragSeek = false;
		sliderIsDragged  = true;
		if (onDragStart)
			onDragStart();
	}

	sliderIsDragged = true;
	const double rel = juce::jlimit(0.0, 1.0, (double) e.x / (double) getWidth());
	setValue(rel, juce::dontSendNotification);
	setPositionRelative(rel);
	if (onSeekRelative)
		onSeekRelative(rel);
}

void WaveformDisplay::mouseUp(const juce::MouseEvent& e)
{
	juce::ignoreUnused(e);
	const bool wasDragging = sliderIsDragged;
	awaitingDragSeek = false;
	sliderIsDragged  = false;
	if (wasDragging && onDragEnd)
		onDragEnd();
}
