#include "AudioEngine.h"

//==============================================================================
// LoadJob - decodes the whole track into an immutable TrackBuffer in chunks
// on the background pool, checking shouldExit() and generation between chunks.
// For files above TrackBuffer::kMaxInMemorySeconds (20 min), falls back to
// streaming via AudioFormatReaderSource.
//==============================================================================
class AudioEngine::LoadJob : public juce::ThreadPoolJob
{
public:
	static constexpr int kDecodeChunkSamples = 65536;

	LoadJob(AudioEngine& engineToUse,
	        int deckIndex,
	        juce::URL urlToLoad,
	        int requestGeneration,
	        std::function<void(bool)> completionCallback)
		: juce::ThreadPoolJob("AudioEngine::LoadJob")
		, engine(engineToUse)
		, deck(deckIndex)
		, url(std::move(urlToLoad))
		, generation(requestGeneration)
		, onComplete(std::move(completionCallback))
	{
	}

	JobStatus runJob() override
	{
		if (isStaleOrExiting())
			return JobStatus::jobHasFinished;

		std::unique_ptr<juce::InputStream> stream(url.createInputStream(false));
		std::unique_ptr<juce::AudioFormatReader> reader(
			stream != nullptr ? engine.loadFormatManager.createReaderFor(std::move(stream)) : nullptr);

		if (isStaleOrExiting())
			return JobStatus::jobHasFinished;

		if (reader == nullptr || reader->sampleRate <= 0.0 || reader->lengthInSamples <= 0)
		{
			postFailure();
			return JobStatus::jobHasFinished;
		}

		const double sampleRate   = reader->sampleRate;
		const auto   totalSamples = reader->lengthInSamples;
		const double durationSecs = (double) totalSamples / sampleRate;

		// Files <= 20 minutes: decode fully into memory (H6).
		if (durationSecs <= TrackBuffer::kMaxInMemorySeconds)
		{
			const int numCh = juce::jmax(1, juce::jmin(2, (int) reader->numChannels));
			auto decoded = std::make_shared<TrackBuffer>();
			decoded->sampleRate      = sampleRate;
			decoded->lengthInSamples = totalSamples;
			decoded->url             = url;
			decoded->samples.setSize(numCh, (int) totalSamples, false, false, false);

			int64_t pos = 0;
			while (pos < totalSamples)
			{
				if (isStaleOrExiting())
					return JobStatus::jobHasFinished;

				const int toRead = (int) juce::jmin<int64_t>(kDecodeChunkSamples, totalSamples - pos);
				if (! reader->read(&decoded->samples, (int) pos, toRead, pos, true, numCh > 1))
				{
					postFailure();
					return JobStatus::jobHasFinished;
				}
				pos += toRead;
				engine.loadProgress[deck].store((float) pos / (float) totalSamples, std::memory_order_release);
			}

			if (isStaleOrExiting())
				return JobStatus::jobHasFinished;

			AudioEngine& eng = engine;
			const int d      = deck;
			const int gen    = generation;
			juce::URL u      = url;
			auto cb          = std::move(onComplete);
			TrackBufferPtr ptr = std::move(decoded);

			juce::MessageManager::callAsync([&eng, d, gen, ptr, u, cb]() mutable
			{
				if (gen != eng.loadGeneration[d].load(std::memory_order_acquire))
				{
					if (cb) cb(false);
					return;
				}
				eng.completeLoadBuffer(d, gen, std::move(ptr), u, std::move(cb));
			});

			return JobStatus::jobHasFinished;
		}

		// Files > 20 minutes: fall back to streaming AudioFormatReaderSource.
		engine.loadProgress[deck].store(1.0f, std::memory_order_release);
		auto source = std::make_unique<juce::AudioFormatReaderSource>(reader.release(), true);
		auto sourceHolder = std::make_shared<std::unique_ptr<juce::AudioFormatReaderSource>>(std::move(source));

		AudioEngine& eng = engine;
		const int d      = deck;
		const int gen    = generation;
		juce::URL u      = url;
		auto cb          = std::move(onComplete);

		juce::MessageManager::callAsync([&eng, d, gen, sourceHolder, sampleRate, u, cb]() mutable
		{
			if (gen != eng.loadGeneration[d].load(std::memory_order_acquire))
			{
				if (cb) cb(false);
				return;
			}
			eng.completeLoad(d, std::move(*sourceHolder), sampleRate, u, std::move(cb));
		});

		return JobStatus::jobHasFinished;
	}

private:
	bool isStaleOrExiting() const noexcept
	{
		return shouldExit()
		    || generation != engine.loadGeneration[deck].load(std::memory_order_acquire);
	}

	void postFailure()
	{
		AudioEngine& eng = engine;
		const int d      = deck;
		const int gen    = generation;
		juce::URL u      = url;
		auto cb          = std::move(onComplete);

		juce::MessageManager::callAsync([&eng, d, gen, u, cb]() mutable
		{
			eng.completeLoadFailed(d, gen, u, std::move(cb));
		});
	}

	AudioEngine&              engine;
	int                       deck;
	juce::URL                 url;
	int                       generation;
	std::function<void(bool)> onComplete;
};

//==============================================================================
// AudioEngine
//==============================================================================

AudioEngine::AudioEngine(juce::AudioFormatManager& shared)
	: sharedFormatManager(shared)
	, player1(shared)
	, player2(shared)
{
	loadFormatManager.registerBasicFormats();
	// Keep players registered across device restarts (C4).
	mixerSource.addInputSource(&player1, false);
	mixerSource.addInputSource(&player2, false);

	masterLimiter.setThreshold(kMasterCeilingDb);
	masterLimiter.setRelease(50.0f);
}

AudioEngine::~AudioEngine()
{
	loadPool.removeAllJobs(true, 5000);
}

//==============================================================================

void AudioEngine::prepareToPlay(int samplesPerBlockExpected, double sampleRate)
{
	const double safeSr = sampleRate > 0.0 ? sampleRate : 44100.0;
	const int blockSize = juce::jmax(512, samplesPerBlockExpected);

	masterSampleRate.store(safeSr, std::memory_order_release);
	player1.prepareToPlay(blockSize, safeSr);
	player2.prepareToPlay(blockSize, safeSr);
	mixerSource.prepareToPlay(blockSize, safeSr);

	deckBuffer[0].setSize(2, blockSize, false, true, true);
	deckBuffer[1].setSize(2, blockSize, false, true, true);
	headphoneMixBuffer.setSize(2, blockSize, false, true, true);
	lastHeadphoneMixSamples = 0;

	masterGainSmoother.reset(safeSr, 0.020);
	masterGainSmoother.setCurrentAndTargetValue(masterOutputGain.load(std::memory_order_acquire));

	cueMixSmoother.reset(safeSr, 0.020);
	cueMixSmoother.setCurrentAndTargetValue(cueMasterMix.load(std::memory_order_acquire));

	juce::dsp::ProcessSpec spec;
	spec.sampleRate       = safeSr;
	spec.maximumBlockSize = (juce::uint32) juce::jmax(1, samplesPerBlockExpected);
	spec.numChannels      = 2;
	masterLimiter.prepare(spec);
	masterLimiter.setThreshold(kMasterCeilingDb);
	masterLimiter.setRelease(50.0f);
	masterLimiter.reset();

	// Ask the headphone reader thread to flush stale audio after a sample-rate/device change.
	requestHeadphoneFifoReset();
}

void AudioEngine::getNextAudioBlock(const juce::AudioSourceChannelInfo& bufferToFill)
{
	if (bufferToFill.buffer == nullptr || bufferToFill.numSamples <= 0)
	{
		lastHeadphoneMixSamples = 0;
		return;
	}

	const int numCh      = bufferToFill.buffer->getNumChannels();
	const int numSamples = bufferToFill.numSamples;
	const int start      = bufferToFill.startSample;

	// If a host passes a larger block than prepareToPlay, clamp scratch size safely.
	const int scratchSize = juce::jmin(numSamples, deckBuffer[0].getNumSamples());
	if (scratchSize <= 0)
	{
		bufferToFill.clearActiveBufferRegion();
		lastHeadphoneMixSamples = 0;
		return;
	}

	// 1) Render each deck independently so we have pre-fader taps and master stems.
	for (int d = 0; d < 2; ++d)
	{
		deckBuffer[d].clear(0, scratchSize);
		juce::AudioSourceChannelInfo info(&deckBuffer[d], 0, scratchSize);
		getPlayer(d).getNextAudioBlock(info);
	}

	// 2) Sum post-fader deck outputs into master buffer.
	bufferToFill.clearActiveBufferRegion();
	for (int ch = 0; ch < numCh; ++ch)
	{
		const int srcCh = juce::jmin(ch, 1);
		float* dst = bufferToFill.buffer->getWritePointer(ch, start);
		juce::FloatVectorOperations::add(dst, deckBuffer[0].getReadPointer(srcCh), scratchSize);
		juce::FloatVectorOperations::add(dst, deckBuffer[1].getReadPointer(srcCh), scratchSize);
	}

	// 3) Apply smoothed master output gain (M3).
	masterGainSmoother.setTargetValue(masterOutputGain.load(std::memory_order_acquire));
	if (masterGainSmoother.isSmoothing())
	{
		for (int i = 0; i < scratchSize; ++i)
		{
			const float g = masterGainSmoother.getNextValue();
			for (int ch = 0; ch < numCh; ++ch)
				bufferToFill.buffer->getWritePointer(ch, start)[i] *= g;
		}
	}
	else
	{
		const float g = masterGainSmoother.getCurrentValue();
		if (std::abs(g - 1.0f) > 0.0001f)
		{
			for (int ch = 0; ch < numCh; ++ch)
				juce::FloatVectorOperations::multiply(
					bufferToFill.buffer->getWritePointer(ch, start), g, scratchSize);
		}
	}

	// 4) Check if input to limiter exceeds ceiling (-0.3 dBFS).
	float prePeak = 0.0f;
	for (int ch = 0; ch < numCh; ++ch)
		prePeak = juce::jmax(prePeak, bufferToFill.buffer->getMagnitude(ch, start, scratchSize));
	if (prePeak > kMasterCeilingLinear)
		masterLimiting.store(true, std::memory_order_release);

	// 5) Master limiter with ceiling -0.3 dBFS (H11).
	if (numCh > 0)
	{
		juce::dsp::AudioBlock<float> block(bufferToFill.buffer->getArrayOfWritePointers(),
		                                   (size_t) juce::jmin(2, numCh),
		                                   (size_t) start,
		                                   (size_t) scratchSize);
		juce::dsp::ProcessContextReplacing<float> context(block);
		masterLimiter.process(context);

		// Safety ceiling clamp to guarantee zero overshoot on extreme transients.
		for (int ch = 0; ch < numCh; ++ch)
		{
			float* data = bufferToFill.buffer->getWritePointer(ch, start);
			for (int i = 0; i < scratchSize; ++i)
				data[i] = juce::jlimit(-kMasterCeilingLinear, kMasterCeilingLinear, data[i]);
		}
	}

	// 6) Build the single finished headphone mix: cue bus (pre-fader) blended with master.
	const bool cue0 = isDeckInHeadphones(0);
	const bool cue1 = isDeckInHeadphones(1);

	headphoneMixBuffer.clear(0, scratchSize);
	if (cue0)
	{
		const auto& pre = player1.getLastPreFaderBuffer();
		const int len = juce::jmin(scratchSize, player1.getLastPreFaderNumSamples());
		for (int ch = 0; ch < 2; ++ch)
			juce::FloatVectorOperations::add(headphoneMixBuffer.getWritePointer(ch),
			                                 pre.getReadPointer(ch), len);
	}
	if (cue1)
	{
		const auto& pre = player2.getLastPreFaderBuffer();
		const int len = juce::jmin(scratchSize, player2.getLastPreFaderNumSamples());
		for (int ch = 0; ch < 2; ++ch)
			juce::FloatVectorOperations::add(headphoneMixBuffer.getWritePointer(ch),
			                                 pre.getReadPointer(ch), len);
	}

	// Blend cue bus and master bus using smoothed cueMasterMix (0 = cue only, 1 = master only).
	cueMixSmoother.setTargetValue(cueMasterMix.load(std::memory_order_acquire));
	for (int i = 0; i < scratchSize; ++i)
	{
		const float mix = cueMixSmoother.getNextValue();
		const float cueW = 1.0f - mix;
		for (int ch = 0; ch < 2; ++ch)
		{
			const int masterCh = juce::jmin(ch, juce::jmax(0, numCh - 1));
			const float masterSample = (numCh > 0)
				? bufferToFill.buffer->getReadPointer(masterCh, start)[i]
				: 0.0f;
			float* hp = headphoneMixBuffer.getWritePointer(ch);
			hp[i] = hp[i] * cueW + masterSample * mix;
		}
	}
	lastHeadphoneMixSamples = scratchSize;

	// 7) Push the finished headphone mix into the single lock-free FIFO (for separate device mode).
	if (! useOutputs34ForHeadphones.load(std::memory_order_acquire))
	{
		int start1, size1, start2, size2;
		headphoneFifo.prepareToWrite(scratchSize, start1, size1, start2, size2);
		const int toWrite = size1 + size2;
		for (int ch = 0; ch < 2; ++ch)
		{
			const float* src = headphoneMixBuffer.getReadPointer(ch);
			if (size1 > 0)
				juce::FloatVectorOperations::copy(headphoneFifoBuffer.getWritePointer(ch, start1), src, size1);
			if (size2 > 0)
				juce::FloatVectorOperations::copy(headphoneFifoBuffer.getWritePointer(ch, start2), src + size1, size2);
		}
		headphoneFifo.finishedWrite(toWrite);
	}
}

void AudioEngine::releaseResources()
{
	mixerSource.releaseResources();
	player1.releaseResources();
	player2.releaseResources();
}

//==============================================================================

DJAudioPlayer& AudioEngine::getPlayer(int deckIndex) noexcept
{
	return deckIndex == 0 ? player1 : player2;
}

const DJAudioPlayer& AudioEngine::getPlayer(int deckIndex) const noexcept
{
	return deckIndex == 0 ? player1 : player2;
}

//==============================================================================
// Headphone cue routing (Plan 04: independent per deck)

void AudioEngine::updateDeckMasterMute(int deckIndex) noexcept
{
	if (deckIndex != 0 && deckIndex != 1)
		return;
	const bool shouldMute = previewing[deckIndex].load(std::memory_order_acquire)
	                     && muteMasterOnCuePreview.load(std::memory_order_acquire);
	getPlayer(deckIndex).setMasterMuted(shouldMute);
}

void AudioEngine::setHeadphoneCue(int deckIndex, bool on) noexcept
{
	if (deckIndex != 0 && deckIndex != 1)
		return;
	headphoneOn[deckIndex].store(on, std::memory_order_release);
}

bool AudioEngine::isHeadphoneCueOn(int deckIndex) const noexcept
{
	if (deckIndex != 0 && deckIndex != 1)
		return false;
	return headphoneOn[deckIndex].load(std::memory_order_acquire);
}

bool AudioEngine::toggleHeadphoneCue(int deckIndex) noexcept
{
	if (deckIndex != 0 && deckIndex != 1)
		return false;
	const bool next = ! headphoneOn[deckIndex].load(std::memory_order_acquire);
	headphoneOn[deckIndex].store(next, std::memory_order_release);
	return next;
}

void AudioEngine::setCuePreview(int deckIndex, bool active) noexcept
{
	if (deckIndex != 0 && deckIndex != 1)
		return;
	previewing[deckIndex].store(active, std::memory_order_release);
	updateDeckMasterMute(deckIndex);
}

bool AudioEngine::isCuePreviewActive(int deckIndex) const noexcept
{
	if (deckIndex != 0 && deckIndex != 1)
		return false;
	return previewing[deckIndex].load(std::memory_order_acquire);
}

bool AudioEngine::isDeckInHeadphones(int deckIndex) const noexcept
{
	if (deckIndex != 0 && deckIndex != 1)
		return false;
	return headphoneOn[deckIndex].load(std::memory_order_acquire)
	    || previewing[deckIndex].load(std::memory_order_acquire);
}

void AudioEngine::setMuteMasterOnCuePreview(bool mute) noexcept
{
	muteMasterOnCuePreview.store(mute, std::memory_order_release);
	updateDeckMasterMute(0);
	updateDeckMasterMute(1);
}

bool AudioEngine::getMuteMasterOnCuePreview() const noexcept
{
	return muteMasterOnCuePreview.load(std::memory_order_acquire);
}

int AudioEngine::readHeadphoneMix(float* destL, float* destR, int numSamples) noexcept
{
	int start1, size1, start2, size2;
	headphoneFifo.prepareToRead(numSamples, start1, size1, start2, size2);
	const int totalRead = size1 + size2;

	if (destL != nullptr)
	{
		if (size1 > 0)
			juce::FloatVectorOperations::copy(destL, headphoneFifoBuffer.getReadPointer(0, start1), size1);
		if (size2 > 0)
			juce::FloatVectorOperations::copy(destL + size1, headphoneFifoBuffer.getReadPointer(0, start2), size2);
	}
	if (destR != nullptr)
	{
		if (size1 > 0)
			juce::FloatVectorOperations::copy(destR, headphoneFifoBuffer.getReadPointer(1, start1), size1);
		if (size2 > 0)
			juce::FloatVectorOperations::copy(destR + size1, headphoneFifoBuffer.getReadPointer(1, start2), size2);
	}
	headphoneFifo.finishedRead(totalRead);
	return totalRead;
}

void AudioEngine::setCueDeck(int deckIndex) noexcept
{
	setHeadphoneCue(0, deckIndex == 0);
	setHeadphoneCue(1, deckIndex == 1);
}

int AudioEngine::getCuedDeckIndex() const noexcept
{
	if (isDeckInHeadphones(0)) return 0;
	if (isDeckInHeadphones(1)) return 1;
	return -1;
}

DJAudioPlayer* AudioEngine::getCuedPlayer() noexcept
{
	const int idx = getCuedDeckIndex();
	if (idx == 0 || idx == 1)
		return &getPlayer(idx);
	return nullptr;
}

//==============================================================================

void AudioEngine::requestLoad(int deckIndex,
                              juce::URL audioURL,
                              std::function<void(bool)> onComplete)
{
	jassert(deckIndex == 0 || deckIndex == 1);
	jassert(juce::MessageManager::existsAndIsCurrentThread());

	const int gen = loadGeneration[deckIndex].fetch_add(1, std::memory_order_acq_rel) + 1;
	loadProgress[deckIndex].store(0.0f, std::memory_order_release);

	getPlayer(deckIndex).markLoading();
	notifyLoadingStateChanged(deckIndex, DJAudioPlayer::LoadingState::Loading);

	loadPool.addJob(new LoadJob(*this, deckIndex, std::move(audioURL), gen, std::move(onComplete)),
	                true);
}

//==============================================================================

void AudioEngine::completeLoadBuffer(int deckIndex,
                                     int generation,
                                     TrackBufferPtr buffer,
                                     juce::URL audioURL,
                                     std::function<void(bool)> onComplete)
{
	jassert(juce::MessageManager::existsAndIsCurrentThread());
	if (generation != loadGeneration[deckIndex].load(std::memory_order_acquire))
	{
		if (onComplete) onComplete(false);
		return;
	}

	loadProgress[deckIndex].store(1.0f, std::memory_order_release);
	getPlayer(deckIndex).installTrackBuffer(std::move(buffer), audioURL);
	notifyLoadingStateChanged(deckIndex, DJAudioPlayer::LoadingState::Loaded);

	if (onComplete) onComplete(true);
}

void AudioEngine::completeLoad(int deckIndex,
                               std::unique_ptr<juce::AudioFormatReaderSource> source,
                               double sampleRate,
                               juce::URL audioURL,
                               std::function<void(bool)> onComplete)
{
	jassert(juce::MessageManager::existsAndIsCurrentThread());

	loadProgress[deckIndex].store(1.0f, std::memory_order_release);
	getPlayer(deckIndex).installLoadedSource(std::move(source), sampleRate, audioURL);
	notifyLoadingStateChanged(deckIndex, DJAudioPlayer::LoadingState::Loaded);

	if (onComplete) onComplete(true);
}

void AudioEngine::completeLoadFailed(int deckIndex,
                                     int generation,
                                     juce::URL audioURL,
                                     std::function<void(bool)> onComplete)
{
	jassert(juce::MessageManager::existsAndIsCurrentThread());
	// Ignore outdated failure results from superseded loads (M5).
	if (generation != loadGeneration[deckIndex].load(std::memory_order_acquire))
	{
		if (onComplete) onComplete(false);
		return;
	}

	loadProgress[deckIndex].store(0.0f, std::memory_order_release);
	getPlayer(deckIndex).markLoadFailed();
	notifyLoadingStateChanged(deckIndex, DJAudioPlayer::LoadingState::Failed);
	const juce::String fileName = audioURL.getFileName();
	listeners.call([deckIndex, fileName](Listener& l)
	{
		l.deckLoadFailed(deckIndex, fileName);
	});

	if (onComplete) onComplete(false);
}

//==============================================================================

void AudioEngine::addListener(Listener* l)    { listeners.add(l); }
void AudioEngine::removeListener(Listener* l) { listeners.remove(l); }

void AudioEngine::notifyLoadingStateChanged(int deckIndex, DJAudioPlayer::LoadingState newState)
{
	listeners.call([deckIndex, newState](Listener& l)
	{
		l.deckLoadingStateChanged(deckIndex, newState);
	});
}
