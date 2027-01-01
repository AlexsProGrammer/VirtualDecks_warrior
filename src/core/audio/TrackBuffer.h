#pragma once
#include <JuceHeader.h>
#include <cstdint>
#include <memory>

/**
 * Immutable decoded audio buffer stored in memory for dropout-free playback,
 * instant seeks, and sample-exact looping.
 *
 * Always held as std::shared_ptr<const TrackBuffer>. The audio thread only
 * ever reads from the buffer through a raw pointer whose lifetime is managed
 * by the UI thread via TrackSource's lock-free retire queue, so a buffer is
 * never freed inside the audio callback.
 */
struct TrackBuffer
{
	/// Tracks longer than this fall back to streaming to bound RAM usage.
	static constexpr double kMaxInMemorySeconds = 20.0 * 60.0;

	juce::AudioBuffer<float> samples;
	double                   sampleRate      = 44100.0;
	int64_t                  lengthInSamples = 0;
	juce::URL                url;

	double lengthInSeconds() const noexcept
	{
		return sampleRate > 0.0 ? static_cast<double>(lengthInSamples) / sampleRate : 0.0;
	}

	int numChannels() const noexcept
	{
		return samples.getNumChannels();
	}
};

using TrackBufferPtr = std::shared_ptr<const TrackBuffer>;
