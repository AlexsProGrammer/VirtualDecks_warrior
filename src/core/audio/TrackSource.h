#pragma once
#include <JuceHeader.h>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <vector>
#include "../analysis/BeatMath.h"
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
	static constexpr double kScratchReturnMs = 50.0;
	static constexpr int    kRetireCapacity  = 16;
	static constexpr double kMinLoopBeats    = 1.0 / 32.0;
	static constexpr double kMaxLoopBeats    = 64.0;

	/// Per-type waiting quantized action slots (so a loop-out never cancels a hot cue).
	enum class QuantizedSlot : int
	{
		Jump     = 0,
		LoopIn   = 1,
		LoopOut  = 2,
		BeatJump = 3,
		Count    = 4
	};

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

		// Check if a new immutable beat-grid snapshot arrived; if so, recompute
		// any pending quantized action target samples against the new grid.
		refreshPendingTargetsIfGridChanged();

		// Plan 12 (H36): real-time forward/backward scratching with smooth
		// return to normal playback within ~50 ms after release.
		const bool scratchOn = scratchActive.load(std::memory_order_acquire);
		if (scratchOn || scratchReturnActive)
		{
			if (! scratchWasActive && scratchOn)
			{
				scratchFracPos      = (double) samplePos;
				scratchCurrentSpeed = playing ? 1.0 : 0.0;
				scratchWasActive    = true;
				scratchReturnActive = false;
			}
			else if (scratchWasActive && ! scratchOn)
			{
				scratchWasActive = false;
				if (playing)
					scratchReturnActive = true;
				else
				{
					scratchCurrentSpeed = 0.0;
					outBuf->clear(startOff, numSamps);
					publishState();
					return;
				}
			}

			const double targetSpd = scratchOn
				? juce::jlimit(-4.0, 4.0, scratchSpeedTarget.load(std::memory_order_acquire))
				: 1.0;
			const double sr = currentBufferSampleRate();
			const double returnSamples = juce::jmax(1.0, sr * (kScratchReturnMs * 0.001));
			const double speedStep = 1.0 / returnSamples;

			for (int i = 0; i < numSamps; ++i)
			{
				const double diff = targetSpd - scratchCurrentSpeed;
				if (std::abs(diff) <= speedStep)
					scratchCurrentSpeed = targetSpd;
				else
					scratchCurrentSpeed += (diff > 0.0 ? speedStep : -speedStep);

				const int64_t idx0 = juce::jlimit<int64_t>(0, trackLen - 1, (int64_t) std::floor(scratchFracPos));
				const int64_t idx1 = juce::jmin<int64_t>(trackLen - 1, idx0 + 1);
				const float frac = (float) juce::jlimit(0.0, 1.0, scratchFracPos - (double) idx0);

				for (int ch = 0; ch < numOutCh; ++ch)
				{
					const int srcCh = juce::jmin(ch, numSrcCh - 1);
					const float* srcPtr = src.getReadPointer(srcCh);
					outBuf->getWritePointer(ch, startOff)[i] = srcPtr[idx0] * (1.0f - frac) + srcPtr[idx1] * frac;
				}

				scratchFracPos = juce::jlimit(0.0, (double) (trackLen - 1), scratchFracPos + scratchCurrentSpeed);
			}

			samplePos = juce::jlimit<int64_t>(0, trackLen, (int64_t) std::llround(scratchFracPos));
			if (scratchReturnActive && std::abs(scratchCurrentSpeed - 1.0) <= speedStep * 1.5)
			{
				scratchReturnActive = false;
				scratchCurrentSpeed = 1.0;
			}

			publishState();
			return;
		}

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

			// Fire any sample-exact quantized actions whose targetSample is reached.
			if (playing)
				fireDueQuantizedActions(samplePos);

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

		// Plan 09: jumping outside an active loop ends it; jumping inside keeps it.
		if (loopActive && loopInSample >= 0 && loopOutSample > loopInSample)
		{
			if (target < loopInSample || target >= loopOutSample)
				loopActive = false;
		}

		// Recalculate pending quantized action targets after a jump.
		recalculatePendingTargets();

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

	void setLoop(double inSecs, double outSecs, bool active) noexcept
	{
		swapPendingBuffer();
		const double sr = currentBufferSampleRate();
		const int64_t trackLen = activeBuffer != nullptr ? activeBuffer->lengthInSamples : 0;
		if (inSecs < 0.0 || outSecs <= inSecs || sr <= 0.0)
		{
			clearLoop();
			return;
		}
		int64_t inS  = juce::jlimit<int64_t>(0, trackLen, (int64_t) std::llround(inSecs * sr));
		int64_t outS = juce::jlimit<int64_t>(0, trackLen, (int64_t) std::llround(outSecs * sr));
		const int64_t minLoop = juce::jmax<int64_t>(1, (int64_t) std::llround(0.005 * sr));
		if (outS - inS >= minLoop)
		{
			loopInSample  = inS;
			loopOutSample = outS;
			loopActive    = active;
			// Plan 09 (H9, M6): never move samplePos when restoring/setting a loop!
			publishState();
		}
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
		const double sr = currentBufferSampleRate();
		int64_t minLen = 1;
		if (const auto* g = loadGridSnapshot(); g != nullptr && g->isValid() && sr > 0.0)
		{
			const double spb = BeatMath::secondsPerBeat(g->bpm);
			minLen = juce::jmax<int64_t>(1, (int64_t) std::llround(kMinLoopBeats * spb * sr));
		}
		const int64_t curLen  = loopOutSample - loopInSample;
		const int64_t halfLen = juce::jmax<int64_t>(minLen, curLen / 2);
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
		const double sr = currentBufferSampleRate();
		const int64_t trackLen = activeBuffer != nullptr ? activeBuffer->lengthInSamples : 0;
		int64_t maxLen = trackLen;
		if (const auto* g = loadGridSnapshot(); g != nullptr && g->isValid() && sr > 0.0)
		{
			const double spb = BeatMath::secondsPerBeat(g->bpm);
			maxLen = juce::jmin<int64_t>(trackLen, (int64_t) std::llround(kMaxLoopBeats * spb * sr));
		}
		const int64_t curLen    = loopOutSample - loopInSample;
		const int64_t targetLen = juce::jmin<int64_t>(curLen * 2, maxLen);
		loopOutSample = juce::jmin<int64_t>(loopInSample + targetLen, trackLen);
		publishState();
	}

	void moveLoopBySeconds(double deltaSecs) noexcept
	{
		swapPendingBuffer();
		if (loopInSample < 0 || loopOutSample <= loopInSample)
			return;
		const double sr = currentBufferSampleRate();
		const int64_t trackLen = activeBuffer != nullptr ? activeBuffer->lengthInSamples : 0;
		const int64_t deltaSamps = (int64_t) std::llround(deltaSecs * sr);
		const int64_t loopLen    = loopOutSample - loopInSample;
		int64_t newIn = juce::jlimit<int64_t>(0, juce::jmax<int64_t>(0, trackLen - loopLen), loopInSample + deltaSamps);
		const int64_t actualShift = newIn - loopInSample;
		loopInSample  = newIn;
		loopOutSample = newIn + loopLen;
		if (loopActive && actualShift != 0)
		{
			int64_t nextPos = juce::jlimit<int64_t>(loopInSample, loopOutSample - 1, samplePos + actualShift);
			if (playing && nextPos != samplePos && jumpFadeSamples > 0)
			{
				jumpOldPos          = samplePos;
				jumpFade            = 0.0f;
				jumpCrossfadeActive = true;
			}
			samplePos = nextPos;
		}
		publishState();
	}

	void clearLoop() noexcept
	{
		loopInSample  = -1;
		loopOutSample = -1;
		loopActive    = false;
		publishState();
	}

	//==============================================================================
	// Immutable beat-grid snapshot & sample-exact quantized actions (Plan 09)

	void setGridSnapshotSource(const std::atomic<const BeatGridSnapshot*>* src) noexcept
	{
		gridSnapshotSource = src;
	}

	void scheduleQuantizedAction(QuantizedSlot slot, double targetBeat, double param) noexcept
	{
		const int idx = (int) slot;
		if (idx < 0 || idx >= (int) QuantizedSlot::Count)
			return;
		auto& s = pendingSlots[(size_t) idx];
		s.valid      = true;
		s.slot       = slot;
		s.targetBeat = targetBeat;
		s.param      = param;
		s.targetSample = computeTargetSample(targetBeat);
		publishPendingMask();
	}

	void cancelQuantizedAction(int slotIdx) noexcept
	{
		if (slotIdx < 0)
		{
			for (auto& s : pendingSlots)
				s.valid = false;
		}
		else if (slotIdx < (int) QuantizedSlot::Count)
		{
			pendingSlots[(size_t) slotIdx].valid = false;
		}
		publishPendingMask();
	}

	bool isPendingSlotActive(QuantizedSlot slot) const noexcept
	{
		const int idx = (int) slot;
		if (idx < 0 || idx >= (int) QuantizedSlot::Count)
			return false;
		return (publishedPendingMask.load(std::memory_order_acquire) & (1u << idx)) != 0u;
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
		for (auto& s : pendingSlots)
			s.valid = false;
		publishPendingMask();

		updateFadeLengths();
		publishState();
	}

	void setScratchSpeed(double speed) noexcept
	{
		scratchSpeedTarget.store(juce::jlimit(-4.0, 4.0, speed), std::memory_order_release);
		scratchActive.store(true, std::memory_order_release);
	}

	void stopScratch() noexcept
	{
		scratchActive.store(false, std::memory_order_release);
	}

	bool isScratching() const noexcept
	{
		return scratchActive.load(std::memory_order_acquire);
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

	struct ScheduledAction
	{
		bool          valid        = false;
		QuantizedSlot slot         = QuantizedSlot::Jump;
		double        targetBeat   = 0.0;
		double        param        = 0.0;
		int64_t       targetSample = -1;
	};

	const BeatGridSnapshot* loadGridSnapshot() const noexcept
	{
		return gridSnapshotSource != nullptr
			? gridSnapshotSource->load(std::memory_order_acquire)
			: nullptr;
	}

	int64_t computeTargetSample(double targetBeat) const noexcept
	{
		const auto* g = loadGridSnapshot();
		const double sr = currentBufferSampleRate();
		if (g == nullptr || ! g->isValid() || sr <= 0.0)
			return -1;
		const double targetSecs = BeatMath::beatToSeconds(targetBeat, *g);
		return (int64_t) std::llround(targetSecs * sr);
	}

	void refreshPendingTargetsIfGridChanged() noexcept
	{
		const auto* g = loadGridSnapshot();
		const uint64_t ver = (g != nullptr) ? g->version : 0;
		if (ver == lastObservedGridVersion)
			return;
		lastObservedGridVersion = ver;
		recalculatePendingTargets();
	}

	void recalculatePendingTargets() noexcept
	{
		for (auto& s : pendingSlots)
		{
			if (! s.valid)
				continue;
			s.targetSample = computeTargetSample(s.targetBeat);
		}
	}

	void publishPendingMask() noexcept
	{
		uint32_t mask = 0;
		for (size_t i = 0; i < pendingSlots.size(); ++i)
		{
			if (pendingSlots[i].valid)
				mask |= (1u << i);
		}
		publishedPendingMask.store(mask, std::memory_order_release);
	}

	void fireDueQuantizedActions(int64_t currentSamplePos) noexcept
	{
		bool changed = false;
		for (auto& s : pendingSlots)
		{
			if (! s.valid || s.targetSample < 0)
				continue;
			if (currentSamplePos < s.targetSample)
				continue;

			const auto   slot  = s.slot;
			const double param = s.param;
			s.valid = false;
			changed = true;

			switch (slot)
			{
				case QuantizedSlot::Jump:
				{
					const double sr = currentBufferSampleRate();
					const int64_t trackLen = activeBuffer != nullptr ? activeBuffer->lengthInSamples : 0;
					int64_t target = juce::jlimit<int64_t>(0, trackLen, (int64_t) std::llround(param * sr));
					if (playing && target != samplePos && jumpFadeSamples > 0)
					{
						jumpOldPos          = samplePos;
						jumpFade            = 0.0f;
						jumpCrossfadeActive = true;
					}
					samplePos = target;
					if (loopActive && loopInSample >= 0 && loopOutSample > loopInSample)
					{
						if (target < loopInSample || target >= loopOutSample)
							loopActive = false;
					}
					break;
				}
				case QuantizedSlot::LoopIn:
					loopInSample = s.targetSample;
					if (loopOutSample >= 0 && loopInSample >= loopOutSample)
					{
						loopOutSample = -1;
						loopActive    = false;
					}
					break;
				case QuantizedSlot::LoopOut:
					if (loopInSample >= 0 && s.targetSample > loopInSample)
					{
						const int64_t minLoop = juce::jmax<int64_t>(1, (int64_t) std::llround(0.005 * currentBufferSampleRate()));
						if (s.targetSample - loopInSample >= minLoop)
						{
							loopOutSample = s.targetSample;
							loopActive    = true;
							// Wrap immediately into the loop at the exact boundary sample.
							if (playing && samplePos >= loopOutSample)
							{
								if (jumpFadeSamples > 0)
								{
									jumpOldPos          = samplePos;
									jumpFade            = 0.0f;
									jumpCrossfadeActive = true;
								}
								samplePos = loopInSample;
							}
						}
					}
					break;
				case QuantizedSlot::BeatJump:
				{
					const auto* g = loadGridSnapshot();
					const double sr = currentBufferSampleRate();
					if (g != nullptr && g->isValid() && sr > 0.0)
					{
						const double spb = BeatMath::secondsPerBeat(g->bpm);
						const int64_t trackLen = activeBuffer != nullptr ? activeBuffer->lengthInSamples : 0;
						const int64_t deltaSamps = (int64_t) std::llround(param * spb * sr);
						int64_t target = juce::jlimit<int64_t>(0, trackLen, currentSamplePos + deltaSamps);
						if (playing && target != samplePos && jumpFadeSamples > 0)
						{
							jumpOldPos          = samplePos;
							jumpFade            = 0.0f;
							jumpCrossfadeActive = true;
						}
						samplePos = target;
						if (loopActive && loopInSample >= 0 && loopOutSample > loopInSample)
						{
							if (target < loopInSample || target >= loopOutSample)
								loopActive = false;
						}
					}
					break;
				}
				default:
					break;
			}
		}

		if (changed)
		{
			publishPendingMask();
			publishState();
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

	// Plan 12 (H36): real-time scratch velocity control
	std::atomic<bool>   scratchActive      { false };
	std::atomic<double> scratchSpeedTarget { 1.0 };
	bool                scratchWasActive   = false;
	bool                scratchReturnActive = false;
	double              scratchFracPos     = 0.0;
	double              scratchCurrentSpeed = 1.0;

	// Plan 09: per-type quantized pending actions & immutable beat-grid snapshot
	const std::atomic<const BeatGridSnapshot*>* gridSnapshotSource = nullptr;
	uint64_t           lastObservedGridVersion = 0;
	std::array<ScheduledAction, (size_t) QuantizedSlot::Count> pendingSlots {};
	std::atomic<uint32_t> publishedPendingMask { 0 };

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
