#pragma once

#include <JuceHeader.h>
#include <functional>
#include "ZoomedWaveform.h"

/**
 * Interactive DJ Jog Wheel (Plan 12, H36).
 *
 *   - One full rotation = 1.8 seconds of track time (33 1/3 RPM feel).
 *   - Inner disc: SCRATCH mode (accumulates unwrapped angle deltas and sends
 *     scratch velocity to the engine).
 *   - Outer ring: BEND mode (±4 % temporary pitch bend while dragging).
 *   - Direct mouse events (no timer polling) so short clicks are never lost.
 */
class JogWheel : public ZoomedWaveform
{
public:
	static constexpr double kSecondsPerRotation = 1.8;
	static constexpr double kOuterRingRatio     = 0.78;
	static constexpr double kMaxBendRatio       = 0.04; // ±4%

	explicit JogWheel(juce::Colour _colour);
	~JogWheel() override;

	/// Callback for outer-ring pitch bend (±0.04 while dragging, 0.0 on release).
	std::function<void(double bendDeltaRatio)> onPitchBend;

private:
	void paint(juce::Graphics&) override;
	void resized() override;
	void mouseDown(const juce::MouseEvent& e) override;
	void mouseDrag(const juce::MouseEvent& e) override;
	void mouseUp(const juce::MouseEvent& e) override;

	enum class DragMode { None, Scratch, Bend };

	static double wrapAngleDelta(double deltaRad) noexcept;

	DragMode dragMode = DragMode::None;
	double lastAngleRad     = 0.0;
	double lastWallSecs     = 0.0;

	juce::Point<float> startPoint, endPoint;
	juce::Line<float> line;

	juce::Image bgCache;
	juce::Rectangle<int> bgCachedBounds;
	juce::Font jogFont { juce::FontOptions(11.0f, juce::Font::bold) };

	JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(JogWheel)
};
