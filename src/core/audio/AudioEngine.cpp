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
	player1.prepareToPlay(samplesPerBlockExpected, safeSr);
	player2.prepareToPlay(samplesPerBlockExpected, safeSr);
	mixerSource.prepareToPlay(samplesPerBlockExpected, safeSr);

	masterGainSmoother.reset(safeSr, 0.020);
	masterGainSmoother.setCurrentAndTargetValue(masterOutputGain.load(std::memory_order_acquire));

	juce::dsp::ProcessSpec spec;
	spec.sampleRate       = safeSr;
	spec.maximumBlockSize = (juce::uint32) juce::jmax(1, samplesPerBlockExpected);
	spec.numChannels      = 2;
	masterLimiter.prepare(spec);
	masterLimiter.setThreshold(kMasterCeilingDb);
	masterLimiter.setRelease(50.0f);
	masterLimiter.reset();
}

void AudioEngine::getNextAudioBlock(const juce::AudioSourceChannelInfo& bufferToFill)
{
	mixerSource.getNextAudioBlock(bufferToFill);

	if (bufferToFill.buffer == nullptr || bufferToFill.numSamples <= 0)
		return;

	const int numCh      = bufferToFill.buffer->getNumChannels();
	const int numSamples = bufferToFill.numSamples;
	const int start      = bufferToFill.startSample;

	// Apply smoothed master output gain (M3).
	masterGainSmoother.setTargetValue(masterOutputGain.load(std::memory_order_acquire));
	if (masterGainSmoother.isSmoothing())
	{
		for (int i = 0; i < numSamples; ++i)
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
					bufferToFill.buffer->getWritePointer(ch, start), g, numSamples);
		}
	}

	// Check if input to limiter exceeds ceiling (-0.3 dBFS).
	float prePeak = 0.0f;
	for (int ch = 0; ch < numCh; ++ch)
		prePeak = juce::jmax(prePeak, bufferToFill.buffer->getMagnitude(ch, start, numSamples));
	if (prePeak > kMasterCeilingLinear)
		masterLimiting.store(true, std::memory_order_release);

	// Master limiter with ceiling -0.3 dBFS (H11).
	if (numCh > 0)
	{
		juce::dsp::AudioBlock<float> block(bufferToFill.buffer->getArrayOfWritePointers(),
		                                   (size_t) juce::jmin(2, numCh),
		                                   (size_t) start,
		                                   (size_t) numSamples);
		juce::dsp::ProcessContextReplacing<float> context(block);
		masterLimiter.process(context);

		// Safety ceiling clamp to guarantee zero overshoot on extreme transients.
		for (int ch = 0; ch < numCh; ++ch)
		{
			float* data = bufferToFill.buffer->getWritePointer(ch, start);
			for (int i = 0; i < numSamples; ++i)
				data[i] = juce::jlimit(-kMasterCeilingLinear, kMasterCeilingLinear, data[i]);
		}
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
// Headphone cue routing

void AudioEngine::setCueDeck(int deckIndex) noexcept
{
	const int old = cueDeckIndex.exchange(deckIndex, std::memory_order_acq_rel);
	if (old == deckIndex)
		return;

	if (old == 0 || old == 1)
	{
		getPlayer(old).enableCueTap(false);
		getPlayer(old).setMasterMuted(false);
	}

	if (deckIndex == 0 || deckIndex == 1)
	{
		getPlayer(deckIndex).enableCueTap(true);
		getPlayer(deckIndex).setMasterMuted(true);
	}
}

int AudioEngine::getCuedDeckIndex() const noexcept
{
	return cueDeckIndex.load(std::memory_order_acquire);
}

DJAudioPlayer* AudioEngine::getCuedPlayer() noexcept
{
	const int idx = cueDeckIndex.load(std::memory_order_acquire);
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
