#include "BpmAnalysisManager.h"

//==============================================================================

BpmAnalysisManager::BpmAnalysisManager(juce::AudioFormatManager& formatManager, int numThreads)
	: formatManager(formatManager), threadPool(numThreads)
{
}

BpmAnalysisManager::~BpmAnalysisManager()
{
	masterReference.clear();
	cancelAll(1000);
}

void BpmAnalysisManager::cancelAll(int timeoutMs)
{
	priorityPool.removeAllJobs(true, timeoutMs);
	threadPool.removeAllJobs(true, timeoutMs);
}

//==============================================================================

void BpmAnalysisManager::analyzeTrack(const juce::File& audioFile, const juce::String& fileHash, bool highPriority)
{
	if (fileHash.isEmpty() || !audioFile.existsAsFile())
	{
		DBG("BpmAnalysisManager::analyzeTrack - skipped: hash=" + fileHash + " exists=" + juce::String(audioFile.existsAsFile() ? "yes" : "no") + " path=" + audioFile.getFullPathName());
		return;
	}

	DBG("BpmAnalysisManager::analyzeTrack - queuing: " + audioFile.getFileName() + " hash=" + fileHash + (highPriority ? " [PRIORITY]" : ""));

	// All disk-touching pre-checks (cache lookup + TagLib metadata read)
	// have moved into AnalysisJob::runJob so this call returns instantly
	// and never blocks the UI thread on filesystem I/O.
	auto* job = new AnalysisJob(*this, audioFile, fileHash);
	if (highPriority)
		priorityPool.addJob(job, true);
	else
		threadPool.addJob(job, true);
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

void BpmAnalysisManager::notifyListeners(const juce::String& fileHash, const BpmResult& result)
{
	listeners.call([&](Listener& l) { l.bpmAnalysisComplete(fileHash, result); });
}

//==============================================================================

BpmAnalysisManager::AnalysisJob::AnalysisJob(BpmAnalysisManager& owner, const juce::File& file, const juce::String& hash)
	: juce::ThreadPoolJob("BPM-" + hash.substring(0, 8)),
	  ownerRef(&owner),
	  audioFile(file),
	  fileHash(hash)
{
}

juce::ThreadPoolJob::JobStatus BpmAnalysisManager::AnalysisJob::runJob()
{
	if (shouldExit())
		return jobHasFinished;

	// 1) Cache lookup (off-thread). If this analysis version already ran
	//    (even when BPM was 0), fast-path notify and exit so tracks without a
	//    clear beat are analysed only once.
	if (TrackDataCache::exists(fileHash))
	{
		TrackData cached = TrackDataCache::load(fileHash);
		if (cached.detected.version >= TrackData::kAnalysisVersion)
		{
			BpmResult res;
			res.bpm               = cached.detected.bpm;
			res.altBpm            = cached.detected.altBpm;
			res.confidence        = cached.detected.confidence;
			res.gridOffsetSecs    = cached.detected.offsetSecs;
			res.downbeatUncertain = cached.detected.downbeatUncertain;
			auto weakMgr = ownerRef;
			auto hash = fileHash;
			juce::MessageManager::callAsync([weakMgr, hash, res]() {
				if (auto* mgr = weakMgr.get())
					mgr->notifyListeners(hash, res);
			});
			return jobHasFinished;
		}
	}

	if (shouldExit())
		return jobHasFinished;

	// 2) Full audio analysis (single pass over entire track for accurate BPM
	//    and first-beat offset). If the audio detector finds nothing (e.g.
	//    sparse intro / very quiet file), fall back to TagLib metadata BPM.
	juce::AudioFormatManager localFormatManager;
	localFormatManager.registerBasicFormats();

	std::unique_ptr<juce::AudioFormatReader> reader(
		localFormatManager.createReaderFor(audioFile));

	BpmResult bpmResult;
	if (reader != nullptr)
	{
		bpmResult = BpmDetector::analyze(reader.get());
		DBG("BpmAnalysisManager::AnalysisJob - result bpm=" + juce::String(bpmResult.bpm, 2)
		    + " offset=" + juce::String(bpmResult.gridOffsetSecs, 3)
		    + " confidence=" + juce::String(bpmResult.confidence, 2)
		    + " for: " + audioFile.getFileName());
	}
	else
	{
		DBG("BpmAnalysisManager::AnalysisJob - no reader for: " + audioFile.getFileName());
	}

	if (shouldExit())
		return jobHasFinished;

	if (bpmResult.bpm <= 0.0)
	{
		const double metadataBpm = BpmDetector::readBpmFromMetadata(audioFile.getFullPathName());
		if (metadataBpm > 0.0)
		{
			bpmResult.bpm        = metadataBpm;
			bpmResult.confidence = 0.5;
		}
	}

	// Merge into cache without wiping hot cues, loops, or manual overrides (H20).
	TrackDataCache::updateAsync(fileHash, [bpmResult](TrackData& data)
	{
		data.detected.bpm               = bpmResult.bpm;
		data.detected.offsetSecs        = bpmResult.gridOffsetSecs;
		data.detected.altBpm            = bpmResult.altBpm;
		data.detected.confidence        = bpmResult.confidence;
		data.detected.version           = TrackData::kAnalysisVersion;
		data.detected.downbeatUncertain = bpmResult.downbeatUncertain;
		data.resolveEffectiveBeatGrid();
	});

	// Notify on message thread - capture WeakReference so destruction during
	// shutdown never dereferences a dangling BpmAnalysisManager pointer.
	auto weakMgr = ownerRef;
	auto hash = fileHash;
	juce::MessageManager::callAsync([weakMgr, hash, bpmResult]() {
		if (auto* mgr = weakMgr.get())
			mgr->notifyListeners(hash, bpmResult);
	});

	return jobHasFinished;
}
