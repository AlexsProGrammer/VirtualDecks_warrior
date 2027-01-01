
#pragma once
#include <JuceHeader.h>
#include <atomic>
#include <vector>
#include "FxIds.h"
#include "FxParameter.h"

/**
 * Lifecycle state of an FxProcessor managed by FxChain.
 */
enum class FxState : int
{
	Off = 0,
	Starting,
	On,
	Tail
};

/**
 * Abstract base class for any effect that can sit in a FxChain slot.
 *
 * Lifetime: instances are owned by FxChain. They are constructed on the
 * message thread before the audio device is opened, prepared once via
 * prepareToPlay(), and from then on only audio-thread-safe methods may be
 * invoked: process(), setEngaged(), setBpm(), requestReset(), and
 * FxParameter::set() through the parameter list.
 *
 * Engagement model:
 *  - "engaged" = effect is actively producing wet audio. Categories use this
 *    differently:
 *      Pad     : engaged only while the user holds a tile (momentary)
 *      Beat    : engaged while latched ON
 *      Release : engaged only while the user holds a tile (takeover)
 *  - "bypassed" = parameter-modal toggle that hard-skips processing even when
 *    engaged. Used by the "bypass" checkbox in the modal.
 *
 * When neither engaged, in tail, nor bypassed, process() is skipped by FxChain
 * (block passes through untouched).
 */
class FxProcessor
{
public:
	virtual ~FxProcessor() = default;

	/// Stable identifier for factory + persistence lookup.
	virtual FxId getId() const noexcept = 0;

	/// Display name shown on tiles and in the parameter modal title.
	virtual juce::String getName() const = 0;

	/// False for unimplemented stub effects so the UI hides them while keeping
	/// their FxId values valid for persisted settings.
	virtual bool isAvailable() const noexcept { return true; }

	/// True if the effect reads from the deck's shared 8-second history buffer
	/// (e.g. BackSpin) so audio is immediately available on engage.
	virtual bool needsHistory() const noexcept { return false; }

	/// True for effects with an audible decay tail after release (Echo, Delay,
	/// Reverb). FxChain keeps calling process() during Tail state until
	/// isTailSilent() returns true or 10 seconds have passed.
	virtual bool hasTail() const noexcept { return false; }

	/// Returns true when the tail output has fallen below -60 dB.
	virtual bool isTailSilent() const noexcept { return true; }

	/// Provides read access to the shared 8-second deck history ring buffer.
	/// Called on the audio thread before process() when needsHistory() is true.
	virtual void setSharedHistory(const juce::AudioBuffer<float>* /*history*/,
	                              int /*writePos*/,
	                              int /*validSamples*/) noexcept {}

	/// One-time setup. Called on the message thread before audio starts.
	virtual void prepareToPlay(int samplesPerBlockExpected, double sampleRate)
	{
		blockSize = samplesPerBlockExpected;
		this->sampleRate = sampleRate;
	}

	/// Process audio in-place. Called on the audio thread, every block,
	/// when active (Starting, On, or Tail) and !isBypassed(). Implementations
	/// must not allocate, lock, clear whole buffers, or block.
	virtual void process(juce::AudioBuffer<float>& buffer) = 0;

	/// Optional: called on the audio thread when the effect transitions from
	/// disengaged to engaged (or vice-versa). Lets DSP reset valid-sample
	/// counters, arm capture, or stop feeding a tail.
	virtual void onEngageChanged(bool /*nowEngaged*/) {}

	/// Audio-thread setter. Stores in atomic + invokes onEngageChanged if changed.
	void setEngaged(bool e) noexcept
	{
		const bool prev = engaged.exchange(e, std::memory_order_acq_rel);
		if (prev != e)
		{
			if (e)
				setState(FxState::Starting);
			else
				setState(hasTail() ? FxState::Tail : FxState::Off);
			onEngageChanged(e);
		}
	}

	bool isEngaged()  const noexcept { return engaged.load(std::memory_order_acquire); }

	FxState getState() const noexcept { return state.load(std::memory_order_acquire); }
	void    setState(FxState s) noexcept { state.store(s, std::memory_order_release); }

	void setBypassed(bool b) noexcept { bypassed.store(b, std::memory_order_release); }
	bool isBypassed() const noexcept { return bypassed.load(std::memory_order_acquire); }

	/// Push current playback BPM (already adjusted by speed ratio).
	/// Beat-synced effects use this to recompute internal time constants.
	virtual void setBpm(double bpmValue) noexcept { currentBpm.store(bpmValue, std::memory_order_release); }
	double getBpm() const noexcept { return currentBpm.load(std::memory_order_acquire); }

	/// Read-only parameter list. UI builds the modal from this; audio-thread
	/// process() reads parameter values via params[i].get().
	std::vector<FxParameter>&       getParameters()       noexcept { return params; }
	const std::vector<FxParameter>& getParameters() const noexcept { return params; }

	/// Reset every parameter to its default and request an audio-thread DSP
	/// state reset. Never clears buffers directly on the UI thread (M8).
	void resetParameters() noexcept
	{
		for (auto& p : params) p.resetToDefault();
		requestReset();
	}

	/// Flag a reset to be executed on the audio thread on the next block (M8).
	void requestReset() noexcept { resetPending.store(true, std::memory_order_release); }

	/// Audio-thread helper: returns true once per requestReset() call.
	bool consumePendingReset() noexcept { return resetPending.exchange(false, std::memory_order_acq_rel); }

	/// Executed on the audio thread when a reset command is consumed.
	virtual void onParametersReset() {}

protected:
	int    blockSize  = 0;
	double sampleRate = 44100.0;
	std::vector<FxParameter> params;

private:
	std::atomic<bool>    engaged      { false };
	std::atomic<bool>    bypassed     { false };
	std::atomic<bool>    resetPending { false };
	std::atomic<FxState> state        { FxState::Off };
	std::atomic<double>  currentBpm   { 0.0 };
};
