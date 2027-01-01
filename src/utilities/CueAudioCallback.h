#pragma once
#include <JuceHeader.h>
#include "../core/audio/AudioEngine.h"

/**
 * AudioIODeviceCallback that reads the single finished headphone mix FIFO from
 * AudioEngine and sends it to a separate output device (e.g. headphones).
 *
 * Features (Plan 04, step 6):
 * - Single queue for the finished headphone mix (no per-deck FIFOs).
 * - Starts playing once ~20 ms are buffered to keep delay low and stable.
 * - Sample-rate conversion with linear interpolation.
 * - Proportional clock-drift correction (clamped to +/- 0.5 %) to hold the
 *   buffer fill level near the 20 ms target.
 * - Thread-safe reset via an atomic flag checked only on the reading thread.
 * - If delay exceeds 100 ms, skips ahead to 20 ms with a short fade.
 */
class CueAudioCallback : public juce::AudioIODeviceCallback
{
public:
	CueAudioCallback() = default;

	/** Must be set before the device manager starts calling the callback. */
	void setEngine(AudioEngine* engine) noexcept { audioEngine = engine; }

	//==============================================================================
	// AudioIODeviceCallback

	void audioDeviceIOCallbackWithContext(
		const float* const*                       inputChannelData,
		int                                       numInputChannels,
		float* const*                             outputChannelData,
		int                                       numOutputChannels,
		int                                       numSamples,
		const juce::AudioIODeviceCallbackContext& context) override;

	void audioDeviceAboutToStart(juce::AudioIODevice* device) override;
	void audioDeviceStopped() override;

	//==============================================================================
	// Test tone

	void setTestToneActive(bool active) noexcept;
	bool isTestToneActive() const noexcept { return testToneActive.load(std::memory_order_acquire); }

private:
	void clearState() noexcept;
	void pullInputFrames(int count) noexcept;

	AudioEngine* audioEngine = nullptr;

	/// Atomic flag written from message thread, read from audio callback thread.
	std::atomic<bool> testToneActive { false };

	/// Sample rate captured in audioDeviceAboutToStart; audio-thread-only.
	double hpSampleRate = 44100.0;

	/// Accumulated phase for the 1 kHz test sine generator; audio-thread-only.
	float testTonePhase = 0.0f;

	/// Resampler / drift-correction state (audio-thread-only).
	static constexpr int kStagingCap = 16384;
	float stagingL[kStagingCap] {};
	float stagingR[kStagingCap] {};
	int stagingRead = 0;
	int stagingWrite = 0;

	double readFrac = 0.0;
	bool primed = false;
	float lastOutL = 0.0f;
	float lastOutR = 0.0f;
	int skipFadeRemaining = 0;
	int skipFadeTotal = 0;

	JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(CueAudioCallback)
};
