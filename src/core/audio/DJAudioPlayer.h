#pragma once
#include <JuceHeader.h>
#include <array>
#include <atomic>
#include "../analysis/BeatGrid.h"
#include "../analysis/BeatMath.h"
#include "../effects/AudioCommandFifo.h"
#include "../effects/FxChain.h"
#include "TrackBuffer.h"
#include "TrackSource.h"
#include "KeyLock.h"

/**
 * Definition of a DJAudioplayer
 *
 * An AudioSource class that contains general player functionality.
 *
 * Signal path (Plan 03):
 *   TrackBuffer -> TrackSource (play/pause fades, jumps, exact loop, crossfade)
 *               -> tempo (resampling)
 *               -> trim (-12 to +12 dB, smoothed)
 *               -> 3-band Linkwitz-Riley EQ (250 Hz / 2.5 kHz, all-pass aligned)
 *               -> HP/LP filter (smoothed, 32-sample sub-block coeff update)
 *               -> FxChain (Pad -> Beat -> Release)
 *               -> [headphone cue tap]
 *               -> fader x crossfader (smoothed)
 *               -> [cue mute ramp]
 *               -> output
 */
class DJAudioPlayer : public juce::AudioSource {
public:

	//==============================================================================

	explicit DJAudioPlayer(juce::AudioFormatManager& formatManager);
	~DJAudioPlayer() override;

	//==============================================================================

	void prepareToPlay(int samplesPerBlockExpected, double sampleRate) override;
	void getNextAudioBlock(const juce::AudioSourceChannelInfo& bufferToFill) override;
	void releaseResources() override;

	//==============================================================================

	/// Start playback (queued on the command FIFO, never blocks).
	void start();

	/// Stop playback (queued on the command FIFO, returns immediately even if no audio device runs).
	void stop();

	/// Returns true if the player is currently playing (or has a pending Start).
	bool isPlaying();

	/// Returns true if player is loaded with an audio file.
	bool isLoaded();

	/// Returns the juce::URL of the loaded audio file.
	juce::URL returnURL();

	/// Synchronous load (legacy helper; prefer AudioEngine::requestLoad).
	void loadURL(juce::URL audioURL);

	/// Install a pre-decoded in-memory TrackBuffer. Must be called on the message thread.
	void installTrackBuffer(TrackBufferPtr buffer, juce::URL audioURL);

	/**
	 * Install a pre-built AudioFormatReaderSource. For tracks up to
	 * TrackBuffer::kMaxInMemorySeconds, decodes into a TrackBuffer for
	 * dropout-free playback and exact loops; longer tracks fall back to
	 * streaming via AudioTransportSource.
	 */
	void installLoadedSource(std::unique_ptr<juce::AudioFormatReaderSource> newSource,
	                         double sampleRate,
	                         juce::URL audioURL);

	/// Return the current in-memory TrackBuffer (for BPM / waveform reuse). UI thread only.
	TrackBufferPtr getTrackBuffer() const;

	/// Reclaim any TrackBuffers that the audio thread has finished reading. UI thread only.
	void reclaimRetiredBuffers();

	//==============================================================================

	enum class LoadingState { Idle, Loading, Loaded, Failed };

	LoadingState getLoadingState() const noexcept { return loadingState.load(std::memory_order_acquire); }
	void markLoading() noexcept { loadingState.store(LoadingState::Loading, std::memory_order_release); }
	void markLoadFailed() noexcept { loadingState.store(LoadingState::Failed, std::memory_order_release); }

	//==============================================================================

	float getRMSLevel();
	double getPositionRelative();
	double getCurrentPositionSeconds() const noexcept;
	double getLengthInSeconds();

	/// Returns true if the deck clipped since the last consumeClipIndicator() call.
	bool isClipping() const noexcept { return clipping.load(std::memory_order_acquire); }

	/// Reads and clears the latched per-deck clip indicator.
	bool consumeClipIndicator() noexcept { return clipping.exchange(false, std::memory_order_acq_rel); }

	//==============================================================================
	// Continuous controls (atomic "latest value wins", smoothed on audio thread)

	/// Set fader (isVol=true) or crossfader (isVol=false) gain, 0.0 .. 1.0.
	void setGain(double gain, bool isVol = true);

	/// Set per-deck trim gain in dB (-12.0 .. +12.0).
	void setTrimDb(double db);

	/// Get per-deck trim gain in dB.
	double getTrimDb() const noexcept { return trimDbTarget.load(std::memory_order_acquire); }

	/// Set speed/resampling ratio (0.0 .. 100.0).
	void setSpeed(double ratio);

	/// Plan 12 (H36): real-time scratch velocity (positive = forward, negative = backward).
	void setScratchSpeed(double speed) noexcept { trackSource.setScratchSpeed(speed); }
	void stopScratch() noexcept { trackSource.stopScratch(); }
	bool isScratching() const noexcept { return trackSource.isScratching(); }

	/// Plan 12 (H36): temporary pitch bend delta (e.g. ±0.04 for ±4% outer jog ring).
	void setPitchBendDelta(double deltaRatio) noexcept
	{
		pitchBendDelta.store(juce::jlimit(-0.2, 0.2, deltaRatio), std::memory_order_release);
	}

	/// Plan 13 (H39): toggle key lock (pitch-preserving tempo change).
	void setKeyLockEnabled(bool enabled) noexcept
	{
		keyLockEnabled.store(enabled, std::memory_order_release);
	}
	bool isKeyLockEnabled() const noexcept
	{
		return keyLockEnabled.load(std::memory_order_acquire);
	}
	/// Extra latency in seconds introduced when key lock is currently engaged.
	double getKeyLockLatencySeconds() const noexcept
	{
		return keyLock.getLatencySeconds();
	}

	/// Set playback position in seconds (queued event).
	void setPosition(double posInSecs);

	/// Set relative playback position 0.0 .. 1.0 (queued event).
	void setPositionRelative(double pos);

	/// Set HP/LP filter position (-20000 .. +20000, 0 = bypass).
	void setFilter(double freq);

	/// Set low EQ band knob (0.0 = full kill, 1.0 = 0 dB, 2.0 = +6 dB).
	void setLBFilter(double gain);

	/// Set mid EQ band knob (0.0 = full kill, 1.0 = 0 dB, 2.0 = +6 dB).
	void setMBFilter(double gain);

	/// Set high EQ band knob (0.0 = full kill, 1.0 = 0 dB, 2.0 = +6 dB).
	void setHBFilter(double gain);

	/// Maps an EQ knob value in [0.0, 2.0] to linear gain (0 = kill, 1 = 0 dB, 2 = +6 dB).
	static float eqKnobToGain(double knobVal) noexcept;

	//==============================================================================

	double getDetectedBpm() const;
	double getCurrentBpm() const;
	double getSpeedRatio() const;
	void beatJump(int beats);

	//==============================================================================

	void setLoopIn();
	void setLoopOut();
	void setLoop(double inSecs, double outSecs, bool active);
	void toggleReloop();
	void halveLoop();
	void doubleLoop();
	void moveLoopBeats(double deltaBeats);
	void clearLoop();
	bool isLooping() const;
	double getLoopInRelative() const;
	double getLoopOutRelative() const;

	//==============================================================================
	// Sample-exact quantized actions (Plan 09, H22)

	void scheduleQuantizedAction(TrackSource::QuantizedSlot slot, double targetBeat, double param);
	void cancelQuantizedAction(int slotIdx = -1);
	bool isQuantizedSlotPending(TrackSource::QuantizedSlot slot) const noexcept;

	/// Lock-free read of the current immutable beat-grid snapshot.
	BeatGridSnapshot getGridSnapshot() const noexcept;

	//==============================================================================

	const BeatGrid& getBeatGrid() const;
	void setBeatGrid(const BeatGrid& grid);

	/// Store auto-detected grid metadata separately from manual overrides (H20).
	void setDetectedGrid(double bpm, double offsetSecs, double altBpm = 0.0,
	                     double confidence = 0.0, bool downbeatUncertain = false);
	double getDetectedOffsetSecs() const { return detectedOffsetSecs; }
	double getDetectedAltBpm() const     { return detectedAltBpm; }
	double getDetectedConfidence() const { return detectedConfidence; }
	bool   isDetectedDownbeatUncertain() const { return detectedDownbeatUncertain; }

	//==============================================================================

	/**
	 * Push a discrete AudioCommand onto this player's FIFO.
	 * Returns false if the queue was full and the command was dropped.
	 */
	bool postCommand(const AudioCommand& cmd) noexcept;

	//==============================================================================

	FxChain&       getFxChain()       noexcept { return fxChain; }
	const FxChain& getFxChain() const noexcept { return fxChain; }

	//==============================================================================
	// Headphone cue tap (pre-fader, post-EQ/filter/FX)

	void setMasterMuted(bool mute) noexcept;
	const juce::AudioBuffer<float>& getLastPreFaderBuffer() const noexcept { return preFaderBuffer; }
	int getLastPreFaderNumSamples() const noexcept { return lastPreFaderSamples; }

	//==============================================================================

	void drainCommands() noexcept;
	void applyCommand(const AudioCommand& cmd) noexcept;

	//==============================================================================

	juce::AudioFormatManager& formatManager;

	/// Primary lock-free in-memory transport (Plan 03).
	TrackSource trackSource;
	juce::ResamplingAudioSource resampleSource { &trackSource, false, 2 };

	/// Streaming fallback for tracks longer than TrackBuffer::kMaxInMemorySeconds.
	std::unique_ptr<juce::AudioFormatReaderSource> readerSource;
	juce::AudioTransportSource transportSource;
	juce::ResamplingAudioSource streamResampleSource { &transportSource, false, 2 };
	std::atomic<bool> usingStreaming { false };

	/// Per-deck FX engine (invoked in-place after EQ and HP/LP filter).
	FxChain fxChain { nullptr };

	juce::String loadedFileName;
	double thisSampleRate = 44100.0;

	std::atomic<bool> loaded { false };
	std::atomic<LoadingState> loadingState { LoadingState::Idle };
	std::atomic<bool> cueMuted { false };

	/// Desired play state updated immediately on UI start()/stop(), kept in sync
	/// with TrackSource on the audio thread.
	std::atomic<bool> desiredPlaying { false };

	juce::URL currentAudioURL;

	/// SPSC command FIFO for discrete events only.
	AudioCommandFifo<256> commandFifo;

	std::atomic<float> level { -100.0f };
	std::atomic<bool>  clipping { false };

	double detectedBpm = 0.0;
	double detectedOffsetSecs = 0.0;
	double detectedAltBpm = 0.0;
	double detectedConfidence = 0.0;
	bool   detectedDownbeatUncertain = false;
	std::atomic<double> currentSpeedRatio { 1.0 };
	BeatGrid beatGrid;

	std::atomic<int64_t> worstCaseCallbackMicros { 0 };

	//==============================================================================
	// Continuous control targets (atomics: latest value wins, M4)

	std::atomic<double> playerVolTarget    { 1.0 };
	std::atomic<double> crossFadeVolTarget { 1.0 };
	std::atomic<double> trimDbTarget       { 0.0 };
	std::atomic<double> speedTarget        { 1.0 };
	std::atomic<double> pitchBendDelta     { 0.0 };
	std::atomic<bool>   keyLockEnabled     { false };
	std::atomic<double> eqLowTarget        { 1.0 };
	std::atomic<double> eqMidTarget        { 1.0 };
	std::atomic<double> eqHighTarget       { 1.0 };
	std::atomic<double> filterTarget       { 0.0 };

	//==============================================================================
	// Pre-fader tap buffer (owned by audio thread, read immediately by AudioEngine)

	juce::AudioBuffer<float> preFaderBuffer { 2, 512 };
	int lastPreFaderSamples = 0;

private:
	/// Allocation-free 2nd-order RBJ biquad for the HP/LP DJ filter.
	struct Biquad
	{
		float b0 = 1.0f, b1 = 0.0f, b2 = 0.0f;
		float a1 = 0.0f, a2 = 0.0f;
		float z1 = 0.0f, z2 = 0.0f;

		void reset() noexcept { z1 = z2 = 0.0f; }

		void setLowPass(double sampleRate, double freq) noexcept
		{
			constexpr double kQ = 0.7071067811865476;
			const double safeSr = sampleRate > 0.0 ? sampleRate : 44100.0;
			const double fc     = juce::jlimit(20.0, safeSr * 0.45, freq);
			const double omega  = juce::MathConstants<double>::twoPi * fc / safeSr;
			const double sn     = std::sin(omega);
			const double cs     = std::cos(omega);
			const double alpha  = sn / (2.0 * kQ);
			const double a0     = 1.0 + alpha;
			b0 = (float) (((1.0 - cs) * 0.5) / a0);
			b1 = (float) ((1.0 - cs) / a0);
			b2 = b0;
			a1 = (float) ((-2.0 * cs) / a0);
			a2 = (float) ((1.0 - alpha) / a0);
		}

		void setHighPass(double sampleRate, double freq) noexcept
		{
			constexpr double kQ = 0.7071067811865476;
			const double safeSr = sampleRate > 0.0 ? sampleRate : 44100.0;
			const double fc     = juce::jlimit(20.0, safeSr * 0.45, freq);
			const double omega  = juce::MathConstants<double>::twoPi * fc / safeSr;
			const double sn     = std::sin(omega);
			const double cs     = std::cos(omega);
			const double alpha  = sn / (2.0 * kQ);
			const double a0     = 1.0 + alpha;
			b0 = (float) (((1.0 + cs) * 0.5) / a0);
			b1 = (float) (-(1.0 + cs) / a0);
			b2 = b0;
			a1 = (float) ((-2.0 * cs) / a0);
			a2 = (float) ((1.0 - alpha) / a0);
		}

		float processSample(float x) noexcept
		{
			const float y = b0 * x + z1;
			z1 = b1 * x - a1 * y + z2;
			z2 = b2 * x - a2 * y;
			return y;
		}
	};

	void resetDspForSampleRate(double sampleRate) noexcept;
	void updateFilterCoefficients(float filterPos) noexcept;
	void processTrimEqAndFilter(juce::AudioBuffer<float>& buffer, int startSample, int numSamples) noexcept;
	void resetCommonTrackState(const juce::URL& audioURL);

	// 4th-order Linkwitz-Riley 3-band EQ (250 Hz & 2.5 kHz, all-pass aligned)
	static constexpr float kEqLowCrossHz  = 250.0f;
	static constexpr float kEqHighCrossHz = 2500.0f;
	static constexpr int   kControlBlock  = 32;

	juce::dsp::LinkwitzRileyFilter<float> eqLow1;
	juce::dsp::LinkwitzRileyFilter<float> eqHigh1;
	juce::dsp::LinkwitzRileyFilter<float> eqAllPass2;
	juce::dsp::LinkwitzRileyFilter<float> eqLow2;
	juce::dsp::LinkwitzRileyFilter<float> eqHigh2;

	// Allocation-free HP/LP DJ filter (stereo)
	std::array<Biquad, 2> hpFilter;
	std::array<Biquad, 2> lpFilter;
	int filterMode = 0; // 0 = bypass, 1 = HP, -1 = LP

	// Control smoothers (~20 ms; cue mute ~5 ms)
	juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> playerGainSmoother;
	juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> crossfadeGainSmoother;
	juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> trimGainSmoother;
	juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> eqLowSmoother;
	juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> eqMidSmoother;
	juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> eqHighSmoother;
	juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> filterSmoother;
	juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> cueMuteSmoother;

	// Streaming-mode loop fallback atomics (for tracks > 20 min)
	std::atomic<double> streamLoopInSecs  { -1.0 };
	std::atomic<double> streamLoopOutSecs { -1.0 };
	std::atomic<bool>   streamLoopActive  { false };

	// Immutable beat-grid snapshot ring (UI writes next slot, audio thread reads atomically)
	static constexpr int kGridSnapshotSlots = 8;
	std::array<BeatGridSnapshot, kGridSnapshotSlots> gridSnapshots {};
	int nextGridSnapshotSlot = 0;
	uint64_t nextGridVersion = 1;
	std::atomic<const BeatGridSnapshot*> activeGridSnapshot { nullptr };

	void publishGridSnapshot(double bpm, double firstBeatSecs, int beatsPerBar = 4) noexcept;

	// Last applied speed ratio on audio thread
	double appliedSpeedRatio = 1.0;

	// Key lock granular pitch-shifter (auto-bypasses while scratching or at 0%)
	KeyLockProcessor keyLock;

	JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(DJAudioPlayer)
};
