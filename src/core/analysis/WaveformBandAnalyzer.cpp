#include "WaveformBandAnalyzer.h"
#include "../data/TrackDataCache.h"
#include "../data/BackgroundJobs.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace {
	constexpr double kLowCutoffHz  = 500.0;
	constexpr double kHighCutoffHz = 5000.0;
	constexpr int    kReadBlockSize = 4096;

	struct RawFrame {
		double low = 0.0;
		double mid = 0.0;
		double high = 0.0;
		float  amp = 0.0f;
	};

	struct ChannelFilters {
		juce::IIRFilter low;
		juce::IIRFilter high;
		juce::IIRFilter midHp;
		juce::IIRFilter midLp;
	};

	void initFilters(std::array<ChannelFilters, 2>& filters, double sr, int numChannels)
	{
		auto lowCoeffs   = juce::IIRCoefficients::makeLowPass (sr, kLowCutoffHz);
		auto highCoeffs  = juce::IIRCoefficients::makeHighPass(sr, kHighCutoffHz);
		auto midHpCoeffs = juce::IIRCoefficients::makeHighPass(sr, kLowCutoffHz);
		auto midLpCoeffs = juce::IIRCoefficients::makeLowPass (sr, kHighCutoffHz);

		for (int c = 0; c < numChannels; ++c)
		{
			filters[(size_t) c].low  .setCoefficients(lowCoeffs);
			filters[(size_t) c].high .setCoefficients(highCoeffs);
			filters[(size_t) c].midHp.setCoefficients(midHpCoeffs);
			filters[(size_t) c].midLp.setCoefficients(midLpCoeffs);
		}
	}

	juce::uint8 gammaByte(double x) noexcept
	{
		const double g = std::sqrt(juce::jlimit(0.0, 1.0, x));
		return (juce::uint8) juce::jlimit(0, 255, (int) std::round(g * 255.0));
	}

	/// Build a coarser mipmap level from a finer one by max-pooling each group.
	WaveformLevel downsampleLevel(const WaveformLevel& src, double targetFps)
	{
		WaveformLevel dst;
		if (src.empty() || targetFps <= 0.0)
			return dst;

		const double ratio = src.framesPerSecond / targetFps;
		if (ratio <= 1.05)
		{
			dst = src;
			return dst;
		}

		const int srcN = (int) src.frames.size();
		const int dstN = juce::jmax(1, (int) std::ceil((double) srcN / ratio));
		dst.framesPerSecond = targetFps;
		dst.frames.resize((size_t) dstN);

		for (int i = 0; i < dstN; ++i)
		{
			const int i0 = juce::jlimit(0, srcN - 1, (int) std::floor((double) i * ratio));
			const int i1 = juce::jlimit(i0, srcN - 1, (int) std::ceil((double) (i + 1) * ratio) - 1);
			int maxL = 0, maxM = 0, maxH = 0, maxA = 0;
			for (int j = i0; j <= i1; ++j)
			{
				const auto& f = src.frames[(size_t) j];
				maxL = juce::jmax(maxL, (int) f.low);
				maxM = juce::jmax(maxM, (int) f.mid);
				maxH = juce::jmax(maxH, (int) f.high);
				maxA = juce::jmax(maxA, (int) f.amp);
			}
			dst.frames[(size_t) i] = { (juce::uint8) maxL, (juce::uint8) maxM,
			                           (juce::uint8) maxH, (juce::uint8) maxA };
		}
		return dst;
	}

	WaveformData finalizeLevels(const std::vector<RawFrame>& raw,
	                            double finestFps,
	                            double durationSecs,
	                            double maxLow,
	                            double maxMid,
	                            double maxHigh,
	                            float  maxPeak,
	                            bool   isComplete,
	                            double filledSecs)
	{
		WaveformData data;
		data.durationSeconds = durationSecs;
		data.isComplete      = isComplete;
		data.filledSeconds   = filledSecs;

		if (raw.empty() || finestFps <= 0.0)
			return data;

		const double invLow  = 1.0 / juce::jmax(1e-9, maxLow);
		const double invMid  = 1.0 / juce::jmax(1e-9, maxMid);
		const double invHigh = 1.0 / juce::jmax(1e-9, maxHigh);
		const float  invAmp  = 1.0f / juce::jmax(1e-6f, maxPeak);

		auto& lvl0 = data.levels[0];
		lvl0.framesPerSecond = finestFps;
		lvl0.frames.resize(raw.size());
		for (size_t i = 0; i < raw.size(); ++i)
		{
			BandFrame f;
			f.low  = gammaByte(raw[i].low  * invLow);
			f.mid  = gammaByte(raw[i].mid  * invMid);
			f.high = gammaByte(raw[i].high * invHigh);
			f.amp  = gammaByte((double) (raw[i].amp * invAmp));
			lvl0.frames[i] = f;
		}

		data.levels[1] = downsampleLevel(lvl0, WaveformData::kLevelRates[1]);
		data.levels[2] = downsampleLevel(lvl0, WaveformData::kLevelRates[2]);
		return data;
	}

	template <typename BlockReaderFn>
	WaveformData computeFromSampleSource(double sr,
	                                     juce::int64 totalSamples,
	                                     int numChannels,
	                                     BlockReaderFn&& readBlock,
	                                     std::function<void(WaveformDataPtr)> onProgress)
	{
		if (totalSamples <= 0 || sr <= 0.0 || numChannels <= 0)
			return {};

		const double durationSecs = (double) totalSamples / sr;
		double targetFps = WaveformBandAnalyzer::kFinestFps;
		juce::int64 estFrames = (juce::int64) std::ceil(durationSecs * targetFps);
		if (estFrames > WaveformBandAnalyzer::kMaxFinestFrames)
		{
			estFrames = WaveformBandAnalyzer::kMaxFinestFrames;
			targetFps = (double) estFrames / durationSecs;
		}

		const int samplesPerFrame = juce::jmax(1, (int) std::round(sr / targetFps));
		const double effectiveFps = sr / (double) samplesPerFrame;

		std::array<ChannelFilters, 2> filters;
		initFilters(filters, sr, numChannels);

		juce::AudioBuffer<float> sourceBuf(numChannels, kReadBlockSize);
		juce::AudioBuffer<float> lowBuf   (numChannels, kReadBlockSize);
		juce::AudioBuffer<float> highBuf  (numChannels, kReadBlockSize);
		juce::AudioBuffer<float> midBuf   (numChannels, kReadBlockSize);

		std::vector<RawFrame> raw;
		raw.reserve((size_t) estFrames + 1);

		double accLow = 0.0, accMid = 0.0, accHigh = 0.0;
		float  accPeak = 0.0f;
		int    accSamples = 0;

		double maxLow = 1e-9, maxMid = 1e-9, maxHigh = 1e-9;
		float  maxPeak = 1e-6f;

		const juce::int64 progressStepSamples = (juce::int64) std::llround(sr * 15.0);
		juce::int64 nextProgressAt = progressStepSamples;

		juce::int64 readPos = 0;
		while (readPos < totalSamples)
		{
			if (auto* job = juce::ThreadPoolJob::getCurrentThreadPoolJob())
				if (job->shouldExit())
					return {};

			const juce::int64 remaining = totalSamples - readPos;
			const int toRead = (remaining > (juce::int64) kReadBlockSize) ? kReadBlockSize : (int) remaining;
			if (! readBlock(sourceBuf, readPos, toRead))
				break;

			for (int c = 0; c < numChannels; ++c)
			{
				lowBuf .copyFrom(c, 0, sourceBuf, c, 0, toRead);
				highBuf.copyFrom(c, 0, sourceBuf, c, 0, toRead);
				midBuf .copyFrom(c, 0, sourceBuf, c, 0, toRead);

				filters[(size_t) c].low  .processSamples(lowBuf .getWritePointer(c), toRead);
				filters[(size_t) c].high .processSamples(highBuf.getWritePointer(c), toRead);
				filters[(size_t) c].midHp.processSamples(midBuf .getWritePointer(c), toRead);
				filters[(size_t) c].midLp.processSamples(midBuf .getWritePointer(c), toRead);
			}

			for (int i = 0; i < toRead; ++i)
			{
				double sLow = 0.0, sMid = 0.0, sHigh = 0.0;
				float  sPeak = 0.0f;
				for (int c = 0; c < numChannels; ++c)
				{
					const float lv = lowBuf .getSample(c, i);
					const float mv = midBuf .getSample(c, i);
					const float hv = highBuf.getSample(c, i);
					const float rv = sourceBuf.getSample(c, i);
					sLow  += (double) lv * lv;
					sMid  += (double) mv * mv;
					sHigh += (double) hv * hv;
					sPeak  = juce::jmax(sPeak, std::abs(rv));
				}
				accLow  += sLow;
				accMid  += sMid;
				accHigh += sHigh;
				accPeak  = juce::jmax(accPeak, sPeak);
				++accSamples;

				if (accSamples >= samplesPerFrame)
				{
					const double inv = 1.0 / (double) juce::jmax(1, accSamples * numChannels);
					RawFrame rf;
					rf.low  = std::sqrt(accLow  * inv);
					rf.mid  = std::sqrt(accMid  * inv);
					rf.high = std::sqrt(accHigh * inv);
					rf.amp  = accPeak;
					raw.push_back(rf);

					maxLow  = juce::jmax(maxLow,  rf.low);
					maxMid  = juce::jmax(maxMid,  rf.mid);
					maxHigh = juce::jmax(maxHigh, rf.high);
					maxPeak = juce::jmax(maxPeak, rf.amp);

					accLow = accMid = accHigh = 0.0;
					accPeak = 0.0f;
					accSamples = 0;
				}
			}

			readPos += toRead;

			if (onProgress && readPos >= nextProgressAt && readPos < totalSamples)
			{
				nextProgressAt += progressStepSamples;
				const double filledSecs = (double) readPos / sr;
				auto partial = std::make_shared<const WaveformData>(
					finalizeLevels(raw, effectiveFps, durationSecs,
					               maxLow, maxMid, maxHigh, maxPeak,
					               false, filledSecs));
				juce::MessageManager::callAsync([onProgress, partial]() mutable {
					onProgress(std::move(partial));
				});
			}
		}

		if (accSamples > 0)
		{
			const double inv = 1.0 / (double) juce::jmax(1, accSamples * numChannels);
			RawFrame rf;
			rf.low  = std::sqrt(accLow  * inv);
			rf.mid  = std::sqrt(accMid  * inv);
			rf.high = std::sqrt(accHigh * inv);
			rf.amp  = accPeak;
			raw.push_back(rf);

			maxLow  = juce::jmax(maxLow,  rf.low);
			maxMid  = juce::jmax(maxMid,  rf.mid);
			maxHigh = juce::jmax(maxHigh, rf.high);
			maxPeak = juce::jmax(maxPeak, rf.amp);
		}

		return finalizeLevels(raw, effectiveFps, durationSecs,
		                      maxLow, maxMid, maxHigh, maxPeak,
		                      true, durationSecs);
	}
} // namespace

//==============================================================================

WaveformData WaveformBandAnalyzer::computeFromBuffer(const TrackBuffer& buffer)
{
	const int numChannels = juce::jmin(buffer.numChannels(), 2);
	if (numChannels <= 0 || buffer.lengthInSamples <= 0)
		return {};

	return computeFromSampleSource(
		buffer.sampleRate,
		buffer.lengthInSamples,
		numChannels,
		[&buffer, numChannels](juce::AudioBuffer<float>& dst, juce::int64 readPos, int toRead) {
			for (int c = 0; c < numChannels; ++c)
				dst.copyFrom(c, 0, buffer.samples, c, (int) readPos, toRead);
			return true;
		},
		{});
}

void WaveformBandAnalyzer::analyzeAsync(juce::File file,
                                        juce::String fileHash,
                                        TrackBufferPtr trackBuffer,
                                        std::function<void(WaveformDataPtr)> onReady,
                                        std::function<void(WaveformDataPtr)> onProgress)
{
	if (! onReady)
		return;

	auto deliver = [cb = std::move(onReady)](WaveformDataPtr data) mutable {
		juce::MessageManager::callAsync([cb = std::move(cb), data = std::move(data)]() mutable {
			cb(std::move(data));
		});
	};

	BackgroundJobs::instance().bandAnalyzerPool().addJob(
		[file, fileHash, trackBuffer = std::move(trackBuffer), deliver = std::move(deliver), onProgress = std::move(onProgress)]() mutable {
			if (auto* job = juce::ThreadPoolJob::getCurrentThreadPoolJob())
				if (job->shouldExit())
					return;

			// 1. Check .bands v2 cache first.
			if (fileHash.isNotEmpty())
			{
				if (auto cached = TrackDataCache::loadBands(fileHash))
				{
					deliver(std::move(cached));
					return;
				}
			}

			// 2. Compute from pre-decoded TrackBuffer if available (no second file decode).
			WaveformData computed;
			if (trackBuffer != nullptr && trackBuffer->lengthInSamples > 0)
			{
				const int numChannels = juce::jmin(trackBuffer->numChannels(), 2);
				computed = computeFromSampleSource(
					trackBuffer->sampleRate,
					trackBuffer->lengthInSamples,
					numChannels,
					[&trackBuffer, numChannels](juce::AudioBuffer<float>& dst, juce::int64 readPos, int toRead) {
						for (int c = 0; c < numChannels; ++c)
							dst.copyFrom(c, 0, trackBuffer->samples, c, (int) readPos, toRead);
						return true;
					},
					onProgress);
			}
			else
			{
				// Fallback for streaming tracks (> 20 min).
				juce::AudioFormatManager localFormatManager;
				localFormatManager.registerBasicFormats();
				std::unique_ptr<juce::AudioFormatReader> reader(localFormatManager.createReaderFor(file));
				if (reader != nullptr && reader->lengthInSamples > 0 && reader->sampleRate > 0.0)
				{
					const int numChannels = juce::jmin((int) reader->numChannels, 2);
					computed = computeFromSampleSource(
						reader->sampleRate,
						reader->lengthInSamples,
						numChannels,
						[&reader, numChannels](juce::AudioBuffer<float>& dst, juce::int64 readPos, int toRead) {
							dst.clear();
							return reader->read(&dst, 0, toRead, readPos, true, numChannels > 1);
						},
						onProgress);
				}
			}

			if (auto* job = juce::ThreadPoolJob::getCurrentThreadPoolJob())
				if (job->shouldExit())
					return;

			auto shared = std::make_shared<const WaveformData>(std::move(computed));

			// 3. Persist v2 cache for instant repeat loads.
			if (fileHash.isNotEmpty() && ! shared->empty() && shared->isComplete)
				TrackDataCache::saveBands(fileHash, *shared);

			deliver(std::move(shared));
		});
}
