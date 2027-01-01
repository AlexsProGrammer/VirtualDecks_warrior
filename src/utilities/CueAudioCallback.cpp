#include <JuceHeader.h>
#include <cmath>
#include "CueAudioCallback.h"

namespace
{
	constexpr double kTargetLatencySecs = 0.020; // 20 ms
	constexpr double kMaxLatencySecs    = 0.100; // 100 ms
	constexpr double kMaxDriftAdjust    = 0.005; // +/- 0.5 %
	constexpr double kSkipFadeSecs      = 0.002; // 2 ms
}

void CueAudioCallback::setTestToneActive(bool active) noexcept
{
	testToneActive.store(active, std::memory_order_release);
}

void CueAudioCallback::clearState() noexcept
{
	stagingRead = 0;
	stagingWrite = 0;
	readFrac = 0.0;
	primed = false;
	lastOutL = 0.0f;
	lastOutR = 0.0f;
	skipFadeRemaining = 0;
	skipFadeTotal = 0;
}

void CueAudioCallback::audioDeviceAboutToStart(juce::AudioIODevice* device)
{
	if (device != nullptr && device->getCurrentSampleRate() > 0.0)
		hpSampleRate = device->getCurrentSampleRate();
	else
		hpSampleRate = 44100.0;

	testTonePhase = 0.0f;
	clearState();

	if (audioEngine != nullptr)
		audioEngine->requestHeadphoneFifoReset();
}

void CueAudioCallback::audioDeviceStopped()
{
	clearState();
}

void CueAudioCallback::pullInputFrames(int count) noexcept
{
	if (audioEngine == nullptr || count <= 0)
		return;

	// Compact staging buffer if needed.
	const int availableInStaging = stagingWrite - stagingRead;
	if (stagingRead > 0)
	{
		if (availableInStaging > 0)
		{
			std::memmove(stagingL, stagingL + stagingRead, (size_t) availableInStaging * sizeof(float));
			std::memmove(stagingR, stagingR + stagingRead, (size_t) availableInStaging * sizeof(float));
		}
		stagingRead = 0;
		stagingWrite = availableInStaging;
	}

	const int freeSpace = kStagingCap - stagingWrite;
	const int toRead = juce::jmin(count, freeSpace);
	if (toRead <= 0)
		return;

	const int got = audioEngine->readHeadphoneMix(stagingL + stagingWrite,
	                                              stagingR + stagingWrite,
	                                              toRead);
	stagingWrite += got;
}

void CueAudioCallback::audioDeviceIOCallbackWithContext(
	const float* const* /*inputChannelData*/,
	int                 /*numInputChannels*/,
	float* const*       outputChannelData,
	int                 numOutputChannels,
	int                 numSamples,
	const juce::AudioIODeviceCallbackContext& /*context*/)
{
	// 1) Test tone takes full priority over FIFO audio.
	if (testToneActive.load(std::memory_order_acquire))
	{
		const float twoPi = juce::MathConstants<float>::twoPi;
		const float inc   = twoPi * 1000.0f / (float) hpSampleRate;
		const float gain  = audioEngine ? audioEngine->getHeadphoneOutputGain() : 1.0f;

		for (int i = 0; i < numSamples; ++i)
		{
			const float sample = 0.2f * std::sin(testTonePhase) * gain;
			testTonePhase += inc;
			for (int ch = 0; ch < numOutputChannels; ++ch)
				if (outputChannelData[ch] != nullptr)
					outputChannelData[ch][i] = sample;
		}
		while (testTonePhase >= twoPi) testTonePhase -= twoPi;
		return;
	}

	auto outputSilence = [&]() noexcept
	{
		for (int ch = 0; ch < numOutputChannels; ++ch)
			if (outputChannelData[ch] != nullptr)
				juce::FloatVectorOperations::clear(outputChannelData[ch], numSamples);
	};

	if (audioEngine == nullptr || numOutputChannels <= 0 || numSamples <= 0)
	{
		outputSilence();
		return;
	}

	// 2) Handle thread-safe reset requests from the UI/master thread.
	if (audioEngine->consumeHeadphoneFifoReset())
	{
		audioEngine->resetHeadphoneFifo();
		clearState();
	}

	// If headphones are routed directly to outputs 3/4 on the main device, stay silent here.
	if (audioEngine->getUseOutputs34ForHeadphones())
	{
		outputSilence();
		return;
	}

	const double masterSr = juce::jmax(8000.0, audioEngine->getMasterSampleRate());
	const int targetFill  = (int) std::round(kTargetLatencySecs * masterSr);
	const int maxFill     = (int) std::round(kMaxLatencySecs * masterSr);

	// Total queued frames = engine FIFO + local staging.
	int totalReady = audioEngine->getHeadphoneFifoAvailable() + (stagingWrite - stagingRead);

	// 3) Wait until ~20 ms are buffered before starting playback.
	if (! primed)
	{
		if (totalReady < targetFill)
		{
			outputSilence();
			return;
		}
		primed = true;
	}

	// 4) If delay grows beyond 100 ms, skip ahead to 20 ms with a short fade.
	if (totalReady > maxFill)
	{
		int toDiscard = totalReady - targetFill;
		float discardL[256];
		float discardR[256];

		// Drain staging first.
		const int fromStaging = juce::jmin(toDiscard, stagingWrite - stagingRead);
		stagingRead += fromStaging;
		toDiscard -= fromStaging;

		// Drain engine FIFO.
		while (toDiscard > 0)
		{
			const int chunk = juce::jmin(toDiscard, 256);
			const int got = audioEngine->readHeadphoneMix(discardL, discardR, chunk);
			if (got <= 0)
				break;
			toDiscard -= got;
		}

		readFrac = 0.0;
		skipFadeTotal = juce::jmax(1, (int) std::round(kSkipFadeSecs * hpSampleRate));
		skipFadeRemaining = skipFadeTotal;
		totalReady = audioEngine->getHeadphoneFifoAvailable() + (stagingWrite - stagingRead);
	}

	// 5) Compute sample-rate conversion ratio with +/- 0.5 % drift correction.
	const double baseRatio = masterSr / hpSampleRate;
	const double fillError = (double) (totalReady - targetFill) / (double) juce::jmax(1, targetFill);
	const double driftAdj  = juce::jlimit(-kMaxDriftAdjust, kMaxDriftAdjust, fillError * 0.0025);
	const double ratio     = baseRatio * (1.0 + driftAdj);

	// Ensure staging holds enough frames for the entire output block.
	const int needed = (int) std::ceil((double) numSamples * ratio) + 4;
	if ((stagingWrite - stagingRead) < needed)
		pullInputFrames(needed - (stagingWrite - stagingRead));

	// 6) Linearly interpolate into output channels.
	const float gain = audioEngine->getHeadphoneOutputGain();

	for (int i = 0; i < numSamples; ++i)
	{
		float outL = 0.0f;
		float outR = 0.0f;

		if ((stagingWrite - stagingRead) >= 2)
		{
			const int idx0 = stagingRead;
			const int idx1 = stagingRead + 1;
			const float frac = (float) readFrac;

			outL = stagingL[idx0] + (stagingL[idx1] - stagingL[idx0]) * frac;
			outR = stagingR[idx0] + (stagingR[idx1] - stagingR[idx0]) * frac;

			readFrac += ratio;
			const int advance = (int) readFrac;
			readFrac -= (double) advance;
			stagingRead += advance;
		}
		else
		{
			// Underrun: fade out smoothly and re-prime.
			outL = lastOutL * 0.9f;
			outR = lastOutR * 0.9f;
			if (std::abs(outL) < 1e-5f && std::abs(outR) < 1e-5f)
				primed = false;
		}

		// Apply short fade-in after a skip-ahead to avoid clicks.
		if (skipFadeRemaining > 0 && skipFadeTotal > 0)
		{
			const float t = 1.0f - (float) skipFadeRemaining / (float) skipFadeTotal;
			outL = lastOutL * (1.0f - t) + outL * t;
			outR = lastOutR * (1.0f - t) + outR * t;
			--skipFadeRemaining;
		}

		lastOutL = outL;
		lastOutR = outR;

		const float sL = outL * gain;
		const float sR = outR * gain;

		if (numOutputChannels >= 1 && outputChannelData[0] != nullptr)
			outputChannelData[0][i] = sL;
		if (numOutputChannels >= 2 && outputChannelData[1] != nullptr)
			outputChannelData[1][i] = sR;
		for (int ch = 2; ch < numOutputChannels; ++ch)
			if (outputChannelData[ch] != nullptr)
				outputChannelData[ch][i] = 0.0f;
	}
}
