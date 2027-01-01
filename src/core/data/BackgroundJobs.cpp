#include "BackgroundJobs.h"

BackgroundJobs& BackgroundJobs::instance()
{
	static BackgroundJobs jobs;
	return jobs;
}

BackgroundJobs::~BackgroundJobs()
{
	cancelAnalysis(1000);
	flushTrackData(5000);
}

void BackgroundJobs::cancelAnalysis(int timeoutMs)
{
	bandAnalyzer.removeAllJobs(true, timeoutMs);
	fileHash.removeAllJobs(true, timeoutMs);
}

void BackgroundJobs::flushTrackData(int timeoutMs)
{
	const juce::int64 deadlineMs = juce::Time::getMillisecondCounterHiRes() + timeoutMs;
	while (trackData.getNumJobs() > 0)
	{
		if (juce::Time::getMillisecondCounterHiRes() >= deadlineMs)
		{
			DBG("BackgroundJobs::flushTrackData - timed out with "
			    + juce::String(trackData.getNumJobs()) + " job(s) remaining");
			trackData.removeAllJobs(true, 500);
			break;
		}
		juce::Thread::sleep(5);
	}
}

void BackgroundJobs::shutdown(int analysisTimeoutMs, int saveTimeoutMs)
{
	cancelAnalysis(analysisTimeoutMs);
	flushTrackData(saveTimeoutMs);
}
