#pragma once

#include <JuceHeader.h>
#include "BpmDetector.h"
#include "../data/TrackDataCache.h"

/**
 * Background BPM analysis manager using a thread pool.
 *
 * Queues audio files for BPM analysis on background threads and notifies
 * listeners on the message thread when results are ready. Automatically
 * caches results via TrackDataCache to avoid re-analysis.
 */
class BpmAnalysisManager {
public:
	/**
	 * Listener interface for BPM analysis completion callbacks.
	 * Callbacks are invoked on the message thread.
	 */
	class Listener {
	public:
		virtual ~Listener() = default;

		/**
		 * Called when BPM analysis completes for a track.
		 *
		 * @param fileHash The content hash of the analysed file
		 * @param result   The full analysis result (bpm == 0.0 if no steady beat)
		 */
		virtual void bpmAnalysisComplete(const juce::String& fileHash, const BpmResult& result) = 0;
	};

	/**
	 * Constructor.
	 *
	 * @param formatManager Reference to the app's AudioFormatManager
	 * @param numThreads Number of worker threads (default 2)
	 */
	BpmAnalysisManager(juce::AudioFormatManager& formatManager, int numThreads = 2);

	/** Destructor - waits for pending jobs to complete. */
	~BpmAnalysisManager();

	/**
	 * Queue a track for background BPM analysis.
	 *
	 * If cached data already exists for this analysis version, the listener is
	 * notified immediately without re-analysing.
	 *
	 * @param audioFile    The audio file to analyse
	 * @param fileHash     The content hash of the file
	 * @param highPriority True for tracks loaded onto a deck (runs ahead of imports)
	 */
	void analyzeTrack(const juce::File& audioFile, const juce::String& fileHash, bool highPriority = false);

	/** Add a listener for analysis completion events. */
	void addListener(Listener* listener);

	/** Remove a previously added listener. */
	void removeListener(Listener* listener);

	/** Notify listeners on the calling thread (should be message thread). */
	void notifyListeners(const juce::String& fileHash, const BpmResult& result);

	/** Cancel queued/running analysis jobs and wait up to timeoutMs. */
	void cancelAll(int timeoutMs = 1000);

private:
	juce::WeakReference<BpmAnalysisManager>::Master masterReference;
	friend class juce::WeakReference<BpmAnalysisManager>;

	juce::AudioFormatManager& formatManager;
	juce::ThreadPool threadPool;
	juce::ThreadPool priorityPool { 1 };
	juce::ListenerList<Listener> listeners;

	/**
	 * ThreadPoolJob that performs the actual BPM analysis.
	 */
	class AnalysisJob : public juce::ThreadPoolJob {
	public:
		AnalysisJob(BpmAnalysisManager& owner, const juce::File& file, const juce::String& hash);
		JobStatus runJob() override;

	private:
		juce::WeakReference<BpmAnalysisManager> ownerRef;
		juce::File audioFile;
		juce::String fileHash;
	};
};
