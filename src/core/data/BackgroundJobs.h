#pragma once

#include <JuceHeader.h>

/**
 * Central owner for shared background thread pools (Plan 10, Step 1).
 *
 * Replaces scattered function-local `static juce::ThreadPool` instances so
 * shutdown order is explicit and deterministic:
 *   - analysis pools can be cancelled quickly (within 1 s)
 *   - track data save pool can finish all queued writes (up to 5 s)
 */
class BackgroundJobs
{
public:
	static BackgroundJobs& instance();

	juce::ThreadPool& trackDataPool()    { return trackData; }
	juce::ThreadPool& fileHashPool()     { return fileHash; }
	juce::ThreadPool& bandAnalyzerPool() { return bandAnalyzer; }

	/// Cancel pending/running waveform band analysis and file hashing jobs.
	/// Returns promptly even if a slow job ignores shouldExit().
	void cancelAnalysis(int timeoutMs = 1000);

	/// Wait for all queued track-data save/load jobs to complete, up to timeoutMs.
	void flushTrackData(int timeoutMs = 5000);

	/// Convenience shutdown called by MainComponent during app exit.
	void shutdown(int analysisTimeoutMs = 1000, int saveTimeoutMs = 5000);

private:
	BackgroundJobs() = default;
	~BackgroundJobs();

	BackgroundJobs(const BackgroundJobs&) = delete;
	BackgroundJobs& operator=(const BackgroundJobs&) = delete;

	juce::ThreadPool trackData    { 1 };
	juce::ThreadPool fileHash     { 1 };
	juce::ThreadPool bandAnalyzer { 2 };
};
