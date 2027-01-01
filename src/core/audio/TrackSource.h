#pragma once
#include <JuceHeader.h>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <vector>
#include "TrackBuffer.h"

/**
 * Custom lock-free, allocation-free transport source that plays directly from
 * an immutable TrackBuffer in memory.
 *
 * Features:
 *   - Sample-exact position tracking and looping (loop sits before resampling).
 *   - Click-free 4 ms fades on start, stop, and position jumps (crossfade).
 *   - Click-free 3 ms loop crossfade between the loop tail and the audio
 *     just before loop-in.
 *   - Atomic publication of position, length, play state, and loop bounds.
 *   - Lock-free buffer handoff: the audio thread never allocates or frees a
 *     TrackBuffer; replaced buffers are pushed to a retire FIFO for the UI
 *     thread to release.
 *
 * Threading:
 *   - render / command methods (start, stop, setPosition, loop ops) run on
 *     the audio thread inside DJAudioPlayer::getNextAudioBlock.
 *   - queueBuffer / reclaimRetiredBuffers run on the message thread.
 *   - UI getters read relaxed/acquire atomics safely from any thread.
 */
class TrackSource : public juce::AudioSource
{
public:
	static constexpr double kStartStopFadeMs = 4.0;
	static constexpr double kJumpFadeMs      = 4.0;
	static constexpr double kLoopFadeMs      = 3.0;
	static constexpr int    kRetireCapacity  = 16;

	TrackSource() noexcept = default;
	~TrackSource() override = default;

	//==============================================================================
	// AudioSource

	void prepareToPlay(int /*samplesPerBlockExpected*/, double sampleRate) override
	{
		outputSampleRate = sampleRate > 0.0 ? sampleRate : 44100.0;
		updateFadeLengths();
	}

	void releaseResources() override
	{
		// Keep buffer and position intact across device restarts (C4).
	}

	void getNextAudioBlock(const juce::AudioSourceChannelInfo& info) override
	{
		swapPendingBuffer();

		auto* outBuf = info.buffer;
		if (outBuf == nullptr || info.numSamples <= 0)
			return;

		const int numOutCh = outBuf->getNumChannels();
		const int numSamps = info.numSamples;
		const int startOff = info.startSample;

		if (activeBuffer == nullptr || activeBuffer->lengthInSamples <= 0 || numOutCh <= 0)
		{
			outBuf->clear(startOff, numSamps);
			publishState();
			return;
		}

		const auto& src       = activeBuffer->samples;
		const int   numSrcCh  = src.getNumChannels();
		const auto  trackLen  = activeBuffer->lengthInSamples;

		const float playFadeStep = playFadeSamples > 0 ? 1.0f / (float) playFadeSamples : 1.0f;
		const float jumpFadeStep = jumpFadeSamples > 0 ? 1.0f / (float) jumpFadeSamples : 1.0f;

		for (int i = 0; i < numSamps; ++i)
		{
			const bool shouldOutput = playing || stopping;

			if (! shouldOutput)
			{
				for (int ch = 0; ch < numOutCh; ++ch)
					outBuf->getWritePointer(ch, startOff)[i] = 0.0f;
				continue;
			}

			// Stop cleanly if we reached the end of the track.
			if (samplePos >= trackLen)
			{
				samplePos = trackLen;
				playing   = false;
				stopping  = false;
				playFade  = 0.0f;
				jumpCrossfadeActive = false;
				for (int ch = 0; ch < numOutCh; ++ch)
					outBuf->getWritePointer(ch, startOff)[i] = 0.0f;
				continue;
			}

			// Advance start/stop fade ramp.
			if (stopping)
			{
				playFade -= playFadeStep;
				if (playFade <= 0.0f)
				{
					playFade = 0.0f;
					stopping = false;
					playing  = false;
				}
			}
			else if (playFade < 1.0f)
			{
				playFade = juce::jmin(1.0f, playFade + playFadeStep);
			}

			// Determine loop crossfade parameters (if inside the loop tail).
			int64_t loopLen     = 0;
			int64_t effLoopFade = 0;
			bool    inLoopTail  = false;
			float   loopAlpha   = 0.0f;
			int64_t preRollPos  = -1;

			if (loopActive && loopInSample >= 0 && loopOutSample > loopInSample)
			{
				loopLen = loopOutSample - loopInSample;
				if (loopLen > 4)
				{
					effLoopFade = juce::jmin(loopFadeSamples, loopLen / 4);
					const int64_t fadeStart = loopOutSample - effLoopFade;
					if (samplePos >= fadeStart && samplePos < loopOutSample && effLoopFade > 0)
					{
						inLoopTail = true;
						const int64_t k = samplePos - fadeStart;
						loopAlpha = (float) (k + 1) / (float) (effLoopFade + 1);
						preRollPos = loopInSample - effLoopFade + k;
					}
				}
			}

			// Read sample for each channel.
			for (int ch = 0; ch < numOutCh; ++ch)
			{
				const int srcCh = juce::jmin(ch, numSrcCh - 1);
				const float* srcPtr = src.getReadPointer(srcCh);

				float s = (samplePos >= 0 && samplePos < trackLen) ? srcPtr[samplePos] : 0.0f;

				// Loop tail crossfade against audio just before loop-in.
				if (inLoopTail && preRollPos >= 0 && preRollPos < trackLen)
					s = (1.0f - loopAlpha) * s + loopAlpha * srcPtr[preRollPos];

				// Jump crossfade from previous position to new position.
				if (jumpCrossfadeActive)
				{
					const float oldS = (jumpOldPos >= 0 && jumpOldPos < trackLen) ? srcPtr[jumpOldPos] : 0.0f;
					s = (1.0f - jumpFade) * oldS + jumpFade * s;
				}

				outBuf->getWritePointer(ch, startOff)[i] = s * playFade;
			}

			// Advance jump crossfade.
			if (jumpCrossfadeActive)
			{
				++jumpOldPos;
				jumpFade += jumpFadeStep;
				if (jumpFade >= 1.0f || jumpOldPos >= trackLen)
				{
					jumpFade = 1.0f;
					jumpCrossfadeActive = false;
				}
			}

			// Advance playhead by exactly 1 sample.
			++samplePos;

			// Exact loop wrap at loopOutSample.
			if (loopActive && loopInSample >= 0 && loopOutSample > loopInSample)
			{
				if (samplePos == loopOutSample)
					samplePos = loopInSample;
			}
		}

		publishState();
	}

	//==============================================================================
	// Buffer handoff (UI thread)

	/**
	 * Queue a new TrackBuffer for the audio thread to adopt at the start of
	 * the next block. Retains ownership in liveBuffers until retired.
	 */
	void queueBuffer(TrackBufferPtr newBuffer)
	{
		reclaimRetiredBuffers();

		const TrackBuffer* raw = newBuffer.get();
		if (newBuffer != nullptr)
			liveBuffers.push_back(std::move(newBuffer));

		// If the audio thread has not yet picked up a previous pending buffer,
		// exchange returns it so we can release it immediately.
		const TrackBuffer* superseded = pendingBuffer.exchange(raw, std::memory_order_acq_rel);
		if (superseded != nullptr && superseded != kClearSentinel)
			removeLiveBuffer(superseded);

		// Also mirror the sentinel when clearing so the audio thread stops
		// referencing any old buffer on the next block.
		if (raw == nullptr)
			pendingBuffer.store(kClearSentinel, std::memory_order_release);

		// When no audio device is running (e.g. unit tests before first block),
		// immediately publish metadata so getters reflect the loaded track.
		if (raw != nullptr)
		{
			publishedSampleRate.store(raw->sampleRate, std::memory_order_release);
			publishedLengthSecs.store(raw->lengthInSeconds(), std::memory_order_release);
			publishedSamplePos.store(0, std::memory_order_release);
			publishedLoopInSecs.store(-1.0, std::memory_order_release);
			publishedLoopOutSecs.store(-1.0, std::memory_order_release);
			publishedLoopActive.store(false, std::memory_order_release);
		}
	}

	/**
	 * Release any buffers that the audio thread has finished using.
	 * Safe to call from the message thread.
	 */
	void reclaimRetiredBuffers()
	{
		int start1, size1, start2, size2;
		retiredFifo.prepareToRead(retiredFifo.getNumReady(), start1, size1, start2, size2);
		for (int i = 0; i < size1; ++i)
			removeLiveBuffer(retiredSlots[(size_t) (start1 + i)]);
		for (int i = 0; i < size2; ++i)
			removeLiveBuffer(retiredSlots[(size_t) (start2 + i)]);
		retiredFifo.finishedRead(size1 + size2);
	}

	/**
	 * Return the most recently queued TrackBuffer (for sharing with BPM
	 * analysis and waveform generation). UI thread only.
	 */
	TrackBufferPtr getCurrentBuffer() const
	{
		if (liveBuffers.empty())
			return nullptr;
		return liveBuffers.back();
	}

	bool hasBuffer() const noexcept
	{
		return publishedLengthSecs.load(std::memory_order_acquire) > 0.0;
	}

	//==============================================================================
	// Audio-thread transport & loop operations (called from drainCommands)

	void start() noexcept
	{
		swapPendingBuffer();
		if (activeBuffer == nullptr || activeBuffer->lengthInSamples <= 0)
			return;
		if (samplePos >= activeBuffer->lengthInSamples)
			samplePos = 0;
		playing  = true;
		stopping = false;
		publishState();
	}

	void stop() noexcept
	{
		if (playing)
		{
			playing  = false;
			stopping = true;
		}
		else
		{
			stopping = false;
			playFade = 0.0f;
		}
		publishState();
	}

	void setPositionSeconds(double posInSecs) noexcept
	{
		swapPendingBuffer();
		const double sr = currentBufferSampleRate();
		const int64_t trackLen = activeBuffer != nullptr ? activeBuffer->lengthInSamples : 0;
		int64_t target = static_cast<int64_t>(std::llround(posInSecs * sr));
		target = juce::jlimit<int64_t>(0, trackLen, target);

		if (playing && target != samplePos && jumpFadeSamples > 0)
		{
			jumpOldPos          = samplePos;
			jumpFade            = 0.0f;
			jumpCrossfadeActive = true;
		}
		else
		{
			jumpCrossfadeActive = false;
		}

		samplePos = target;
		publishState();
	}

	void setPositionRelative(double relPos) noexcept
	{
		if (relPos < 0.0 || relPos > 1.0)
			return;
		const double len = getLengthInSeconds();
		if (len > 0.0)
			setPositionSeconds(len * relPos);
	}

	void setLoopIn() noexcept
	{
		swapPendingBuffer();
		loopInSample = samplePos;
		if (loopOutSample >= 0 && loopInSample >= loopOutSample)
		{
			loopOutSample = -1;
			loopActive    = false;
		}
		publishState();
	}

	void setLoopOut() noexcept
	{
		swapPendingBuffer();
		if (loopInSample >= 0 && samplePos > loopInSample)
		{
			const int64_t minLoop = juce::jmax<int64_t>(1, (int64_t) std::llround(0.005 * currentBufferSampleRate()));
			if (samplePos - loopInSample >= minLoop)
			{
				loopOutSample = samplePos;
				loopActive    = true;
			}
		}
		publishState();
	}

	void toggleReloop() noexcept
	{
		swapPendingBuffer();
		if (loopInSample < 0 || loopOutSample <= loopInSample)
			return;
		loopActive = ! loopActive;
		if (loopActive)
			setPositionSeconds(static_cast<double>(loopInSample) / currentBufferSampleRate());
		publishState();
	}

	void halveLoop() noexcept
	{
		swapPendingBuffer();
		if (loopInSample < 0 || loopOutSample <= loopInSample)
			return;
		const int64_t halfLen = juce::jmax<int64_t>(1, (loopOutSample - loopInSample) / 2);
		loopOutSample = loopInSample + halfLen;
		if (loopActive && samplePos >= loopOutSample)
			samplePos = loopInSample;
		publishState();
	}

	void doubleLoop() noexcept
	{
		swapPendingBuffer();
		if (loopInSample < 0 || loopOutSample <= loopInSample)
			return;
		const int64_t trackLen = activeBuffer != nullptr ? activeBuffer->lengthInSamples : 0;
		const int64_t newOut   = loopInSample + (loopOutSample - loopInSample) * 2;
		loopOutSample = juce::jmin(newOut, trackLen);
		publishState();
	}

	void clearLoop() noexcept
	{
		loopInSample  = -1;
		loopOutSample = -1;
		loopActive    = false;
		publishState();
	}

	/**
	 * Immediately adopt any pending buffer (useful inside drainCommands before
	 * processing Start / SetPosition that arrived right after queueBuffer).
	 */
	void swapPendingBuffer() noexcept
	{
		const TrackBuffer* next = pendingBuffer.exchange(nullptr, std::memory_order_acq_rel);
		if (next == nullptr)
			return;

		const TrackBuffer* old = activeBuffer;
		if (next == kClearSentinel)
			activeBuffer = nullptr;
		else
			activeBuffer = next;

		if (old != nullptr)
			pushRetiredBuffer(old);

		// Reset transport & loop state on track change.
		samplePos           = 0;
		playing             = false;
		stopping            = false;
		playFade            = 0.0f;
		jumpCrossfadeActive = false;
		loopInSample        = -1;
		loopOutSample       = -1;
		loopActive          = false;

		updateFadeLengths();
		publishState();
	}

	//==============================================================================
	// Lock-free UI / external getters

	bool isPlaying() const noexcept { return publishedPlaying.load(std::memory_order_acquire); }
	bool isLooping() const noexcept { return publishedLoopActive.load(std::memory_order_acquire); }

	int64_t getSamplePosition() const noexcept { return publishedSamplePos.load(std::memory_order_acquire); }

	double getSampleRate() const noexcept { return publishedSampleRate.load(std::memory_order_acquire); }

	double getLengthInSeconds() const noexcept { return publishedLengthSecs.load(std::memory_order_acquire); }

	double getCurrentPositionSeconds() const noexcept
	{
		const double sr = publishedSampleRate.load(std::memory_order_acquire);
		return sr > 0.0 ? static_cast<double>(publishedSamplePos.load(std::memory_order_acquire)) / sr : 0.0;
	}

	double getPositionRelative() const noexcept
	{
		const double len = publishedLengthSecs.load(std::memory_order_acquire);
		return len > 0.0 ? juce::jlimit(0.0, 1.0, getCurrentPositionSeconds() / len) : 0.0;
	}

	double getLoopInSecs() const noexcept { return publishedLoopInSecs.load(std::memory_order_acquire); }
	double getLoopOutSecs() const noexcept { return publishedLoopOutSecs.load(std::memory_order_acquire); }

	double getLoopInRelative() const noexcept
	{
		const double in  = publishedLoopInSecs.load(std::memory_order_acquire);
		const double len = publishedLengthSecs.load(std::memory_order_acquire);
		return (in >= 0.0 && len > 0.0) ? in / len : -1.0;
	}

	double getLoopOutRelative() const noexcept
	{
		const double out = publishedLoopOutSecs.load(std::memory_order_acquire);
		const double len = publishedLengthSecs.load(std::memory_order_acquire);
		return (out >= 0.0 && len > 0.0) ? out / len : -1.0;
	}

private:
	static inline const TrackBuffer* const kClearSentinel = reinterpret_cast<const TrackBuffer*>(static_cast<uintptr_t>(1));

	double currentBufferSampleRate() const noexcept
	{
		if (activeBuffer != nullptr && activeBuffer->sampleRate > 0.0)
			return activeBuffer->sampleRate;
		return outputSampleRate > 0.0 ? outputSampleRate : 44100.0;
	}

	void updateFadeLengths() noexcept
	{
		const double sr = currentBufferSampleRate();
		playFadeSamples = juce::jmax<int>(1, (int) std::llround(sr * (kStartStopFadeMs * 0.001)));
		jumpFadeSamples = juce::jmax<int>(1, (int) std::llround(sr * (kJumpFadeMs * 0.001)));
		loopFadeSamples = juce::jmax<int64_t>(1, (int64_t) std::llround(sr * (kLoopFadeMs * 0.001)));
	}

	void publishState() noexcept
	{
		const double sr  = activeBuffer != nullptr ? activeBuffer->sampleRate : outputSampleRate;
		const double len = activeBuffer != nullptr ? activeBuffer->lengthInSeconds() : 0.0;

		publishedSampleRate.store(sr, std::memory_order_release);
		publishedLengthSecs.store(len, std::memory_order_release);
		publishedSamplePos.store(samplePos, std::memory_order_release);
		publishedPlaying.store(playing, std::memory_order_release);

		const double inSecs  = (loopInSample >= 0 && sr > 0.0) ? (double) loopInSample / sr : -1.0;
		const double outSecs = (loopOutSample >= 0 && sr > 0.0) ? (double) loopOutSample / sr : -1.0;
		publishedLoopInSecs.store(inSecs, std::memory_order_release);
		publishedLoopOutSecs.store(outSecs, std::memory_order_release);
		publishedLoopActive.store(loopActive, std::memory_order_release);
	}

	void pushRetiredBuffer(const TrackBuffer* ptr) noexcept
	{
		int start1, size1, start2, size2;
		retiredFifo.prepareToWrite(1, start1, size1, start2, size2);
		if (size1 > 0)
		{
			retiredSlots[(size_t) start1] = ptr;
			retiredFifo.finishedWrite(1);
		}
		else if (size2 > 0)
		{
			retiredSlots[(size_t) start2] = ptr;
			retiredFifo.finishedWrite(1);
		}
	}

	void removeLiveBuffer(const TrackBuffer* ptr)
	{
		for (auto it = liveBuffers.begin(); it != liveBuffers.end(); ++it)
		{
			if (it->get() == ptr)
			{
				liveBuffers.erase(it);
				return;
			}
		}
	}

	// Audio-thread state
	const TrackBuffer* activeBuffer    = nullptr;
	double             outputSampleRate = 44100.0;
	int64_t            samplePos       = 0;
	bool               playing         = false;
	bool               stopping        = false;
	float              playFade        = 0.0f;
	int                playFadeSamples = 176;

	bool               jumpCrossfadeActive = false;
	int64_t            jumpOldPos          = 0;
	float              jumpFade            = 0.0f;
	int                jumpFadeSamples     = 176;

	int64_t            loopInSample    = -1;
	int64_t            loopOutSample   = -1;
	bool               loopActive      = false;
	int64_t            loopFadeSamples = 132;

	// Lock-free buffer handoff
	std::atomic<const TrackBuffer*> pendingBuffer { nullptr };
	juce::AbstractFifo              retiredFifo { kRetireCapacity };
	std::array<const TrackBuffer*, kRetireCapacity> retiredSlots {};

	// UI-thread ownership (never touched on audio thread)
	std::vector<TrackBufferPtr> liveBuffers;

	// Published atomics for UI / tests
	std::atomic<int64_t> publishedSamplePos  { 0 };
	std::atomic<double>  publishedSampleRate { 44100.0 };
	std::atomic<double>  publishedLengthSecs { 0.0 };
	std::atomic<bool>    publishedPlaying    { false };
	std::atomic<double>  publishedLoopInSecs { -1.0 };
	std::atomic<double>  publishedLoopOutSecs{ -1.0 };
	std::atomic<bool>    publishedLoopActive { false };

	JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(TrackSource)
};
