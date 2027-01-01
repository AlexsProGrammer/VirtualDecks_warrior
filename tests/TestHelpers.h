#pragma once
#include <JuceHeader.h>
#include <cmath>
#include <functional>
#include "core/audio/DJAudioPlayer.h"

namespace TestHelpers
{
	constexpr int    kBlock = 512;
	constexpr double kRate  = 44100.0;

	/// Builds an in-memory WAV from a function of time and loads it into a player.
	inline void loadSignal(DJAudioPlayer& player, double seconds,
	                       const std::function<float(double)>& signal)
	{
		juce::MemoryBlock wavData;
		{
			juce::AudioBuffer<float> buffer(2, (int) (seconds * kRate));
			for (int i = 0; i < buffer.getNumSamples(); ++i)
			{
				const float v = signal(i / kRate);
				buffer.setSample(0, i, v);
				buffer.setSample(1, i, v);
			}

			juce::WavAudioFormat wav;
			std::unique_ptr<juce::OutputStream> out =
				std::make_unique<juce::MemoryOutputStream>(wavData, false);
			auto writer = wav.createWriterFor(out, juce::AudioFormatWriterOptions()
			                                           .withSampleRate(kRate)
			                                           .withNumChannels(2)
			                                           .withBitsPerSample(24));
			writer->writeFromAudioSampleBuffer(buffer, 0, buffer.getNumSamples());
		}

		juce::WavAudioFormat wav;
		auto* reader = wav.createReaderFor(new juce::MemoryInputStream(wavData, true), true);
		player.installLoadedSource(std::make_unique<juce::AudioFormatReaderSource>(reader, true),
		                           kRate, juce::URL("file:///test.wav"));
	}

	/// Pulls audio through a source the way a sound card would. Returns the RMS level.
	inline float render(juce::AudioSource& source, double seconds)
	{
		juce::AudioBuffer<float> buffer(2, kBlock);
		const int blocks = (int) (seconds * kRate / kBlock);
		double sum = 0.0;

		for (int b = 0; b < blocks; ++b)
		{
			buffer.clear();
			source.getNextAudioBlock({ &buffer, 0, kBlock });
			for (int i = 0; i < kBlock; ++i)
				sum += std::pow(buffer.getSample(0, i), 2.0);
		}
		return (float) std::sqrt(sum / juce::jmax(1, blocks * kBlock));
	}

	inline double positionSecs(DJAudioPlayer& p)
	{
		return p.getPositionRelative() * p.getLengthInSeconds();
	}
}
