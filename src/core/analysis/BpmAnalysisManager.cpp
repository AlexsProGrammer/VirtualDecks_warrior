#include "BpmAnalysisManager.h"

//==============================================================================

BpmAnalysisManager::BpmAnalysisManager(juce::AudioFormatManager& formatManager, int numThreads)
	: formatManager(formatManager), threadPool(numThreads)
{
}

BpmAnalysisManager::~BpmAnalysisManager()
{
	threadPool.removeAllJobs(true, 10000);
}

//==============================================================================

void BpmAnalysisManager::analyzeTrack(const juce::File& audioFile, const juce::String& fileHash)
{
	if (fileHash.isEmpty() || !audioFile.existsAsFile())
	{
		DBG("BpmAnalysisManager::analyzeTrack - skipped: hash=" + fileHash + " exists=" + juce::String(audioFile.existsAsFile() ? "yes" : "no") + " path=" + audioFile.getFullPathName());
		return;
	}

	DBG("BpmAnalysisManager::analyzeTrack - queuing: " + audioFile.getFileName() + " hash=" + fileHash);

	// All disk-touching pre-checks (cache lookup + TagLib metadata read)
	// have moved into AnalysisJob::runJob so this call returns instantly
	// and never blocks the UI thread on filesystem I/O.
	threadPool.addJob(new AnalysisJob(*this, audioFile, fileHash), true);
}

//==============================================================================

void BpmAnalysisManager::addListener(Listener* listener)
{
	listeners.add(listener);
}

void BpmAnalysisManager::removeListener(Listener* listener)
{
	listeners.remove(listener);
}

void BpmAnalysisManager::notifyListeners(const juce::String& fileHash, double bpm)
{
	listeners.call([&](Listener& l) { l.bpmAnalysisComplete(fileHash, bpm); });
}

//==============================================================================

BpmAnalysisManager::AnalysisJob::AnalysisJob(BpmAnalysisManager& owner, const juce::File& file, const juce::String& hash)
	: juce::ThreadPoolJob("BPM-" + hash.substring(0, 8)),
	  owner(owner),
	  audioFile(file),
	  fileHash(hash)
{
}

juce::ThreadPoolJob::JobStatus BpmAnalysisManager::AnalysisJob::runJob()
{
	// 1) Cache lookup (off-thread now). If this analysis version already ran
	//    (even when BPM was 0), fast-path notify and exit so tracks without a
	//    clear beat are analysed only once.
	if (TrackDataCache::exists(fileHash))
	{
		TrackData cached = TrackDataCache::load(fileHash);
		if (cached.analysisVersion >= TrackData::kAnalysisVersion)
		{
			if (cached.detectedBpm > 0.0)
			{
				double bpm = cached.detectedBpm;
				auto* mgr = &owner;
				auto hash = fileHash;
				juce::MessageManager::callAsync([mgr, hash, bpm]() {
					mgr->notifyListeners(hash, bpm);
				});
			}
			return jobHasFinished;
		}
	}

	if (shouldExit())
		return jobHasFinished;

	// 2) Metadata pre-check (TagLib opens the file header; off-thread now).
	double metadataBpm = BpmDetector::readBpmFromMetadata(audioFile.getFullPathName());
	if (metadataBpm > 0.0)
	{
		TrackDataCache::updateAsync(fileHash, [metadataBpm](TrackData& data)
		{
			data.detectedBpm     = metadataBpm;
			data.confidence      = 1.0;
			data.analysisVersion = TrackData::kAnalysisVersion;
			if (! data.beatGrid.isManualBpm)
				data.beatGrid.bpm = metadataBpm;
		});

		auto* mgr = &owner;
		auto hash = fileHash;
		juce::MessageManager::callAsync([mgr, hash, metadataBpm]() {
			mgr->notifyListeners(hash, metadataBpm);
		});
		return jobHasFinished;
	}

	if (shouldExit())
		return jobHasFinished;

	// 3) Full audio analysis fallback. Create a thread-local
	// AudioFormatManager since the shared one is not thread-safe for
	// concurrent createReaderFor() calls.
	juce::AudioFormatManager localFormatManager;
	localFormatManager.registerBasicFormats();

	std::unique_ptr<juce::AudioFormatReader> reader(
		localFormatManager.createReaderFor(audioFile));

	if (reader == nullptr)
	{
		DBG("BpmAnalysisManager::AnalysisJob - no reader for: " + audioFile.getFileName());
		return jobHasFinished;
	}

	BpmResult bpmResult = BpmDetector::analyze(reader.get());
	DBG("BpmAnalysisManager::AnalysisJob - result bpm=" + juce::String(bpmResult.bpm) + " confidence=" + juce::String(bpmResult.confidence) + " for: " + audioFile.getFileName());

	// Merge into cache without wiping hot cues, loops, or manual BPM overrides.
	const double bpm        = bpmResult.bpm;
	const double confidence = bpmResult.confidence;
	TrackDataCache::updateAsync(fileHash, [bpm, confidence](TrackData& data)
	{
		data.detectedBpm     = bpm;
		data.confidence      = confidence;
		data.analysisVersion = TrackData::kAnalysisVersion;
		if (! data.beatGrid.isManualBpm)
			data.beatGrid.bpm = bpm;
	});

	// Notify on message thread - capture by value since the job
	// is deleted by the pool after runJob() returns.
	double detectedBpm = bpmResult.bpm;
	auto* mgr = &owner;
	auto hash = fileHash;
	juce::MessageManager::callAsync([mgr, hash, detectedBpm]() {
		mgr->notifyListeners(hash, detectedBpm);
	});

	return jobHasFinished;
}
