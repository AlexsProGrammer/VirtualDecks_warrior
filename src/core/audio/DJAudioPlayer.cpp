#include "DJAudioPlayer.h"
#include <chrono>
#include <cmath>

//==============================================================================

DJAudioPlayer::DJAudioPlayer(juce::AudioFormatManager& _formatManager)
	: formatManager(_formatManager)
{
	fxChain.buildSlots();
	trackSource.setGridSnapshotSource(&activeGridSnapshot);
	publishGridSnapshot(0.0, 0.0, 4);
	eqLow1.setType(juce::dsp::LinkwitzRileyFilterType::lowpass);
	eqHigh1.setType(juce::dsp::LinkwitzRileyFilterType::highpass);
	eqAllPass2.setType(juce::dsp::LinkwitzRileyFilterType::allpass);
	eqLow2.setType(juce::dsp::LinkwitzRileyFilterType::lowpass);
	eqHigh2.setType(juce::dsp::LinkwitzRileyFilterType::highpass);
	resetDspForSampleRate(44100.0);
}

DJAudioPlayer::~DJAudioPlayer()
{
	const int64_t worst = worstCaseCallbackMicros.load(std::memory_order_relaxed);
	if (worst > 0)
		DBG("[DJAudioPlayer] worst-case getNextAudioBlock: " << worst << " us");
}

//==============================================================================

void DJAudioPlayer::resetDspForSampleRate(double sampleRate) noexcept
{
	thisSampleRate = sampleRate > 0.0 ? sampleRate : 44100.0;

	juce::dsp::ProcessSpec spec;
	spec.sampleRate       = thisSampleRate;
	spec.maximumBlockSize = 512;
	spec.numChannels      = 2;

	eqLow1.prepare(spec);
	eqHigh1.prepare(spec);
	eqAllPass2.prepare(spec);
	eqLow2.prepare(spec);
	eqHigh2.prepare(spec);

	eqLow1.setCutoffFrequency(kEqLowCrossHz);
	eqHigh1.setCutoffFrequency(kEqLowCrossHz);
	eqAllPass2.setCutoffFrequency(kEqHighCrossHz);
	eqLow2.setCutoffFrequency(kEqHighCrossHz);
	eqHigh2.setCutoffFrequency(kEqHighCrossHz);

	eqLow1.reset();
	eqHigh1.reset();
	eqAllPass2.reset();
	eqLow2.reset();
	eqHigh2.reset();

	for (auto& f : hpFilter) f.reset();
	for (auto& f : lpFilter) f.reset();

	// Configure smoothers (~20 ms for controls, ~5 ms for cue mute).
	playerGainSmoother.reset(thisSampleRate, 0.020);
	crossfadeGainSmoother.reset(thisSampleRate, 0.020);
	trimGainSmoother.reset(thisSampleRate, 0.020);
	eqLowSmoother.reset(thisSampleRate, 0.020);
	eqMidSmoother.reset(thisSampleRate, 0.020);
	eqHighSmoother.reset(thisSampleRate, 0.020);
	filterSmoother.reset(thisSampleRate, 0.020);
	cueMuteSmoother.reset(thisSampleRate, 0.005);

	playerGainSmoother.setCurrentAndTargetValue((float) playerVolTarget.load(std::memory_order_acquire));
	crossfadeGainSmoother.setCurrentAndTargetValue((float) crossFadeVolTarget.load(std::memory_order_acquire));
	trimGainSmoother.setCurrentAndTargetValue(juce::Decibels::decibelsToGain((float) trimDbTarget.load(std::memory_order_acquire)));
	eqLowSmoother.setCurrentAndTargetValue(eqKnobToGain(eqLowTarget.load(std::memory_order_acquire)));
	eqMidSmoother.setCurrentAndTargetValue(eqKnobToGain(eqMidTarget.load(std::memory_order_acquire)));
	eqHighSmoother.setCurrentAndTargetValue(eqKnobToGain(eqHighTarget.load(std::memory_order_acquire)));

	const float currentFilter = (float) filterTarget.load(std::memory_order_acquire);
	filterSmoother.setCurrentAndTargetValue(currentFilter);
	updateFilterCoefficients(currentFilter);

	cueMuteSmoother.setCurrentAndTargetValue(cueMuted.load(std::memory_order_acquire) ? 0.0f : 1.0f);
}

void DJAudioPlayer::updateFilterCoefficients(float filterPos) noexcept
{
	if (filterPos > 1.0f)
	{
		const double hpCutoff = 20.0 * std::pow(1000.0, (double) filterPos / 20000.0);
		if (filterMode != 1)
		{
			for (auto& f : hpFilter) f.reset();
			filterMode = 1;
		}
		for (auto& f : hpFilter) f.setHighPass(thisSampleRate, hpCutoff);
	}
	else if (filterPos < -1.0f)
	{
		const double lpCutoff = 20000.0 / std::pow(1000.0, (double) (-filterPos) / 20000.0);
		if (filterMode != -1)
		{
			for (auto& f : lpFilter) f.reset();
			filterMode = -1;
		}
		for (auto& f : lpFilter) f.setLowPass(thisSampleRate, lpCutoff);
	}
	else
	{
		filterMode = 0;
	}
}

void DJAudioPlayer::prepareToPlay(int samplesPerBlockExpected, double sampleRate)
{
	trackSource.prepareToPlay(samplesPerBlockExpected, sampleRate);
	resampleSource.prepareToPlay(samplesPerBlockExpected, sampleRate);
	transportSource.prepareToPlay(samplesPerBlockExpected, sampleRate);
	streamResampleSource.prepareToPlay(samplesPerBlockExpected, sampleRate);
	keyLock.prepare(sampleRate);
	fxChain.prepareToPlay(samplesPerBlockExpected, sampleRate);
	preFaderBuffer.setSize(2, juce::jmax(512, samplesPerBlockExpected), false, true, true);
	lastPreFaderSamples = 0;
	resetDspForSampleRate(sampleRate);
}

void DJAudioPlayer::processTrimEqAndFilter(juce::AudioBuffer<float>& buffer,
                                           int startSample,
                                           int numSamples) noexcept
{
	const int numCh = juce::jmin(2, buffer.getNumChannels());
	if (numCh <= 0 || numSamples <= 0)
		return;

	int done = 0;
	while (done < numSamples)
	{
		const int blockLen = juce::jmin(kControlBlock, numSamples - done);

		// Advance EQ & filter smoothers once per 32-sample sub-block.
		float filterPos = filterSmoother.getCurrentValue();
		filterSmoother.skip(blockLen);
		updateFilterCoefficients(filterPos);

		const float lowGainStart  = eqLowSmoother.getCurrentValue();
		const float midGainStart  = eqMidSmoother.getCurrentValue();
		const float highGainStart = eqHighSmoother.getCurrentValue();
		const float trimStart     = trimGainSmoother.getCurrentValue();

		const float lowGainEnd  = eqLowSmoother.skip(blockLen);
		const float midGainEnd  = eqMidSmoother.skip(blockLen);
		const float highGainEnd = eqHighSmoother.skip(blockLen);
		const float trimEnd     = trimGainSmoother.skip(blockLen);

		const float invLen = 1.0f / (float) blockLen;
		const float lowStep  = (lowGainEnd  - lowGainStart)  * invLen;
		const float midStep  = (midGainEnd  - midGainStart)  * invLen;
		const float highStep = (highGainEnd - highGainStart) * invLen;
		const float trimStep = (trimEnd     - trimStart)     * invLen;

		for (int i = 0; i < blockLen; ++i)
		{
			const float lowG  = lowGainStart  + lowStep  * (float) i;
			const float midG  = midGainStart  + midStep  * (float) i;
			const float highG = highGainStart + highStep * (float) i;
			const float trimG = trimStart     + trimStep * (float) i;
			const int   idx   = startSample + done + i;

			for (int ch = 0; ch < numCh; ++ch)
			{
				float* data = buffer.getWritePointer(ch);
				float x = data[idx] * trimG;

				// 4th-order Linkwitz-Riley 3-band EQ with all-pass alignment on low band.
				const float lowRaw     = eqLow1.processSample(ch, x);
				const float midHigh    = eqHigh1.processSample(ch, x);
				const float lowAligned = eqAllPass2.processSample(ch, lowRaw);
				const float midBand    = eqLow2.processSample(ch, midHigh);
				const float highBand   = eqHigh2.processSample(ch, midHigh);

				float y = lowG * lowAligned + midG * midBand + highG * highBand;

				// HP/LP filter.
				if (filterMode == 1)
					y = hpFilter[(size_t) ch].processSample(y);
				else if (filterMode == -1)
					y = lpFilter[(size_t) ch].processSample(y);

				data[idx] = y;
			}
		}

		done += blockLen;
	}
}

void DJAudioPlayer::getNextAudioBlock(const juce::AudioSourceChannelInfo& bufferToFill)
{
	const auto t0 = std::chrono::steady_clock::now();

	// 1) Drain discrete UI -> audio commands (Start, Stop, Seek, Loop, FX).
	drainCommands();

	// 2) Update continuous control targets from atomics (latest value wins).
	const double baseSpeed = speedTarget.load(std::memory_order_acquire);
	const double bend      = pitchBendDelta.load(std::memory_order_acquire);
	const double targetSpeed = juce::jlimit(0.0, 100.0, baseSpeed * (1.0 + bend));
	if (std::abs(targetSpeed - appliedSpeedRatio) > 1e-6 && targetSpeed >= 0.0 && targetSpeed <= 100.0)
	{
		resampleSource.setResamplingRatio(targetSpeed);
		streamResampleSource.setResamplingRatio(targetSpeed);
		appliedSpeedRatio = targetSpeed;
		currentSpeedRatio.store(targetSpeed, std::memory_order_release);
	}

	trimGainSmoother.setTargetValue(juce::Decibels::decibelsToGain((float) trimDbTarget.load(std::memory_order_acquire)));
	eqLowSmoother.setTargetValue(eqKnobToGain(eqLowTarget.load(std::memory_order_acquire)));
	eqMidSmoother.setTargetValue(eqKnobToGain(eqMidTarget.load(std::memory_order_acquire)));
	eqHighSmoother.setTargetValue(eqKnobToGain(eqHighTarget.load(std::memory_order_acquire)));
	filterSmoother.setTargetValue((float) filterTarget.load(std::memory_order_acquire));
	playerGainSmoother.setTargetValue((float) playerVolTarget.load(std::memory_order_acquire));
	crossfadeGainSmoother.setTargetValue((float) crossFadeVolTarget.load(std::memory_order_acquire));
	cueMuteSmoother.setTargetValue(cueMuted.load(std::memory_order_acquire) ? 0.0f : 1.0f);

	// 3) Pull audio from TrackSource (in-memory, exact loop) or streaming fallback.
	if (usingStreaming.load(std::memory_order_acquire))
		streamResampleSource.getNextAudioBlock(bufferToFill);
	else
		resampleSource.getNextAudioBlock(bufferToFill);

	// 3b) Key lock (Plan 13, H39): auto-bypasses while scratching or at 0% tempo.
	if (bufferToFill.buffer != nullptr && bufferToFill.numSamples > 0)
	{
		keyLock.process(*bufferToFill.buffer,
		                bufferToFill.startSample,
		                bufferToFill.numSamples,
		                targetSpeed,
		                keyLockEnabled.load(std::memory_order_acquire),
		                trackSource.isScratching());
	}

	// 4) Trim -> 4th-order Linkwitz-Riley EQ -> HP/LP filter.
	if (bufferToFill.buffer != nullptr && bufferToFill.numSamples > 0)
		processTrimEqAndFilter(*bufferToFill.buffer, bufferToFill.startSample, bufferToFill.numSamples);

	// 5) Per-deck FX chain (fader comes AFTER effects so tails fade cleanly).
	if (bufferToFill.buffer != nullptr && bufferToFill.numSamples > 0)
		fxChain.processInPlace(bufferToFill);

	// 6) Per-deck clip detection (pre-fader, catches EQ/trim/FX clipping).
	constexpr float kClipThreshold = 0.96605088f; // -0.3 dBFS
	if (bufferToFill.buffer != nullptr && bufferToFill.numSamples > 0)
	{
		float peak = 0.0f;
		const int numCh = bufferToFill.buffer->getNumChannels();
		for (int ch = 0; ch < numCh; ++ch)
			peak = juce::jmax(peak, bufferToFill.buffer->getMagnitude(ch, bufferToFill.startSample, bufferToFill.numSamples));
		if (peak >= kClipThreshold)
			clipping.store(true, std::memory_order_release);
	}

	// 7) Headphone cue tap (PRE-fader, post-EQ/filter/FX).
	if (bufferToFill.buffer != nullptr && bufferToFill.numSamples > 0)
	{
		const int copyLen = juce::jmin(bufferToFill.numSamples, preFaderBuffer.getNumSamples());
		const int srcChCount = bufferToFill.buffer->getNumChannels();
		for (int ch = 0; ch < 2; ++ch)
		{
			if (srcChCount > 0)
			{
				const int srcCh = juce::jmin(ch, srcChCount - 1);
				juce::FloatVectorOperations::copy(
					preFaderBuffer.getWritePointer(ch),
					bufferToFill.buffer->getReadPointer(srcCh, bufferToFill.startSample),
					copyLen);
			}
			else
			{
				juce::FloatVectorOperations::clear(preFaderBuffer.getWritePointer(ch), copyLen);
			}
		}
		lastPreFaderSamples = copyLen;
	}
	else
	{
		lastPreFaderSamples = 0;
	}

	// 8) RMS meter (pre-mute so deck meter remains visible during CUE monitoring).
	const int numChannels = bufferToFill.buffer != nullptr ? bufferToFill.buffer->getNumChannels() : 0;
	float rmsLevelLeft  = -100.0f;
	float rmsLevelRight = -100.0f;

	if (numChannels > 0 && bufferToFill.numSamples > 0)
	{
		rmsLevelLeft = juce::Decibels::gainToDecibels(
			bufferToFill.buffer->getRMSLevel(0, bufferToFill.startSample, bufferToFill.numSamples));
		if (numChannels > 1)
			rmsLevelRight = juce::Decibels::gainToDecibels(
				bufferToFill.buffer->getRMSLevel(1, bufferToFill.startSample, bufferToFill.numSamples));
		else
			rmsLevelRight = rmsLevelLeft;
	}
	level.store((rmsLevelLeft + rmsLevelRight) / 2.0f, std::memory_order_release);

	// 9) Fader x Crossfader x Cue mute ramp (smoothed per sample, click-free).
	if (bufferToFill.buffer != nullptr && bufferToFill.numSamples > 0)
	{
		const int numSamples = bufferToFill.numSamples;
		const int start      = bufferToFill.startSample;
		for (int i = 0; i < numSamples; ++i)
		{
			const float g = playerGainSmoother.getNextValue()
			              * crossfadeGainSmoother.getNextValue()
			              * cueMuteSmoother.getNextValue();
			for (int ch = 0; ch < numChannels; ++ch)
				bufferToFill.buffer->getWritePointer(ch, start)[i] *= g;
		}
	}

	// 10) Track worst-case callback duration.
	const auto elapsed = std::chrono::duration_cast<std::chrono::microseconds>(
		std::chrono::steady_clock::now() - t0).count();
	int64_t prev = worstCaseCallbackMicros.load(std::memory_order_relaxed);
	while (elapsed > prev &&
	       !worstCaseCallbackMicros.compare_exchange_weak(prev, elapsed,
	                                                      std::memory_order_relaxed))
	{}
}

//==============================================================================

void DJAudioPlayer::drainCommands() noexcept
{
	trackSource.swapPendingBuffer();
	commandFifo.drain([this](const AudioCommand& cmd) noexcept {
		applyCommand(cmd);
	});
}

void DJAudioPlayer::setMasterMuted(bool mute) noexcept
{
	cueMuted.store(mute, std::memory_order_release);
}

void DJAudioPlayer::applyCommand(const AudioCommand& cmd) noexcept
{
	const bool streamMode = usingStreaming.load(std::memory_order_acquire);

	switch (cmd.tag)
	{
		case AudioCommand::Tag::Start:
			if (streamMode) transportSource.start();
			else            trackSource.start();
			break;
		case AudioCommand::Tag::Stop:
			if (streamMode) transportSource.stop();
			else            trackSource.stop();
			break;
		case AudioCommand::Tag::SetSpeed:
			if (cmd.doublePayload >= 0.0 && cmd.doublePayload <= 100.0)
			{
				speedTarget.store(cmd.doublePayload, std::memory_order_release);
				resampleSource.setResamplingRatio(cmd.doublePayload);
				streamResampleSource.setResamplingRatio(cmd.doublePayload);
				appliedSpeedRatio = cmd.doublePayload;
				currentSpeedRatio.store(cmd.doublePayload, std::memory_order_release);
			}
			break;
		case AudioCommand::Tag::SetGainPlayer:
			playerVolTarget.store(juce::jlimit(0.0, 1.0, cmd.doublePayload), std::memory_order_release);
			break;
		case AudioCommand::Tag::SetGainCrossfade:
			crossFadeVolTarget.store(juce::jlimit(0.0, 1.0, cmd.doublePayload), std::memory_order_release);
			break;
		case AudioCommand::Tag::SetPosition:
			if (streamMode) transportSource.setPosition(cmd.doublePayload);
			else            trackSource.setPositionSeconds(cmd.doublePayload);
			break;
		case AudioCommand::Tag::SetPositionRelative:
			if (cmd.doublePayload >= 0.0 && cmd.doublePayload <= 1.0)
			{
				if (streamMode)
					transportSource.setPosition(transportSource.getLengthInSeconds() * cmd.doublePayload);
				else
					trackSource.setPositionRelative(cmd.doublePayload);
			}
			break;
		case AudioCommand::Tag::SetLoopIn:
			if (streamMode)
			{
				const double pos = transportSource.getCurrentPosition();
				streamLoopInSecs.store(pos, std::memory_order_release);
				if (streamLoopOutSecs.load(std::memory_order_acquire) >= 0.0 && pos >= streamLoopOutSecs.load(std::memory_order_acquire))
				{
					streamLoopOutSecs.store(-1.0, std::memory_order_release);
					streamLoopActive.store(false, std::memory_order_release);
				}
			}
			else
			{
				trackSource.setLoopIn();
			}
			break;
		case AudioCommand::Tag::SetLoopOut:
			if (streamMode)
			{
				const double pos = transportSource.getCurrentPosition();
				const double in  = streamLoopInSecs.load(std::memory_order_acquire);
				if (in >= 0.0 && pos > in)
				{
					streamLoopOutSecs.store(pos, std::memory_order_release);
					streamLoopActive.store(true, std::memory_order_release);
				}
			}
			else
			{
				trackSource.setLoopOut();
			}
			break;
		case AudioCommand::Tag::SetLoop:
			if (streamMode)
			{
				if (cmd.doublePayload >= 0.0 && cmd.doublePayload2 > cmd.doublePayload)
				{
					streamLoopInSecs.store(cmd.doublePayload, std::memory_order_release);
					streamLoopOutSecs.store(cmd.doublePayload2, std::memory_order_release);
					streamLoopActive.store(cmd.intPayload != 0, std::memory_order_release);
				}
				else
				{
					streamLoopInSecs.store(-1.0, std::memory_order_release);
					streamLoopOutSecs.store(-1.0, std::memory_order_release);
					streamLoopActive.store(false, std::memory_order_release);
				}
			}
			else
			{
				trackSource.setLoop(cmd.doublePayload, cmd.doublePayload2, cmd.intPayload != 0);
			}
			break;
		case AudioCommand::Tag::ToggleReloop:
			if (streamMode)
			{
				const double in  = streamLoopInSecs.load(std::memory_order_acquire);
				const double out = streamLoopOutSecs.load(std::memory_order_acquire);
				if (in >= 0.0 && out > in)
				{
					const bool next = ! streamLoopActive.load(std::memory_order_acquire);
					streamLoopActive.store(next, std::memory_order_release);
					if (next) transportSource.setPosition(in);
				}
			}
			else
			{
				trackSource.toggleReloop();
			}
			break;
		case AudioCommand::Tag::HalveLoop:
			if (! streamMode) trackSource.halveLoop();
			break;
		case AudioCommand::Tag::DoubleLoop:
			if (! streamMode) trackSource.doubleLoop();
			break;
		case AudioCommand::Tag::MoveLoopBeats:
			if (! streamMode)
			{
				const auto* g = activeGridSnapshot.load(std::memory_order_acquire);
				if (g != nullptr && g->isValid())
					trackSource.moveLoopBySeconds(cmd.doublePayload * BeatMath::secondsPerBeat(g->bpm));
			}
			break;
		case AudioCommand::Tag::ClearLoop:
			if (streamMode)
			{
				streamLoopInSecs.store(-1.0, std::memory_order_release);
				streamLoopOutSecs.store(-1.0, std::memory_order_release);
				streamLoopActive.store(false, std::memory_order_release);
			}
			else
			{
				trackSource.clearLoop();
			}
			break;
		case AudioCommand::Tag::ScheduleAction:
			if (! streamMode)
			{
				trackSource.scheduleQuantizedAction(
					static_cast<TrackSource::QuantizedSlot>(cmd.intPayload),
					cmd.doublePayload,
					cmd.doublePayload2);
			}
			break;
		case AudioCommand::Tag::CancelPendingAction:
			if (! streamMode)
				trackSource.cancelQuantizedAction(cmd.intPayload);
			break;
		case AudioCommand::Tag::SetFilter:
			filterTarget.store(cmd.doublePayload, std::memory_order_release);
			break;
		case AudioCommand::Tag::SetLBFilter:
			eqLowTarget.store(cmd.doublePayload, std::memory_order_release);
			break;
		case AudioCommand::Tag::SetMBFilter:
			eqMidTarget.store(cmd.doublePayload, std::memory_order_release);
			break;
		case AudioCommand::Tag::SetHBFilter:
			eqHighTarget.store(cmd.doublePayload, std::memory_order_release);
			break;
		case AudioCommand::Tag::BeatJump:
			break;
		case AudioCommand::Tag::FxSelect:
		{
			const int packed = cmd.intPayload;
			const int cat    = packed / 1000;
			const int fxId   = packed - cat * 1000;
			if (cat >= 0 && cat < (int) FxCategory::Count)
				fxChain.setActiveById((FxCategory) cat, (FxId) fxId);
			break;
		}
		case AudioCommand::Tag::FxSetEngaged:
		{
			const int packed = cmd.intPayload;
			const int cat    = packed / 1000;
			const int flag   = packed - cat * 1000;
			if (cat >= 0 && cat < (int) FxCategory::Count)
			{
				const FxId activeId = fxChain.getActiveId((FxCategory) cat);
				if (activeId != FxId::None)
					fxChain.setActiveAndEngagedById((FxCategory) cat, activeId, flag != 0);
			}
			break;
		}
		case AudioCommand::Tag::FxSelectAndEngage:
		{
			const int packed = cmd.intPayload;
			const int cat    = packed / 1000;
			const int fxId   = packed - cat * 1000;
			if (cat >= 0 && cat < (int) FxCategory::Count)
				fxChain.setActiveAndEngagedById((FxCategory) cat, (FxId) fxId, cmd.doublePayload != 0.0);
			break;
		}
		case AudioCommand::Tag::FxReset:
		{
			const int packed = cmd.intPayload;
			const int cat    = packed / 1000;
			const int fxId   = packed - cat * 1000;
			if (cat >= 0 && cat < (int) FxCategory::Count)
				fxChain.requestResetById((FxCategory) cat, (FxId) fxId);
			break;
		}
		case AudioCommand::Tag::FxSetBpm:
			fxChain.setBpm(cmd.doublePayload);
			break;
		case AudioCommand::Tag::None:
		default:
			break;
	}
}

void DJAudioPlayer::releaseResources()
{
	trackSource.releaseResources();
	resampleSource.releaseResources();
	transportSource.releaseResources();
	streamResampleSource.releaseResources();
	fxChain.releaseResources();
}

//==============================================================================

bool DJAudioPlayer::postCommand(const AudioCommand& cmd) noexcept
{
	const bool ok = commandFifo.push(cmd);
	if (! ok)
		DBG("[DJAudioPlayer] command queue full; dropped command tag " << (int) cmd.tag);
	return ok;
}

void DJAudioPlayer::start()
{
	desiredPlaying.store(true, std::memory_order_release);
	AudioCommand cmd; cmd.tag = AudioCommand::Tag::Start;
	postCommand(cmd);
}

void DJAudioPlayer::stop()
{
	desiredPlaying.store(false, std::memory_order_release);
	AudioCommand cmd; cmd.tag = AudioCommand::Tag::Stop;
	postCommand(cmd);
}

bool DJAudioPlayer::isPlaying()
{
	if (! desiredPlaying.load(std::memory_order_acquire))
		return false;
	return usingStreaming.load(std::memory_order_acquire)
		? transportSource.isPlaying()
		: trackSource.isPlaying();
}

bool DJAudioPlayer::isLoaded()
{
	return loaded.load(std::memory_order_acquire);
}

juce::URL DJAudioPlayer::returnURL()
{
	return currentAudioURL;
}

void DJAudioPlayer::resetCommonTrackState(const juce::URL& audioURL)
{
	loadedFileName  = audioURL.getFileName();
	currentAudioURL = audioURL;
	detectedBpm               = 0.0;
	detectedOffsetSecs        = 0.0;
	detectedAltBpm            = 0.0;
	detectedConfidence        = 0.0;
	detectedDownbeatUncertain = false;
	beatGrid                  = BeatGrid();
	publishGridSnapshot(0.0, 0.0, 4);
	desiredPlaying.store(false, std::memory_order_release);
	streamLoopInSecs.store(-1.0, std::memory_order_release);
	streamLoopOutSecs.store(-1.0, std::memory_order_release);
	streamLoopActive.store(false, std::memory_order_release);
	clipping.store(false, std::memory_order_release);
	loaded.store(true, std::memory_order_release);
	loadingState.store(LoadingState::Loaded, std::memory_order_release);
}

void DJAudioPlayer::installTrackBuffer(TrackBufferPtr buffer, juce::URL audioURL)
{
	// Stop any previous streaming fallback source.
	if (usingStreaming.load(std::memory_order_acquire))
	{
		transportSource.stop();
		transportSource.setSource(nullptr);
		readerSource.reset();
	}

	usingStreaming.store(false, std::memory_order_release);
	trackSource.queueBuffer(std::move(buffer));
	resetCommonTrackState(audioURL);
}

TrackBufferPtr DJAudioPlayer::getTrackBuffer() const
{
	return trackSource.getCurrentBuffer();
}

void DJAudioPlayer::reclaimRetiredBuffers()
{
	trackSource.reclaimRetiredBuffers();
}

void DJAudioPlayer::loadURL(juce::URL audioURL)
{
	loadingState.store(LoadingState::Loading, std::memory_order_release);
	auto* reader = formatManager.createReaderFor(audioURL.createInputStream(false));
	if (reader != nullptr)
	{
		auto newSource = std::make_unique<juce::AudioFormatReaderSource>(reader, true);
		installLoadedSource(std::move(newSource), reader->sampleRate, audioURL);
	}
	else
	{
		DBG("Something went wrong loading the file ");
		loaded.store(false, std::memory_order_release);
		loadingState.store(LoadingState::Failed, std::memory_order_release);
	}
}

void DJAudioPlayer::installLoadedSource(std::unique_ptr<juce::AudioFormatReaderSource> newSource,
                                        double sampleRate,
                                        juce::URL audioURL)
{
	if (newSource == nullptr)
		return;

	auto* reader = newSource->getAudioFormatReader();
	const double durationSecs = (reader != nullptr && sampleRate > 0.0)
		? (double) reader->lengthInSamples / sampleRate
		: 0.0;

	// For tracks up to 20 minutes, decode into an immutable TrackBuffer so
	// playback, seeks, and loops run purely from memory via TrackSource.
	if (reader != nullptr && durationSecs > 0.0 && durationSecs <= TrackBuffer::kMaxInMemorySeconds)
	{
		auto buf = std::make_shared<TrackBuffer>();
		buf->sampleRate      = sampleRate;
		buf->lengthInSamples = reader->lengthInSamples;
		buf->url             = audioURL;
		const int numCh = juce::jmax(1, juce::jmin(2, (int) reader->numChannels));
		buf->samples.setSize(numCh, (int) reader->lengthInSamples, false, false, false);
		reader->read(&buf->samples, 0, (int) reader->lengthInSamples, 0, true, numCh > 1);
		installTrackBuffer(std::move(buf), audioURL);
		return;
	}

	// Streaming fallback for very long files (> 20 minutes).
	trackSource.queueBuffer(nullptr);
	transportSource.setSource(newSource.get(), 0, nullptr, sampleRate);
	readerSource = std::move(newSource);
	usingStreaming.store(true, std::memory_order_release);
	resetCommonTrackState(audioURL);
}

//==============================================================================

float DJAudioPlayer::getRMSLevel()
{
	return level.load(std::memory_order_acquire);
}

double DJAudioPlayer::getPositionRelative()
{
	if (usingStreaming.load(std::memory_order_acquire))
	{
		const double len = transportSource.getLengthInSeconds();
		return len <= 0.0 ? 0.0 : transportSource.getCurrentPosition() / len;
	}
	return trackSource.getPositionRelative();
}

double DJAudioPlayer::getCurrentPositionSeconds() const noexcept
{
	if (usingStreaming.load(std::memory_order_acquire))
		return const_cast<juce::AudioTransportSource&>(transportSource).getCurrentPosition();
	return trackSource.getCurrentPositionSeconds();
}

double DJAudioPlayer::getLengthInSeconds()
{
	if (usingStreaming.load(std::memory_order_acquire))
		return transportSource.getLengthInSeconds();
	return trackSource.getLengthInSeconds();
}

//==============================================================================
// Continuous controls (latest value wins atomics, M4)

void DJAudioPlayer::setGain(double gain, bool isVol)
{
	if (gain < 0.0 || gain > 1.0)
	{
		DBG("DJAudioPlayer::setGain Gain should be between 0 and 1");
		return;
	}
	if (isVol) playerVolTarget.store(gain, std::memory_order_release);
	else       crossFadeVolTarget.store(gain, std::memory_order_release);
}

void DJAudioPlayer::setTrimDb(double db)
{
	trimDbTarget.store(juce::jlimit(-12.0, 12.0, db), std::memory_order_release);
}

void DJAudioPlayer::setSpeed(double ratio)
{
	if (ratio < 0.0 || ratio > 100.0)
	{
		DBG("DJAudioPlayer::setSpeed Ratio should be between 0 and 100");
		return;
	}
	speedTarget.store(ratio, std::memory_order_release);
	currentSpeedRatio.store(ratio, std::memory_order_release);
}

void DJAudioPlayer::setPosition(double posInSecs)
{
	AudioCommand cmd; cmd.tag = AudioCommand::Tag::SetPosition; cmd.doublePayload = posInSecs;
	postCommand(cmd);
}

void DJAudioPlayer::setPositionRelative(double pos)
{
	if (pos < 0.0 || pos > 1.0)
	{
		DBG("DJAudioPlayer::setPositionRelative pos should be between 0 and 1");
		return;
	}
	AudioCommand cmd; cmd.tag = AudioCommand::Tag::SetPositionRelative; cmd.doublePayload = pos;
	postCommand(cmd);
}

void DJAudioPlayer::setFilter(double freq)
{
	filterTarget.store(juce::jlimit(-20000.0, 20000.0, freq), std::memory_order_release);
}

void DJAudioPlayer::setLBFilter(double gain)
{
	eqLowTarget.store(juce::jlimit(0.0, 2.0, gain), std::memory_order_release);
}

void DJAudioPlayer::setMBFilter(double gain)
{
	eqMidTarget.store(juce::jlimit(0.0, 2.0, gain), std::memory_order_release);
}

void DJAudioPlayer::setHBFilter(double gain)
{
	eqHighTarget.store(juce::jlimit(0.0, 2.0, gain), std::memory_order_release);
}

float DJAudioPlayer::eqKnobToGain(double knobVal) noexcept
{
	const double clamped = juce::jlimit(0.0, 2.0, knobVal);
	if (clamped <= 0.0)
		return 0.0f;
	if (clamped <= 1.0)
		return (float) clamped;
	return juce::Decibels::decibelsToGain(6.0f * (float) (clamped - 1.0));
}

//==============================================================================

double DJAudioPlayer::getDetectedBpm() const
{
	return detectedBpm;
}

double DJAudioPlayer::getCurrentBpm() const
{
	return beatGrid.bpm * currentSpeedRatio.load(std::memory_order_acquire);
}

double DJAudioPlayer::getSpeedRatio() const
{
	return currentSpeedRatio.load(std::memory_order_acquire);
}

const BeatGrid& DJAudioPlayer::getBeatGrid() const
{
	return beatGrid;
}

void DJAudioPlayer::beatJump(int beats)
{
	if (! loaded.load(std::memory_order_acquire) || beatGrid.bpm <= 0.0)
		return;

	const double secondsPerBeat = 60.0 / beatGrid.bpm;
	const double jumpSecs       = beats * secondsPerBeat;
	const double currentPos     = usingStreaming.load(std::memory_order_acquire)
		? transportSource.getCurrentPosition()
		: trackSource.getCurrentPositionSeconds();
	const double len = getLengthInSeconds();
	const double newPos = juce::jlimit(0.0, len, currentPos + jumpSecs);

	AudioCommand cmd; cmd.tag = AudioCommand::Tag::SetPosition; cmd.doublePayload = newPos;
	postCommand(cmd);
}

//==============================================================================

void DJAudioPlayer::setLoopIn()
{
	if (! loaded.load(std::memory_order_acquire)) return;
	AudioCommand cmd; cmd.tag = AudioCommand::Tag::SetLoopIn;
	postCommand(cmd);
}

void DJAudioPlayer::setLoopOut()
{
	if (! loaded.load(std::memory_order_acquire)) return;
	AudioCommand cmd; cmd.tag = AudioCommand::Tag::SetLoopOut;
	postCommand(cmd);
}

void DJAudioPlayer::setLoop(double inSecs, double outSecs, bool active)
{
	if (! loaded.load(std::memory_order_acquire)) return;
	AudioCommand cmd;
	cmd.tag            = AudioCommand::Tag::SetLoop;
	cmd.doublePayload  = inSecs;
	cmd.doublePayload2 = outSecs;
	cmd.intPayload     = active ? 1 : 0;
	postCommand(cmd);
}

void DJAudioPlayer::toggleReloop()
{
	AudioCommand cmd; cmd.tag = AudioCommand::Tag::ToggleReloop;
	postCommand(cmd);
}

void DJAudioPlayer::halveLoop()
{
	AudioCommand cmd; cmd.tag = AudioCommand::Tag::HalveLoop;
	postCommand(cmd);
}

void DJAudioPlayer::doubleLoop()
{
	AudioCommand cmd; cmd.tag = AudioCommand::Tag::DoubleLoop;
	postCommand(cmd);
}

void DJAudioPlayer::moveLoopBeats(double deltaBeats)
{
	if (! loaded.load(std::memory_order_acquire)) return;
	AudioCommand cmd;
	cmd.tag           = AudioCommand::Tag::MoveLoopBeats;
	cmd.doublePayload = deltaBeats;
	postCommand(cmd);
}

void DJAudioPlayer::clearLoop()
{
	AudioCommand cmd; cmd.tag = AudioCommand::Tag::ClearLoop;
	postCommand(cmd);
}

void DJAudioPlayer::scheduleQuantizedAction(TrackSource::QuantizedSlot slot, double targetBeat, double param)
{
	if (! loaded.load(std::memory_order_acquire)) return;
	AudioCommand cmd;
	cmd.tag            = AudioCommand::Tag::ScheduleAction;
	cmd.intPayload     = static_cast<int>(slot);
	cmd.doublePayload  = targetBeat;
	cmd.doublePayload2 = param;
	postCommand(cmd);
}

void DJAudioPlayer::cancelQuantizedAction(int slotIdx)
{
	AudioCommand cmd;
	cmd.tag        = AudioCommand::Tag::CancelPendingAction;
	cmd.intPayload = slotIdx;
	postCommand(cmd);
}

bool DJAudioPlayer::isQuantizedSlotPending(TrackSource::QuantizedSlot slot) const noexcept
{
	if (usingStreaming.load(std::memory_order_acquire))
		return false;
	return trackSource.isPendingSlotActive(slot);
}

BeatGridSnapshot DJAudioPlayer::getGridSnapshot() const noexcept
{
	const auto* snap = activeGridSnapshot.load(std::memory_order_acquire);
	return snap != nullptr ? *snap : BeatGridSnapshot{};
}

void DJAudioPlayer::publishGridSnapshot(double bpm, double firstBeatSecs, int beatsPerBar) noexcept
{
	auto& slot = gridSnapshots[(size_t) nextGridSnapshotSlot];
	slot.bpm           = isPlausibleBpm(bpm) ? bpm : 0.0;
	slot.firstBeatSecs = std::isfinite(firstBeatSecs) ? firstBeatSecs : 0.0;
	slot.beatsPerBar   = beatsPerBar > 0 ? beatsPerBar : 4;
	slot.version       = nextGridVersion++;
	nextGridSnapshotSlot = (nextGridSnapshotSlot + 1) % kGridSnapshotSlots;
	activeGridSnapshot.store(&slot, std::memory_order_release);
}

bool DJAudioPlayer::isLooping() const
{
	return usingStreaming.load(std::memory_order_acquire)
		? streamLoopActive.load(std::memory_order_acquire)
		: trackSource.isLooping();
}

double DJAudioPlayer::getLoopInRelative() const
{
	if (usingStreaming.load(std::memory_order_acquire))
	{
		const double in  = streamLoopInSecs.load(std::memory_order_acquire);
		const double len = transportSource.getLengthInSeconds();
		return (in >= 0.0 && len > 0.0) ? in / len : -1.0;
	}
	return trackSource.getLoopInRelative();
}

double DJAudioPlayer::getLoopOutRelative() const
{
	if (usingStreaming.load(std::memory_order_acquire))
	{
		const double out = streamLoopOutSecs.load(std::memory_order_acquire);
		const double len = transportSource.getLengthInSeconds();
		return (out >= 0.0 && len > 0.0) ? out / len : -1.0;
	}
	return trackSource.getLoopOutRelative();
}

//==============================================================================

void DJAudioPlayer::setBeatGrid(const BeatGrid& grid)
{
	beatGrid = grid;
	if (! isPlausibleBpm(beatGrid.bpm))
		beatGrid.bpm = 0.0;
	beatGrid.syncSingleSection();
	publishGridSnapshot(beatGrid.bpm, beatGrid.gridOffsetSecs, 4);
	// Plan 08 (H20): do NOT overwrite detectedBpm when applying a beat grid.
}

void DJAudioPlayer::setDetectedGrid(double bpm, double offsetSecs, double altBpm,
                                    double confidence, bool downbeatUncertain)
{
	detectedBpm               = isPlausibleBpm(bpm) ? bpm : 0.0;
	detectedOffsetSecs        = std::isfinite(offsetSecs) ? offsetSecs : 0.0;
	detectedAltBpm            = isPlausibleBpm(altBpm) ? altBpm : 0.0;
	detectedConfidence        = std::isfinite(confidence) ? juce::jlimit(0.0, 1.0, confidence) : 0.0;
	detectedDownbeatUncertain = downbeatUncertain;
}
