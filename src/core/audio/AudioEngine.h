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
	// Headphone cue routing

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

	std::atomic<int>   cueDeckIndex { -1 };
	std::atomic<float> masterOutputGain { 1.0f };
	std::atomic<float> headphoneOutputGain { 1.0f };
	std::atomic<int>   crossfaderCurve { (int) CrossfaderCurve::Smooth };
	std::atomic<bool>  masterLimiting { false };

private:
	juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> masterGainSmoother;
	juce::dsp::Limiter<float> masterLimiter;

	JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(AudioEngine)
};
