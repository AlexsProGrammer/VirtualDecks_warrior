#pragma once

#include <JuceHeader.h>
#include <array>
#include <cmath>

/**
 * Real-time-safe, zero-allocation stereo pitch-preserving time-stretch /
 * pitch-shift processor used for Deck Key Lock (Plan 13, H39).
 *
 * Strategy:
 *   The upstream resampler stays at `targetSpeed` so track position, loops and
 *   beat-grid timing remain sample-accurate. When key lock is engaged, this
 *   processor shifts pitch back by `1.0 / targetSpeed` using a dual-tap
 *   Hann-windowed delay line (granular pitch shifter) with smooth crossfading
 *   when switching on/off or auto-bypassing during scratch / 0% tempo.
 *
 *   This is dependency-free (MIT-friendly) and exposes `getLatencySeconds()`
 *   so sync and waveform displays can compensate. It is structured so a higher-
 *   quality backend (e.g. Signalsmith Stretch) can replace the inner kernel
 *   without changing DJAudioPlayer's contract.
 */
class KeyLockProcessor
{
public:
	static constexpr int   kMaxChannels  = 2;
	static constexpr int   kBufferSize   = 8192; // power of 2 for cheap bitmask wrap
	static constexpr int   kBufferMask   = kBufferSize - 1;
	static constexpr float kWindowMs     = 45.0f;
	static constexpr float kFadeMs       = 10.0f;

	void prepare(double sampleRate) noexcept
	{
		sr = sampleRate > 0.0 ? sampleRate : 44100.0;
		windowSamples = juce::jlimit(256.0f, (float) (kBufferSize / 2 - 64), (float) (sr * kWindowMs * 0.001));
		fadeStep = 1.0f / juce::jmax(1.0f, (float) (sr * kFadeMs * 0.001));
		reset();
	}

	void reset() noexcept
	{
		for (auto& ch : delayBuf)
			ch.fill(0.0f);
		writePos   = 0;
		phase      = 0.0;
		wetMix     = 0.0f;
		activeFlag = false;
	}

	/// Latency introduced when key lock is active (in seconds).
	double getLatencySeconds() const noexcept
	{
		if (! activeFlag)
			return 0.0;
		return (0.5 * (double) windowSamples) / sr;
	}

	/// Returns true when the processor is currently engaged (including crossfade tail).
	bool isActive() const noexcept { return activeFlag || wetMix > 0.001f; }

	/**
	 * Process a block of audio in place.
	 *
	 * @param buffer       Target audio buffer (stereo or mono).
	 * @param startSample  First sample index.
	 * @param numSamples   Number of samples to process.
	 * @param tempoRatio   Current playback speed ratio (e.g. 1.08 for +8%).
	 * @param enabled      User Key Lock button state.
	 * @param scratching   True while user is scratching (auto-bypass).
	 */
	void process(juce::AudioBuffer<float>& buffer,
	             int startSample,
	             int numSamples,
	             double tempoRatio,
	             bool enabled,
	             bool scratching) noexcept
	{
		const int numCh = juce::jmin(kMaxChannels, buffer.getNumChannels());
		if (numCh <= 0 || numSamples <= 0)
			return;

		// Auto-bypass when disabled, scratching, or essentially at 0% (1.0x).
		const bool shouldEngage = enabled
		                       && ! scratching
		                       && tempoRatio > 0.25
		                       && tempoRatio < 4.0
		                       && std::abs(tempoRatio - 1.0) >= 0.0005;
		activeFlag = shouldEngage;

		const float targetWet = shouldEngage ? 1.0f : 0.0f;
		if (! shouldEngage && wetMix <= 0.0001f)
			return;

		// Shift pitch by 1.0 / tempoRatio to cancel the resampler's pitch change.
		const double pitchScale = juce::jlimit(0.25, 4.0, 1.0 / tempoRatio);
		// Rate at which the read-delay grows (positive = pitch down, negative = pitch up).
		const double delaySlope = 1.0 - pitchScale;
		const double winLen     = (double) windowSamples;
		const double phaseInc   = std::abs(delaySlope) / winLen;

		for (int i = 0; i < numSamples; ++i)
		{
			// Smooth wet/dry crossfade on toggle.
			if (wetMix < targetWet)
				wetMix = juce::jmin(targetWet, wetMix + fadeStep);
			else if (wetMix > targetWet)
				wetMix = juce::jmax(targetWet, wetMix - fadeStep);

			const double pA = phase;
			const double pB = phase + 0.5 >= 1.0 ? phase - 0.5 : phase + 0.5;

			// Hann crossfade weights summing to 1.0.
			const float wA = 0.5f * (1.0f - (float) std::cos(juce::MathConstants<double>::twoPi * pA));
			const float wB = 1.0f - wA;

			// Delay offset in samples for each grain.
			const double delayA = (delaySlope >= 0.0 ? pA : (1.0 - pA)) * winLen;
			const double delayB = (delaySlope >= 0.0 ? pB : (1.0 - pB)) * winLen;

			for (int ch = 0; ch < numCh; ++ch)
			{
				auto* data = buffer.getWritePointer(ch, startSample);
				const float dry = data[i];

				delayBuf[(size_t) ch][(size_t) writePos] = dry;

				const float wetA = readLinear(ch, (double) writePos - delayA);
				const float wetB = readLinear(ch, (double) writePos - delayB);
				const float wet  = wetA * wA + wetB * wB;

				data[i] = dry + wetMix * (wet - dry);
			}

			writePos = (writePos + 1) & kBufferMask;
			phase += phaseInc;
			if (phase >= 1.0)
				phase -= 1.0;
		}
	}

private:
	float readLinear(int ch, double index) const noexcept
	{
		const double wrapped = index < 0.0 ? index + (double) kBufferSize : index;
		const int i0 = ((int) std::floor(wrapped)) & kBufferMask;
		const int i1 = (i0 + 1) & kBufferMask;
		const float frac = (float) (wrapped - std::floor(wrapped));
		const auto& buf = delayBuf[(size_t) ch];
		return buf[(size_t) i0] + frac * (buf[(size_t) i1] - buf[(size_t) i0]);
	}

	double sr            = 44100.0;
	float  windowSamples = 2048.0f;
	float  fadeStep      = 0.002f;
	double phase         = 0.0;
	float  wetMix        = 0.0f;
	int    writePos      = 0;
	bool   activeFlag    = false;

	std::array<std::array<float, kBufferSize>, kMaxChannels> delayBuf {};
};
