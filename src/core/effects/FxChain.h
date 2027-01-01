
#pragma once
#include <JuceHeader.h>
#include <array>
#include <atomic>
#include <vector>
#include "FxIds.h"
#include "FxProcessor.h"
#include "FxFactory.h"

/**
 * juce::AudioSource that wraps an upstream source and runs three FX slots
 * (Pad -> Beat -> Release) on every block.
 *
 * Threading model:
 *  - All processors and scratch/history buffers are pre-allocated on the
 *    message thread before audio starts. The audio thread NEVER allocates.
 *  - Slot selection is addressed by FxId (not list position) and held in an
 *    atomic<int> per category. Unknown or unavailable IDs are ignored.
 *  - Per-slot lifecycle state (Off -> Starting -> On -> Tail -> Off) handles
 *    7 ms click-free ramps for non-tail effects, decay tails up to 10 s (or
 *    < -60 dB) for echo/reverb effects, and a 20 ms crossfade when switching
 *    Beat FX while it is engaged.
 *  - A single shared 8-second stereo history ring buffer feeds effects with
 *    needsHistory() == true (e.g. BackSpin) continuously, even when off.
 */
class FxChain : public juce::AudioSource
{
public:
	/// Number of FX categories (= number of slots, in processing order).
	static constexpr int kNumSlots = (int) FxCategory::Count;

	explicit FxChain(juce::AudioSource* upstream) noexcept : input(upstream) {}

	//==============================================================================
	// juce::AudioSource

	void prepareToPlay(int samplesPerBlockExpected, double sr) override
	{
		sampleRate = sr > 0.0 ? sr : 44100.0;
		const int maxBlock = juce::jmax(2048, samplesPerBlockExpected);

		dryBuf.setSize(2, maxBlock, false, true, true);
		fadeOutBuf.setSize(2, maxBlock, false, true, true);

		const int historyLen = (int) (sampleRate * 8.0) + 4;
		historyBuf.setSize(2, historyLen, false, true, true);
		historyWritePos = 0;
		historyValidSamples = 0;

		rampSamples      = juce::jmax(1, (int) (0.007 * sampleRate)); // 7 ms
		crossfadeSamples = juce::jmax(1, (int) (0.020 * sampleRate)); // 20 ms
		maxTailSamples   = juce::jmax(1, (int) (10.0  * sampleRate)); // 10 s

		for (int s = 0; s < kNumSlots; ++s)
		{
			slotState[s] = SlotRuntime{};
			for (auto& fx : slots[s])
				fx->prepareToPlay(maxBlock, sampleRate);
		}
	}

	void releaseResources() override {}

	void getNextAudioBlock(const juce::AudioSourceChannelInfo& info) override
	{
		if (input != nullptr) input->getNextAudioBlock(info);
		else                  info.clearActiveBufferRegion();

		processInPlace(info);
	}

	/**
	 * Process the FX slots in-place on an already-filled buffer region.
	 * Processes in chunks if numSamples exceeds pre-allocated scratch buffers
	 * so the audio thread never allocates.
	 */
	void processInPlace(const juce::AudioSourceChannelInfo& info) noexcept
	{
		if (info.buffer == nullptr || info.numSamples <= 0)
			return;

		const int numCh = juce::jmin(2, info.buffer->getNumChannels());
		if (numCh <= 0) return;

		const int maxChunk = dryBuf.getNumSamples();
		if (maxChunk <= 0) return;

		int offset = 0;
		while (offset < info.numSamples)
		{
			const int n = juce::jmin(maxChunk, info.numSamples - offset);
			juce::AudioBuffer<float> view (info.buffer->getArrayOfWritePointers(),
			                               info.buffer->getNumChannels(),
			                               info.startSample + offset,
			                               n);
			processChunk(view, numCh, n);
			offset += n;
		}
	}

	//==============================================================================
	// Setup (message-thread only, before audio starts)

	/// Build all processors for every category. Must be called once before
	/// prepareToPlay.
	void buildSlots()
	{
		for (int s = 0; s < kNumSlots; ++s)
		{
			slots[s] = FxFactory::buildCategory((FxCategory) s);
			activeIndex[s].store(0, std::memory_order_release);
			slotState[s] = SlotRuntime{};
		}
	}

	//==============================================================================
	// Selection / state (audio-thread safe)

	/// Activate a processor by stable FxId within the slot.
	/// Unknown or unavailable IDs are ignored instead of clamping to nearest.
	void setActiveById(FxCategory cat, FxId id) noexcept
	{
		const int s = (int) cat;
		if (s < 0 || s >= kNumSlots) return;

		if (id == FxId::None)
		{
			switchToIndex(s, 0, false, false);
			return;
		}

		const int idx = indexOf(cat, id);
		if (idx <= 0) return; // unknown ID: ignore
		if (! slots[s][(size_t) idx]->isAvailable()) return;

		const int prev = activeIndex[s].load(std::memory_order_acquire);
		const bool wasEngaged = (prev > 0 && prev < (int) slots[s].size())
			&& slots[s][(size_t) prev]->isEngaged();
		switchToIndex(s, idx, wasEngaged, cat == FxCategory::Beat && wasEngaged);
	}

	/// Combined selection and on/off command (audio-thread safe).
	/// Switching Beat FX while engaged crossfades over 20 ms.
	void setActiveAndEngagedById(FxCategory cat, FxId id, bool engaged) noexcept
	{
		const int s = (int) cat;
		if (s < 0 || s >= kNumSlots) return;

		if (id == FxId::None)
		{
			switchToIndex(s, 0, false, false);
			return;
		}

		const int idx = indexOf(cat, id);
		if (idx <= 0) return; // unknown ID: ignore
		if (! slots[s][(size_t) idx]->isAvailable()) return;

		const int prev = activeIndex[s].load(std::memory_order_acquire);
		const bool wasEngaged = (prev > 0 && prev < (int) slots[s].size())
			&& slots[s][(size_t) prev]->isEngaged();

		if (prev == idx)
		{
			auto& fx = *slots[s][(size_t) idx];
			if (fx.isEngaged() != engaged)
			{
				fx.setEngaged(engaged);
				if (engaged)
					slotState[s].rampGain = 0.0f;
				else
					beginTail(s, idx);
			}
			return;
		}

		const bool doCrossfade = (cat == FxCategory::Beat && wasEngaged && engaged);
		switchToIndex(s, idx, engaged, doCrossfade);
	}

	/// Legacy index-based selector. Out-of-range or unavailable indices are ignored.
	void setActiveIndex(FxCategory cat, int index) noexcept
	{
		const int s = (int) cat;
		if (s < 0 || s >= kNumSlots) return;
		if (index < 0 || index >= (int) slots[s].size()) return;
		if (index > 0 && ! slots[s][(size_t) index]->isAvailable()) return;
		switchToIndex(s, index, false, false);
	}

	/// Request an audio-thread reset of a processor by FxId (M8).
	void requestResetById(FxCategory cat, FxId id) noexcept
	{
		if (auto* fx = getProcessorById(cat, id))
			fx->requestReset();
	}

	int getActiveIndex(FxCategory cat) const noexcept
	{
		const int s = (int) cat;
		if (s < 0 || s >= kNumSlots) return 0;
		return activeIndex[s].load(std::memory_order_acquire);
	}

	FxId getActiveId(FxCategory cat) const noexcept
	{
		const int s = (int) cat;
		if (s < 0 || s >= kNumSlots) return FxId::None;
		const int idx = activeIndex[s].load(std::memory_order_acquire);
		if (idx < 0 || idx >= (int) slots[s].size()) return FxId::None;
		return slots[s][(size_t) idx]->getId();
	}

	FxProcessor* getActiveProcessor(FxCategory cat) noexcept
	{
		const int s = (int) cat;
		if (s < 0 || s >= kNumSlots) return nullptr;
		const int idx = activeIndex[s].load(std::memory_order_acquire);
		if (idx < 0 || idx >= (int) slots[s].size()) return nullptr;
		return slots[s][(size_t) idx].get();
	}

	FxProcessor* getProcessorById(FxCategory cat, FxId id) noexcept
	{
		const int idx = indexOf(cat, id);
		if (idx < 0) return nullptr;
		return slots[(int) cat][(size_t) idx].get();
	}

	const std::vector<std::unique_ptr<FxProcessor>>& getProcessors(FxCategory cat) const noexcept
	{
		return slots[(int) cat];
	}

	/// Find the position of an FxId within a category's processor list.
	/// Returns -1 if not found.
	int indexOf(FxCategory cat, FxId id) const noexcept
	{
		const int s = (int) cat;
		if (s < 0 || s >= kNumSlots) return -1;
		const auto& list = slots[s];
		for (int i = 0; i < (int) list.size(); ++i)
			if (list[(size_t) i]->getId() == id) return i;
		return -1;
	}

	/// Push BPM update to every processor (so beat-synced effects retrack).
	void setBpm(double bpmValue) noexcept
	{
		for (int s = 0; s < kNumSlots; ++s)
			for (auto& fx : slots[s])
				fx->setBpm(bpmValue);
	}

private:
	struct SlotRuntime
	{
		int   tailIndex      = -1;   // outgoing processor in Tail/crossfade state
		int   tailElapsed    = 0;    // samples spent in tail
		int   fadePos        = 0;    // crossfade sample counter
		int   fadeTotal      = 0;    // crossfade duration in samples (0 = inactive)
		float rampGain       = 0.0f; // 0..1 envelope for non-tail effects
		bool  rampingOut     = false;
	};

	void switchToIndex(int s, int newIdx, bool engageNew, bool crossfade) noexcept
	{
		const int prev = activeIndex[s].exchange(newIdx, std::memory_order_acq_rel);
		if (prev == newIdx) return;

		if (prev > 0 && prev < (int) slots[s].size())
		{
			auto& oldFx = *slots[s][(size_t) prev];
			if (oldFx.isEngaged())
			{
				oldFx.setEngaged(false);
				if (crossfade && crossfadeSamples > 0)
				{
					slotState[s].tailIndex   = prev;
					slotState[s].tailElapsed = 0;
					slotState[s].fadePos     = 0;
					slotState[s].fadeTotal   = crossfadeSamples;
					slotState[s].rampingOut  = false;
				}
				else
				{
					beginTail(s, prev);
				}
			}
		}

		if (newIdx > 0 && newIdx < (int) slots[s].size())
		{
			auto& newFx = *slots[s][(size_t) newIdx];
			newFx.setEngaged(engageNew);
			if (engageNew && ! crossfade)
				slotState[s].rampGain = 0.0f;
			else if (engageNew && crossfade)
				slotState[s].rampGain = 1.0f;
		}
	}

	void beginTail(int s, int idx) noexcept
	{
		if (idx <= 0 || idx >= (int) slots[s].size()) return;
		auto& fx = *slots[s][(size_t) idx];
		slotState[s].tailIndex   = idx;
		slotState[s].tailElapsed = 0;
		slotState[s].fadePos     = 0;
		slotState[s].fadeTotal   = 0;
		slotState[s].rampingOut  = ! fx.hasTail();
		if (fx.hasTail())
			fx.setState(FxState::Tail);
		else
			fx.setState(FxState::Tail);
	}

	void appendHistory(const juce::AudioBuffer<float>& view, int numCh, int n) noexcept
	{
		const int hLen = historyBuf.getNumSamples();
		if (hLen <= 0) return;

		for (int c = 0; c < numCh; ++c)
		{
			const float* src = view.getReadPointer(c);
			float* dst = historyBuf.getWritePointer(c);
			int wp = historyWritePos;
			for (int i = 0; i < n; ++i)
			{
				dst[wp] = src[i];
				if (++wp >= hLen) wp = 0;
			}
		}
		historyWritePos = (historyWritePos + n) % hLen;
		historyValidSamples = juce::jmin(hLen, historyValidSamples + n);
	}

	void processChunk(juce::AudioBuffer<float>& view, int numCh, int n) noexcept
	{
		// Continuously record into the shared 8-second history buffer.
		appendHistory(view, numCh, n);

		// Consume any pending audio-thread resets across all processors.
		for (int s = 0; s < kNumSlots; ++s)
		{
			for (auto& fx : slots[s])
				if (fx->consumePendingReset())
					fx->onParametersReset();
		}

		// Run slots in fixed order: Pad -> Beat -> Release.
		for (int s = 0; s < kNumSlots; ++s)
		{
			auto& rt = slotState[s];
			const int idx = activeIndex[s].load(std::memory_order_acquire);

			// Active crossfade when switching Beat FX while engaged (20 ms).
			if (rt.fadeTotal > 0 && rt.tailIndex > 0 && rt.tailIndex < (int) slots[s].size())
			{
				auto& oldFx = *slots[s][(size_t) rt.tailIndex];
				for (int c = 0; c < numCh; ++c)
					fadeOutBuf.copyFrom(c, 0, view, c, 0, n);

				juce::AudioBuffer<float> oldView (fadeOutBuf.getArrayOfWritePointers(), numCh, 0, n);
				if (! oldFx.isBypassed())
				{
					if (oldFx.needsHistory())
						oldFx.setSharedHistory(&historyBuf, historyWritePos, historyValidSamples);
					oldFx.process(oldView);
				}

				if (idx > 0 && idx < (int) slots[s].size())
				{
					auto& newFx = *slots[s][(size_t) idx];
					if (! newFx.isBypassed() && newFx.isEngaged())
					{
						if (newFx.needsHistory())
							newFx.setSharedHistory(&historyBuf, historyWritePos, historyValidSamples);
						newFx.process(view);
						if (newFx.getState() == FxState::Starting)
							newFx.setState(FxState::On);
					}
				}

				for (int i = 0; i < n; ++i)
				{
					const float t = juce::jlimit(0.0f, 1.0f, (float) rt.fadePos / (float) rt.fadeTotal);
					for (int c = 0; c < numCh; ++c)
					{
						float* dst = view.getWritePointer(c);
						const float* oldS = fadeOutBuf.getReadPointer(c);
						dst[i] = oldS[i] * (1.0f - t) + dst[i] * t;
					}
					if (rt.fadePos < rt.fadeTotal) ++rt.fadePos;
				}

				if (rt.fadePos >= rt.fadeTotal)
				{
					oldFx.setState(FxState::Off);
					rt.tailIndex = -1;
					rt.fadeTotal = 0;
				}
				continue;
			}

			// Process active processor
			bool ranActive = false;
			if (idx > 0 && idx < (int) slots[s].size())
			{
				auto& fx = *slots[s][(size_t) idx];
				if (fx.isEngaged() && ! fx.isBypassed())
				{
					ranActive = true;
					if (fx.needsHistory())
						fx.setSharedHistory(&historyBuf, historyWritePos, historyValidSamples);

					const bool needRamp = (! fx.hasTail() && rt.rampGain < 1.0f);
					if (needRamp)
					{
						for (int c = 0; c < numCh; ++c)
							dryBuf.copyFrom(c, 0, view, c, 0, n);
					}

					fx.process(view);

					if (needRamp)
					{
						const float inc = 1.0f / (float) rampSamples;
						for (int i = 0; i < n; ++i)
						{
							const float g = rt.rampGain;
							for (int c = 0; c < numCh; ++c)
							{
								float* w = view.getWritePointer(c);
								const float* d = dryBuf.getReadPointer(c);
								w[i] = d[i] + (w[i] - d[i]) * g;
							}
							rt.rampGain = juce::jmin(1.0f, rt.rampGain + inc);
						}
						if (rt.rampGain >= 1.0f)
							fx.setState(FxState::On);
					}
					else if (fx.getState() == FxState::Starting)
					{
						fx.setState(FxState::On);
					}
				}
			}

			// Process outgoing tail if present (separate from active processor)
			if (rt.tailIndex > 0 && rt.tailIndex < (int) slots[s].size()
				&& (! ranActive || rt.tailIndex != idx))
			{
				auto& tailFx = *slots[s][(size_t) rt.tailIndex];
				if (tailFx.isBypassed())
				{
					tailFx.setState(FxState::Off);
					rt.tailIndex = -1;
					rt.rampingOut = false;
				}
				else if (tailFx.hasTail())
				{
					// Echo / Delay / Reverb tail: processor stops feeding input
					// and outputs decaying wet tail until silent (< -60 dB) or 10 s.
					tailFx.process(view);
					rt.tailElapsed += n;
					if (tailFx.isTailSilent() || rt.tailElapsed >= maxTailSamples)
					{
						tailFx.setState(FxState::Off);
						rt.tailIndex = -1;
						rt.tailElapsed = 0;
					}
				}
				else if (rt.rampingOut)
				{
					// Short 7 ms ramp-out for non-tail effects
					for (int c = 0; c < numCh; ++c)
						dryBuf.copyFrom(c, 0, view, c, 0, n);

					if (tailFx.needsHistory())
						tailFx.setSharedHistory(&historyBuf, historyWritePos, historyValidSamples);
					tailFx.process(view);

					const float dec = 1.0f / (float) rampSamples;
					for (int i = 0; i < n; ++i)
					{
						const float g = rt.rampGain;
						for (int c = 0; c < numCh; ++c)
						{
							float* w = view.getWritePointer(c);
							const float* d = dryBuf.getReadPointer(c);
							w[i] = d[i] + (w[i] - d[i]) * g;
						}
						rt.rampGain = juce::jmax(0.0f, rt.rampGain - dec);
					}
					if (rt.rampGain <= 0.0f)
					{
						tailFx.setState(FxState::Off);
						rt.tailIndex = -1;
						rt.rampingOut = false;
					}
				}
				else
				{
					tailFx.setState(FxState::Off);
					rt.tailIndex = -1;
				}
			}
		}
	}

	double sampleRate       = 44100.0;
	int    rampSamples      = 309;
	int    crossfadeSamples = 882;
	int    maxTailSamples   = 441000;

	juce::AudioBuffer<float> dryBuf;
	juce::AudioBuffer<float> fadeOutBuf;
	juce::AudioBuffer<float> historyBuf;
	int historyWritePos     = 0;
	int historyValidSamples = 0;

	juce::AudioSource* input = nullptr;
	std::array<std::vector<std::unique_ptr<FxProcessor>>, kNumSlots> slots;
	std::array<std::atomic<int>, kNumSlots> activeIndex { { {0}, {0}, {0} } };
	std::array<SlotRuntime, kNumSlots> slotState;

	JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(FxChain)
};
