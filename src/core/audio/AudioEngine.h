#pragma once
#include <JuceHeader.h>
#include <atomic>
#include <cmath>
#include <functional>
#include "DJAudioPlayer.h"
#include "TrackBuffer.h"

/**
 * AudioEngine - facade that owns the two DJAudioPlayers and the MixerAudioSource,
 * coordinates audio rendering on the audio thread, and dispatches off-thread
 * track loading/decoding on a dedicated ThreadPool.
 */
class AudioEngine : public juce::AudioSource
{
public:
	/// Crossfader response curve (H11).
	enum class CrossfaderCurve
	{
		Smooth = 0, // Constant-power (cos/sin)
		Linear = 1, // Linear fade
		Cut    = 2  // Sharp scratch cut
	};

	/// Compute left/right crossfader gains for x in [-1.0, +1.0].
	static void computeCrossfaderGains(double x, CrossfaderCurve curve,
	                                   double& leftGain, double& rightGain) noexcept
	{
		const double clamped = juce::jlimit(-1.0, 1.0, x);
		const double t = (clamped + 1.0) * 0.5; // 0.0 = full left, 0.5 = centre, 1.0 = full right

		switch (curve)
		{
			case CrossfaderCurve::Linear:
				leftGain  = juce::jlimit(0.0, 1.0, 1.0 - t);
				rightGain = juce::jlimit(0.0, 1.0, t);
				break;
			case CrossfaderCurve::Cut:
				leftGain  = (clamped < 0.85) ? 1.0 : juce::jlimit(0.0, 1.0, (1.0 - clamped) / 0.15);
				rightGain = (clamped > -0.85) ? 1.0 : juce::jlimit(0.0, 1.0, (1.0 + clamped) / 0.15);
				break;
			case CrossfaderCurve::Smooth:
			default:
			{
				const double angle = t * juce::MathConstants<double>::halfPi;
				leftGain  = std::cos(angle);
				rightGain = std::sin(angle);
				break;
			}
		}
	}

	//==============================================================================

	class Listener
	{
	public:
		virtual ~Listener() = default;

		virtual void deckLoadingStateChanged(int deckIndex, DJAudioPlayer::LoadingState newState) = 0;

		/// Optional callback fired with the file name when a load fails (M5).
		virtual void deckLoadFailed(int /*deckIndex*/, const juce::String& /*fileName*/) {}
	};

	//==============================================================================

	explicit AudioEngine(juce::AudioFormatManager& sharedFormatManager);
	~AudioEngine() override;

	//==============================================================================
	// AudioSource

	void prepareToPlay(int samplesPerBlockExpected, double sampleRate) override;
	void getNextAudioBlock(const juce::AudioSourceChannelInfo& bufferToFill) override;
	void releaseResources() override;

	//==============================================================================
	// Player access

	DJAudioPlayer&       getPlayer(int deckIndex)       noexcept;
	const DJAudioPlayer& getPlayer(int deckIndex) const noexcept;

	//==============================================================================
	// Asynchronous track loading

	void requestLoad(int deckIndex,
	                 juce::URL audioURL,
	                 std::function<void(bool)> onComplete = {});

	/// Loading progress for deck (0.0 .. 1.0). Safe from any thread.
	float getLoadProgress(int deckIndex) const noexcept
	{
		if (deckIndex != 0 && deckIndex != 1) return 0.0f;
		return loadProgress[deckIndex].load(std::memory_order_acquire);
	}

	//==============================================================================
	// Listener registration

	void addListener   (Listener* l);
	void removeListener(Listener* l);

	//==============================================================================
	// Headphone cue routing (Plan 04: independent per deck)

	/// Toggle or set the headphone button for a deck (does NOT mute the master).
	void setHeadphoneCue(int deckIndex, bool on) noexcept;
	bool isHeadphoneCueOn(int deckIndex) const noexcept;
	bool toggleHeadphoneCue(int deckIndex) noexcept;

	/// Set whether transport CUE hold-to-preview is active on a deck.
	void setCuePreview(int deckIndex, bool active) noexcept;
	bool isCuePreviewActive(int deckIndex) const noexcept;

	/// True if the deck should be heard in the headphones (button OR preview).
	bool isDeckInHeadphones(int deckIndex) const noexcept;

	/// Mute a deck on the master while CUE hold-to-preview is active (default true).
	void setMuteMasterOnCuePreview(bool mute) noexcept;
	bool getMuteMasterOnCuePreview() const noexcept;

	/// Cue/master mix in headphones: 0.0 = cue only, 1.0 = master only.
	void setCueMasterMix(float mix) noexcept
	{
		cueMasterMix.store(juce::jlimit(0.0f, 1.0f, mix), std::memory_order_release);
	}
	float getCueMasterMix() const noexcept
	{
		return cueMasterMix.load(std::memory_order_acquire);
	}

	/// Route headphones directly to outputs 3/4 of the master audio interface.
	void setUseOutputs34ForHeadphones(bool use) noexcept
	{
		useOutputs34ForHeadphones.store(use, std::memory_order_release);
	}
	bool getUseOutputs34ForHeadphones() const noexcept
	{
		return useOutputs34ForHeadphones.load(std::memory_order_acquire);
	}

	/// Current master audio sample rate (written in prepareToPlay).
	double getMasterSampleRate() const noexcept
	{
		return masterSampleRate.load(std::memory_order_acquire);
	}

	/// Ask the headphone reading thread to clear its FIFO safely (never resets from UI thread).
	void requestHeadphoneFifoReset() noexcept
	{
		headphoneResetRequested.store(true, std::memory_order_release);
	}

	/// Consume a pending FIFO reset flag (reading thread only).
	bool consumeHeadphoneFifoReset() noexcept
	{
		return headphoneResetRequested.exchange(false, std::memory_order_acq_rel);
	}

	/// Reset the headphone FIFO (reading thread only).
	void resetHeadphoneFifo() noexcept { headphoneFifo.reset(); }

	/// Number of stereo frames currently available in the headphone FIFO.
	int getHeadphoneFifoAvailable() const noexcept { return headphoneFifo.getNumReady(); }

	/// Read stereo frames from the headphone FIFO (reading thread only).
	int readHeadphoneMix(float* destL, float* destR, int numSamples) noexcept;

	/// Latest block's finished headphone mix (stereo, audio thread only, for outputs 3/4).
	const juce::AudioBuffer<float>& getHeadphoneMixBuffer() const noexcept { return headphoneMixBuffer; }
	int getHeadphoneMixNumSamples() const noexcept { return lastHeadphoneMixSamples; }

	/// Legacy convenience wrapper (keeps single-deck callers compiling if any).
	void setCueDeck(int deckIndex) noexcept;
	int getCuedDeckIndex() const noexcept;
	DJAudioPlayer* getCuedPlayer() noexcept;

	//==============================================================================
	// Master gain, limiter & crossfader curve

	static constexpr float kMasterCeilingDb     = -0.3f;
	static constexpr float kMasterCeilingLinear = 0.96605088f; // 10^(-0.3/20)

	void setMasterOutputGain(float gain) noexcept
	{
		masterOutputGain.store(juce::jlimit(0.0f, 1.0f, gain), std::memory_order_release);
	}

	float getMasterOutputGain() const noexcept
	{
		return masterOutputGain.load(std::memory_order_acquire);
	}

	void setHeadphoneOutputGain(float gain) noexcept
	{
		headphoneOutputGain.store(juce::jlimit(0.0f, 1.0f, gain), std::memory_order_release);
	}

	float getHeadphoneOutputGain() const noexcept
	{
		return headphoneOutputGain.load(std::memory_order_acquire);
	}

	void setCrossfaderCurve(CrossfaderCurve curve) noexcept
	{
		crossfaderCurve.store((int) curve, std::memory_order_release);
	}

	CrossfaderCurve getCrossfaderCurve() const noexcept
	{
		return (CrossfaderCurve) crossfaderCurve.load(std::memory_order_acquire);
	}

	/// Returns true if the master limiter engaged since the last consume call.
	bool isMasterLimiting() const noexcept
	{
		return masterLimiting.load(std::memory_order_acquire);
	}

	/// Reads and clears the latched master limiting indicator.
	bool consumeMasterLimitingIndicator() noexcept
	{
		return masterLimiting.exchange(false, std::memory_order_acq_rel);
	}

	//==============================================================================

	class LoadJob;

	void completeLoadBuffer(int deckIndex,
	                        int generation,
	                        TrackBufferPtr buffer,
	                        juce::URL audioURL,
	                        std::function<void(bool)> onComplete);

	void completeLoad(int deckIndex,
	                  std::unique_ptr<juce::AudioFormatReaderSource> source,
	                  double sampleRate,
	                  juce::URL audioURL,
	                  std::function<void(bool)> onComplete);

	void completeLoadFailed(int deckIndex,
	                        int generation,
	                        juce::URL audioURL,
	                        std::function<void(bool)> onComplete);

	void notifyLoadingStateChanged(int deckIndex, DJAudioPlayer::LoadingState newState);

	//==============================================================================

	juce::AudioFormatManager& sharedFormatManager;
	juce::AudioFormatManager  loadFormatManager;

	DJAudioPlayer player1;
	DJAudioPlayer player2;
	juce::MixerAudioSource mixerSource;

	juce::ThreadPool loadPool { 1 };
	juce::ListenerList<Listener> listeners;

	std::atomic<int>   loadGeneration[2] { {0}, {0} };
	std::atomic<float> loadProgress[2]   { {0.0f}, {0.0f} };

	std::atomic<bool>  headphoneOn[2] { {false}, {false} };
	std::atomic<bool>  previewing[2]  { {false}, {false} };
	std::atomic<bool>  muteMasterOnCuePreview { true };
	std::atomic<float> cueMasterMix { 0.0f };
	std::atomic<bool>  useOutputs34ForHeadphones { false };
	std::atomic<bool>  headphoneResetRequested { false };
	std::atomic<double> masterSampleRate { 44100.0 };
	std::atomic<float> masterOutputGain { 1.0f };
	std::atomic<float> headphoneOutputGain { 1.0f };
	std::atomic<int>   crossfaderCurve { (int) CrossfaderCurve::Smooth };
	std::atomic<bool>  masterLimiting { false };

	static constexpr int kHeadphoneFifoSize = 32768;

private:
	void updateDeckMasterMute(int deckIndex) noexcept;

	juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> masterGainSmoother;
	juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> cueMixSmoother;
	juce::dsp::Limiter<float> masterLimiter;

	// Scratch buffers resized in prepareToPlay (no allocation on audio thread).
	juce::AudioBuffer<float> deckBuffer[2];
	juce::AudioBuffer<float> headphoneMixBuffer { 2, 512 };
	int lastHeadphoneMixSamples = 0;

	// Single lock-free stereo ring buffer for the finished headphone mix.
	juce::AbstractFifo headphoneFifo { kHeadphoneFifoSize };
	juce::AudioBuffer<float> headphoneFifoBuffer { 2, kHeadphoneFifoSize };

	JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(AudioEngine)
};
