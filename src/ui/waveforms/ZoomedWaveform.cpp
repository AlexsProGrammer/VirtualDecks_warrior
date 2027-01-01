#include "ZoomedWaveform.h"
#include "../../utilities/UIConstants.h"
#include "../../core/analysis/BeatGrid.h"
#include <cmath>

//==============================================================================

ZoomedWaveform::ZoomedWaveform(juce::Colour _colour)
	: WaveformDisplay(_colour),
	  vblankAttachment(this, [this] { onVBlank(); })
{
}

ZoomedWaveform::~ZoomedWaveform() = default;

//==============================================================================

void ZoomedWaveform::setWindowSeconds(double seconds)
{
	const double clamped = juce::jlimit(kMinWindowSeconds, kMaxWindowSeconds, seconds);
	if (std::abs(clamped - windowSeconds) > 1e-4)
	{
		windowSeconds      = clamped;
		viewportCacheDirty = true;
		repaint();
	}
}

void ZoomedWaveform::setPlaybackSnapshotProvider(std::function<PlaybackSnapshot()> provider)
{
	snapshotProvider = std::move(provider);
}

void ZoomedWaveform::setWaveformData(WaveformDataPtr data)
{
	viewportCacheDirty = true;
	WaveformDisplay::setWaveformData(std::move(data));
}

void ZoomedWaveform::setPositionRelative(double pos)
{
	const double clamped = juce::jlimit(0.0, 1.0, pos);
	if (std::abs(clamped - position) > 1e-7)
	{
		position = clamped;
		if (totalLengthSecs > 0.0)
			estimatedPosSecs = position * totalLengthSecs;
		repaint();
	}
}

//==============================================================================

void ZoomedWaveform::onVBlank()
{
	if (! isShowing() || ! isLoaded || sliderIsDragged || ! snapshotProvider)
		return;

	const auto snap = snapshotProvider();
	if (snap.lengthSecs <= 0.0)
		return;

	totalLengthSecs = snap.lengthSecs;
	speedRatio      = snap.speedRatio > 0.05 ? snap.speedRatio : 1.0;

	const double nowSecs = juce::Time::getMillisecondCounterHiRes() * 0.001;
	if (lastObservedPosSecs < 0.0 || std::abs(snap.positionSecs - lastObservedPosSecs) > 1e-6)
	{
		lastObservedPosSecs  = snap.positionSecs;
		lastObservedWallSecs = nowSecs;
		estimatedPosSecs     = snap.positionSecs;
	}
	else if (snap.isPlaying)
	{
		// Estimate movement between audio callbacks so scrolling stays silky smooth.
		const double dt = juce::jlimit(0.0, 0.08, nowSecs - lastObservedWallSecs);
		estimatedPosSecs = juce::jlimit(0.0, totalLengthSecs, lastObservedPosSecs + dt * speedRatio);
	}
	else
	{
		estimatedPosSecs = snap.positionSecs;
	}

	const double newRel = juce::jlimit(0.0, 1.0, estimatedPosSecs / totalLengthSecs);
	if (std::abs(newRel - position) > 1e-6)
	{
		position = newRel;
		repaint();
	}
}

//==============================================================================

void ZoomedWaveform::drawColumnRange(juce::Graphics& cg,
                                     int xStart,
                                     int xEnd,
                                     int W,
                                     int H,
                                     double centerTimeSecs,
                                     double visibleWinSecs)
{
	if (xEnd <= xStart || W <= 0 || H <= 0)
		return;

	// Clear the slice we are redrawing.
	cg.setColour(UI::bgSurface);
	cg.fillRect(xStart, 0, xEnd - xStart, H);

	const double left  = centerTimeSecs - visibleWinSecs * 0.5;
	const double right = centerTimeSecs + visibleWinSecs * 0.5;
	const double pxPerSec = (double) W / visibleWinSecs;

	// Shade out-of-track regions slightly darker.
	if (left < 0.0)
	{
		const int preEnd = juce::jlimit(xStart, xEnd, (int) std::ceil((0.0 - left) / visibleWinSecs * (double) W));
		if (preEnd > xStart)
		{
			cg.setColour(juce::Colours::black);
			cg.fillRect(xStart, 0, preEnd - xStart, H);
		}
	}
	if (right > totalLengthSecs)
	{
		const int postStart = juce::jlimit(xStart, xEnd, (int) std::floor((totalLengthSecs - left) / visibleWinSecs * (double) W));
		if (xEnd > postStart)
		{
			cg.setColour(juce::Colours::black);
			cg.fillRect(postStart, 0, xEnd - postStart, H);
		}
	}

	const float cy       = (float) H * 0.5f;
	const float maxHalfH = (float) H * 0.44f;

	if (waveformData == nullptr || waveformData->empty() || totalLengthSecs <= 0.0)
	{
		// Placeholder centre line while analysis runs.
		cg.setColour(theme.withAlpha(0.25f));
		cg.fillRect(xStart, (int) cy - 1, xEnd - xStart, 2);
		return;
	}

	const auto& level = waveformData->selectLevel(pxPerSec);
	const double filledLimit = waveformData->isComplete ? totalLengthSecs : waveformData->filledSeconds;
	const double secPerPx = visibleWinSecs / (double) W;

	for (int x = xStart; x < xEnd; ++x)
	{
		const double t0 = left + (double) x * secPerPx;
		const double t1 = t0 + secPerPx;
		if (t1 <= 0.0 || t0 >= totalLengthSecs)
			continue;

		if (t0 > filledLimit)
		{
			cg.setColour(theme.withAlpha(0.22f));
			cg.fillRect(x, (int) cy - 1, 1, 2);
			continue;
		}

		const BandFrame f = WaveformData::sampleRange(level, juce::jmax(0.0, t0), juce::jmin(totalLengthSecs, t1));
		drawBandColumn(cg, x, cy, maxHalfH, f);
	}
}

void ZoomedWaveform::updateViewportCache(int W, int H, double centerTimeSecs, double visibleWinSecs)
{
	if (viewportCacheDirty
	    || viewportCache.getWidth() != W
	    || viewportCache.getHeight() != H
	    || std::abs(visibleWinSecs - cachedVisibleWinSecs) > 1e-4)
	{
		viewportCache = juce::Image(juce::Image::RGB, W, H, true);
		juce::Graphics cg(viewportCache);
		drawColumnRange(cg, 0, W, W, H, centerTimeSecs, visibleWinSecs);
		viewportCacheDirty   = false;
		cachedCenterTimeSecs = centerTimeSecs;
		cachedVisibleWinSecs = visibleWinSecs;
		return;
	}

	const double secPerPx = visibleWinSecs / (double) W;
	const double dt       = centerTimeSecs - cachedCenterTimeSecs;
	const int    shiftPx  = (int) std::round(dt / secPerPx);

	if (shiftPx == 0)
		return;

	if (std::abs(shiftPx) >= W)
	{
		juce::Graphics cg(viewportCache);
		drawColumnRange(cg, 0, W, W, H, centerTimeSecs, visibleWinSecs);
	}
	else
	{
		// Shift existing columns left (shiftPx > 0) or right (shiftPx < 0)
		// and render only the newly exposed edge columns.
		viewportCache.moveImageSection(
			shiftPx > 0 ? 0 : -shiftPx, 0,
			shiftPx > 0 ? shiftPx : 0,  0,
			W - std::abs(shiftPx), H);

		juce::Graphics cg(viewportCache);
		if (shiftPx > 0)
			drawColumnRange(cg, W - shiftPx, W, W, H, centerTimeSecs, visibleWinSecs);
		else
			drawColumnRange(cg, 0, -shiftPx, W, H, centerTimeSecs, visibleWinSecs);
	}

	// Keep cachedCenterTimeSecs aligned to the pixel grid we actually shifted by.
	cachedCenterTimeSecs += (double) shiftPx * secPerPx;
}

//==============================================================================

void ZoomedWaveform::paint(juce::Graphics& g)
{
	const int W = getWidth();
	const int H = getHeight();
	if (W <= 0 || H <= 0)
		return;

	g.fillAll(UI::bgSurface);

	if (! isLoaded || totalLengthSecs <= 0.0)
	{
		g.setColour(UI::textPrimary.withAlpha(0.35f));
		g.setFont(13.0f);
		g.drawText("No track loaded", getLocalBounds(), juce::Justification::centred, false);
		g.setColour(UI::borderSubtle);
		g.drawHorizontalLine(isTopDeck ? H - 1 : 0, 0.0f, (float) W);
		return;
	}

	const double centerTimeSecs = (sliderIsDragged || ! snapshotProvider)
		? position * totalLengthSecs
		: estimatedPosSecs;
	const double visibleWinSecs = WaveformData::visibleWindowSeconds(windowSeconds, speedRatio);
	const double left  = centerTimeSecs - visibleWinSecs * 0.5;
	const double right = centerTimeSecs + visibleWinSecs * 0.5;

	updateViewportCache(W, H, centerTimeSecs, visibleWinSecs);
	g.drawImageAt(viewportCache, 0, 0);

	// ── Beat grid lines (pointing toward shared edge) ─────────────────────────
	if (isPlausibleBpm(beatGridBpm))
	{
		const double beatIntervalSecs = 60.0 / beatGridBpm;
		const double pxPerBeat = (beatIntervalSecs / visibleWinSecs) * (double) W;
		const bool   showMinorBeats = pxPerBeat >= 4.0;

		if (beatIntervalSecs > 0.0 && visibleWinSecs / beatIntervalSecs <= 500.0)
		{
			const double firstBeat = std::ceil((left - beatGridOffsetSecs) / beatIntervalSecs) * beatIntervalSecs + beatGridOffsetSecs;
			int beatIndex = (int) std::round((firstBeat - beatGridOffsetSecs) / beatIntervalSecs);

			for (double beatTime = firstBeat; beatTime <= right; beatTime += beatIntervalSecs)
			{
				const bool isBar = ((beatIndex % 4) + 4) % 4 == 0;
				++beatIndex;

				if (! isBar && ! showMinorBeats)
					continue;

				const float xPos = (float) WaveformData::timeToPixel(beatTime, centerTimeSecs, windowSeconds, speedRatio, (double) W);
				if (xPos < 0.0f || xPos > (float) W)
					continue;

				if (isBar)
				{
					g.setColour(juce::Colours::white.withAlpha(0.60f));
					g.drawLine(xPos, 0.0f, xPos, (float) H, 1.5f);
				}
				else
				{
					// Draw minor beat ticks toward the shared centre edge.
					g.setColour(juce::Colours::white.withAlpha(0.28f));
					const float y0 = isTopDeck ? (float) H * 0.35f : 0.0f;
					const float y1 = isTopDeck ? (float) H : (float) H * 0.65f;
					g.drawLine(xPos, y0, xPos, y1, 1.0f);
				}
			}
		}
	}

	// ── Loop region ───────────────────────────────────────────────────────────
	if (loopInRel >= 0.0)
	{
		const double loopInSecs = loopInRel * totalLengthSecs;
		if (loopInSecs >= left && loopInSecs <= right)
		{
			const float lx = (float) WaveformData::timeToPixel(loopInSecs, centerTimeSecs, windowSeconds, speedRatio, (double) W);
			g.setColour(juce::Colours::blue);
			g.drawLine(lx, 0.0f, lx, (float) H, 2.0f);
		}

		if (loopOutRel > loopInRel)
		{
			const double loopOutSecs = loopOutRel * totalLengthSecs;
			if (loopOutSecs > left && loopInSecs < right)
			{
				const double drawLeft  = std::max(loopInSecs, left);
				const double drawRight = std::min(loopOutSecs, right);
				const float x1 = (float) WaveformData::timeToPixel(drawLeft,  centerTimeSecs, windowSeconds, speedRatio, (double) W);
				const float x2 = (float) WaveformData::timeToPixel(drawRight, centerTimeSecs, windowSeconds, speedRatio, (double) W);
				g.setColour(loopIsActive ? juce::Colours::limegreen.withAlpha(0.25f)
				                         : juce::Colours::blue.withAlpha(0.20f));
				g.fillRect(x1, 0.0f, x2 - x1, (float) H);

				const juce::Colour lineCol = loopIsActive ? juce::Colours::limegreen : juce::Colours::blue;
				g.setColour(lineCol);
				if (loopInSecs >= left && loopInSecs <= right)
				{
					const float lx = (float) WaveformData::timeToPixel(loopInSecs, centerTimeSecs, windowSeconds, speedRatio, (double) W);
					g.drawLine(lx, 0.0f, lx, (float) H, 2.0f);
				}
				if (loopOutSecs >= left && loopOutSecs <= right)
				{
					const float rx = (float) WaveformData::timeToPixel(loopOutSecs, centerTimeSecs, windowSeconds, speedRatio, (double) W);
					g.drawLine(rx, 0.0f, rx, (float) H, 2.0f);
				}
			}
		}
	}

	// ── Numbered hot cue markers (unified colours) ────────────────────────────
	g.setFont(juce::Font(juce::FontOptions(9.0f, juce::Font::bold)));
	for (const auto& entry : cueTargets)
	{
		const double cueSecs = entry.cue.relativePos * totalLengthSecs;
		if (cueSecs > left && cueSecs < right)
		{
			const float cx = (float) WaveformData::timeToPixel(cueSecs, centerTimeSecs, windowSeconds, speedRatio, (double) W);
			const juce::Colour col = cueColourForIndex(entry.index, entry.cue.hue);
			g.setColour(col);
			g.drawLine(cx, 0.0f, cx, (float) H, 1.5f);
			const float tagY = isTopDeck ? 2.0f : (float) H - 14.0f;
			g.fillRoundedRectangle(cx - 5.5f, tagY, 11.0f, 12.0f, 2.0f);
			g.setColour(juce::Colours::black);
			g.drawText(juce::String(entry.index + 1),
			           juce::Rectangle<float>(cx - 5.5f, tagY, 11.0f, 12.0f),
			           juce::Justification::centred, false);
		}
	}

	// ── Dedicated transport CUE marker ────────────────────────────────────────
	if (transportCueRel >= 0.0 && transportCueRel <= 1.0)
	{
		const double cueSecs = transportCueRel * totalLengthSecs;
		if (cueSecs >= left && cueSecs <= right)
		{
			const float cx = (float) WaveformData::timeToPixel(cueSecs, centerTimeSecs, windowSeconds, speedRatio, (double) W);
			const juce::Colour cueCol(0xffff9f1c);
			g.setColour(cueCol);
			g.drawLine(cx, 0.0f, cx, (float) H, 2.0f);
			juce::Path flag;
			flag.addTriangle(cx - 5.0f, 0.0f, cx + 5.0f, 0.0f, cx, 8.0f);
			g.fillPath(flag);
		}
	}

	// ── Shared divider edge ───────────────────────────────────────────────────
	g.setColour(UI::borderSubtle.brighter(0.25f));
	g.drawHorizontalLine(isTopDeck ? H - 1 : 0, 0.0f, (float) W);

	// ── Continuous centre playhead line ───────────────────────────────────────
	g.setColour(juce::Colours::white.withAlpha(0.92f));
	g.fillRect((float) (W / 2), 0.0f, 1.5f, (float) H);

	// ── Speed deviation overlay ───────────────────────────────────────────────
	if (std::abs(speedRatio - 1.0) > 0.001 && beatGridBpm > 0.0)
	{
		const double pct = (speedRatio - 1.0) * 100.0;
		const juce::String pctText = (pct > 0.0 ? "+" : "") + juce::String(pct, 1) + "%";
		g.setColour(juce::Colour::fromRGBA(0, 0, 0, 160));
		g.fillRect(W - 54, 2, 52, 16);
		g.setColour(theme);
		g.setFont(juce::Font(juce::FontOptions(11.0f)));
		g.drawText(pctText, W - 54, 2, 52, 16, juce::Justification::centred);
	}
}

void ZoomedWaveform::resized()
{
	viewportCacheDirty = true;
}

//==============================================================================

void ZoomedWaveform::mouseDown(const juce::MouseEvent& e)
{
	if (! isEnabled() || ! isLoaded || getWidth() <= 0 || totalLengthSecs <= 0.0)
		return;

	sliderIsDragged  = true;
	dragLastX        = (double) e.position.x;
	dragLastWallSecs = juce::Time::getMillisecondCounterHiRes() * 0.001;
	prevX            = dragLastX;

	if (onDragStart)
		onDragStart();
	if (onScratchSpeed)
		onScratchSpeed(0.0); // hold the record under the user's hand
}

void ZoomedWaveform::mouseDrag(const juce::MouseEvent& e)
{
	if (! isEnabled() || ! isLoaded || getWidth() <= 0 || totalLengthSecs <= 0.0)
		return;

	const double curX = (double) e.position.x;
	const double dx   = curX - dragLastX;
	dragLastX = curX;
	prevX     = curX;

	const double nowSecs = juce::Time::getMillisecondCounterHiRes() * 0.001;
	const double dt      = juce::jmax(0.004, nowSecs - dragLastWallSecs);
	dragLastWallSecs     = nowSecs;

	const double deltaSecs = WaveformData::dragDeltaSeconds(dx, windowSeconds, speedRatio, (double) getWidth());
	const double newTimeSecs = juce::jlimit(0.0, totalLengthSecs, position * totalLengthSecs + deltaSecs);
	position = newTimeSecs / totalLengthSecs;
	estimatedPosSecs = newTimeSecs;
	setValue(position, juce::dontSendNotification);

	if (onDragDeltaSeconds)
		onDragDeltaSeconds(deltaSecs);
	if (onScratchSpeed)
		onScratchSpeed(juce::jlimit(-4.0, 4.0, deltaSecs / dt));

	repaint();
}

void ZoomedWaveform::mouseUp(const juce::MouseEvent& e)
{
	juce::ignoreUnused(e);
	if (! sliderIsDragged)
		return;
	sliderIsDragged = false;
	if (onDragEnd)
		onDragEnd();
}

void ZoomedWaveform::mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel)
{
	juce::ignoreUnused(e);
	if (std::abs(wheel.deltaY) < 1e-4f)
		return;

	const double factor = wheel.deltaY > 0.0f ? 0.80 : 1.25;
	const double next   = juce::jlimit(kMinWindowSeconds, kMaxWindowSeconds, windowSeconds * factor);
	if (std::abs(next - windowSeconds) > 1e-4)
	{
		setWindowSeconds(next);
		if (onZoomChanged)
			onZoomChanged(next);
	}
}
