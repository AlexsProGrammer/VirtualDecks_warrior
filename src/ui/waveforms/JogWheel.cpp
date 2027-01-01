#define _USE_MATH_DEFINES
#include "JogWheel.h"
#include "../../utilities/UIConstants.h"
#include <cmath>

//==============================================================================

JogWheel::JogWheel(juce::Colour _colour)
	: ZoomedWaveform(_colour)
{
}

JogWheel::~JogWheel() = default;

//==============================================================================

double JogWheel::wrapAngleDelta(double deltaRad) noexcept
{
	while (deltaRad > juce::MathConstants<double>::pi)
		deltaRad -= juce::MathConstants<double>::twoPi;
	while (deltaRad < -juce::MathConstants<double>::pi)
		deltaRad += juce::MathConstants<double>::twoPi;
	return deltaRad;
}

//==============================================================================

void JogWheel::paint(juce::Graphics& g)
{
	const float w = (float) getWidth();
	const float h = (float) getHeight();
	if (w <= 0.0f || h <= 0.0f)
		return;

	const float cx     = w * 0.5f;
	const float cy     = h * 0.5f;
	const float outerR = juce::jmin(w, h) * 0.5f - 1.0f;

	if (getLocalBounds() != bgCachedBounds || bgCache.isNull())
	{
		bgCachedBounds = getLocalBounds();
		bgCache = juce::Image(juce::Image::ARGB, getWidth(), getHeight(), true);
		juce::Graphics cg(bgCache);

		juce::ColourGradient rimGrad(UI::bgElevated, cx, cy - outerR,
		                             UI::bgRoot,     cx, cy + outerR, false);
		cg.setGradientFill(rimGrad);
		cg.fillEllipse(cx - outerR, cy - outerR, outerR * 2.0f, outerR * 2.0f);

		cg.setColour(UI::borderSubtle);
		cg.drawEllipse(cx - outerR, cy - outerR, outerR * 2.0f, outerR * 2.0f, 1.5f);

		const float innerR = outerR * (float) kOuterRingRatio;
		juce::ColourGradient innerGrad(UI::bgRoot.darker(0.4f), cx, cy - innerR,
		                               UI::bgRoot,              cx, cy + innerR, false);
		cg.setGradientFill(innerGrad);
		cg.fillEllipse(cx - innerR, cy - innerR, innerR * 2.0f, innerR * 2.0f);

		cg.setColour(UI::borderSubtle);
		cg.drawEllipse(cx - innerR, cy - innerR, innerR * 2.0f, innerR * 2.0f, 1.0f);
	}

	g.drawImageAt(bgCache, 0, 0);

	// Highlight outer ring faintly during bend mode.
	g.setColour(theme.withAlpha(dragMode == DragMode::Bend ? 0.75f : 0.35f));
	g.drawEllipse(cx - outerR, cy - outerR, outerR * 2.0f, outerR * 2.0f, 1.5f);

	// Rotating marker: 1 full turn = 1.8 s of track time.
	const double posSecs = position * totalLengthSecs;
	const double turns   = posSecs / kSecondsPerRotation;
	const float  piAngle = (float) (turns * juce::MathConstants<double>::twoPi);

	startPoint.setXY(cx, cy);
	endPoint.setXY(cx + (outerR - 4.0f) * std::cos(piAngle),
	               cy + (outerR - 4.0f) * std::sin(piAngle));
	line.setStart(startPoint);
	line.setEnd(endPoint);
	g.setColour(theme);
	g.drawLine(line, 5.0f);

	g.setColour(theme.withAlpha(0.9f));
	g.fillEllipse(cx - 3.0f, cy - 3.0f, 6.0f, 6.0f);

	if (isLoaded && totalLengthSecs > 0.0)
	{
		const std::string time = track::getLengthString(posSecs, true);
		juce::Rectangle<float> rect(0.0f, cy - 10.0f, w, 14.0f);
		g.setColour(UI::textPrimary);
		g.setFont(jogFont);
		g.drawText(time, rect, juce::Justification::centred);
	}
}

void JogWheel::resized()
{
	bgCachedBounds = {};
}

//==============================================================================

void JogWheel::mouseDown(const juce::MouseEvent& e)
{
	if (! isEnabled() || ! isLoaded || totalLengthSecs <= 0.0)
		return;

	const double cx = getWidth() * 0.5;
	const double cy = getHeight() * 0.5;
	const double outerR = juce::jmin(getWidth(), getHeight()) * 0.5 - 1.0;
	const double dx = e.position.x - cx;
	const double dy = e.position.y - cy;
	const double dist = std::hypot(dx, dy);

	lastAngleRad    = std::atan2(dy, dx);
	lastWallSecs    = juce::Time::getMillisecondCounterHiRes() * 0.001;
	sliderIsDragged = true;

	if (dist >= outerR * kOuterRingRatio)
	{
		dragMode = DragMode::Bend;
		if (onPitchBend)
			onPitchBend(0.0);
	}
	else
	{
		dragMode = DragMode::Scratch;
		if (onDragStart)
			onDragStart();
		if (onScratchSpeed)
			onScratchSpeed(0.0);
	}
	repaint();
}

void JogWheel::mouseDrag(const juce::MouseEvent& e)
{
	if (! isEnabled() || ! isLoaded || totalLengthSecs <= 0.0 || dragMode == DragMode::None)
		return;

	const double cx = getWidth() * 0.5;
	const double cy = getHeight() * 0.5;
	const double angleRad = std::atan2(e.position.y - cy, e.position.x - cx);
	const double dAngle   = wrapAngleDelta(angleRad - lastAngleRad);
	lastAngleRad = angleRad;

	const double nowSecs = juce::Time::getMillisecondCounterHiRes() * 0.001;
	const double dt      = juce::jmax(0.004, nowSecs - lastWallSecs);
	lastWallSecs = nowSecs;

	// 1 full turn (2*pi) = kSecondsPerRotation (1.8 s).
	const double deltaSecs = (dAngle / juce::MathConstants<double>::twoPi) * kSecondsPerRotation;

	if (dragMode == DragMode::Bend)
	{
		// Outer ring: ±4% temporary pitch bend proportional to drag direction.
		if (std::abs(dAngle) > 1e-4 && onPitchBend)
		{
			const double bend = juce::jlimit(-kMaxBendRatio, kMaxBendRatio, deltaSecs / dt * 0.15);
			onPitchBend(bend);
		}
		return;
	}

	// Inner disc: true scratch (direct position + velocity to engine).
	const double newTimeSecs = juce::jlimit(0.0, totalLengthSecs, position * totalLengthSecs + deltaSecs);
	position = newTimeSecs / totalLengthSecs;
	setValue(position, juce::dontSendNotification);

	if (onDragDeltaSeconds)
		onDragDeltaSeconds(deltaSecs);
	if (onScratchSpeed)
		onScratchSpeed(juce::jlimit(-4.0, 4.0, deltaSecs / dt));

	repaint();
}

void JogWheel::mouseUp(const juce::MouseEvent& e)
{
	juce::ignoreUnused(e);
	const DragMode prevMode = dragMode;
	dragMode        = DragMode::None;
	sliderIsDragged = false;

	if (prevMode == DragMode::Bend)
	{
		if (onPitchBend)
			onPitchBend(0.0);
	}
	else if (prevMode == DragMode::Scratch)
	{
		if (onDragEnd)
			onDragEnd();
	}
	repaint();
}
