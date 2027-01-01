#include "BpmDetector.h"
#include "BeatGrid.h"
#include <fileref.h>
#include <tag.h>
#include <tpropertymap.h>
#include <algorithm>
#include <cmath>
#include <numeric>
#include <vector>

namespace
{
	constexpr double kTargetRate   = 11025.0;
	constexpr int    kFftOrder     = 8;               // 256 samples (~23.2 ms at 11.025 kHz)
	constexpr int    kFftSize      = 1 << kFftOrder;
	constexpr int    kHopSize      = 64;              // ~5.8 ms hop at 11.025 kHz
	constexpr double kMinBpm       = 60.0;
	constexpr double kMaxBpm       = 200.0;
	constexpr double kMinTrackSecs = 4.0;
	constexpr double kSilenceRms   = 1.0e-4;
	constexpr int    kPhaseBins    = 128;

	// Gentle prior slightly favouring typical 90-180 BPM tempos.
	double tempoPrior(double bpm) noexcept
	{
		if (bpm <= 0.0)
			return 0.0;
		const double oct = std::log2(bpm / 128.0);
		double p = 0.85 + 0.15 * std::exp(-0.5 * (oct / 0.55) * (oct / 0.55));
		if (bpm < 90.0)
			p *= 0.94;
		else if (bpm > 180.0)
			p *= 0.92;
		return p;
	}

	struct OnsetCurves
	{
		std::vector<float> fullFlux;
		std::vector<float> lowFlux;
		std::vector<float> combined;
		std::vector<float> lowEnergy;
		std::vector<float> fullEnergy;
		double envRate = kTargetRate / static_cast<double>(kHopSize);
		double rms = 0.0;
	};

	// Subtract running mean and half-wave rectify to whiten compressed audio.
	void adaptiveMeanSubtract(std::vector<float>& curve, int halfWindow)
	{
		const int n = static_cast<int>(curve.size());
		if (n == 0 || halfWindow <= 0)
			return;

		std::vector<double> prefix(static_cast<size_t>(n + 1), 0.0);
		for (int i = 0; i < n; ++i)
			prefix[static_cast<size_t>(i + 1)] = prefix[static_cast<size_t>(i)] + curve[static_cast<size_t>(i)];

		for (int i = 0; i < n; ++i)
		{
			const int lo = std::max(0, i - halfWindow);
			const int hi = std::min(n, i + halfWindow + 1);
			const double mean = (prefix[static_cast<size_t>(hi)] - prefix[static_cast<size_t>(lo)])
			                  / static_cast<double>(hi - lo);
			const float v = curve[static_cast<size_t>(i)] - static_cast<float>(mean);
			curve[static_cast<size_t>(i)] = (v > 0.0f) ? v : 0.0f;
		}
	}

	OnsetCurves computeOnsetCurves(const std::vector<float>& monoDownsampled, double rate)
	{
		OnsetCurves out;
		out.envRate = rate / static_cast<double>(kHopSize);

		const int numSamples = static_cast<int>(monoDownsampled.size());
		if (numSamples < kFftSize + kHopSize)
			return out;

		// Overall RMS check
		double sqSum = 0.0;
		for (float s : monoDownsampled)
			sqSum += static_cast<double>(s) * static_cast<double>(s);
		out.rms = std::sqrt(sqSum / static_cast<double>(numSamples));
		if (out.rms < kSilenceRms)
			return out;

		const int numFrames = 1 + (numSamples - kFftSize) / kHopSize;
		out.fullFlux.assign(static_cast<size_t>(numFrames), 0.0f);
		out.lowFlux.assign(static_cast<size_t>(numFrames), 0.0f);
		out.combined.assign(static_cast<size_t>(numFrames), 0.0f);
		out.lowEnergy.assign(static_cast<size_t>(numFrames), 0.0f);
		out.fullEnergy.assign(static_cast<size_t>(numFrames), 0.0f);

		std::vector<float> window(static_cast<size_t>(kFftSize));
		for (int i = 0; i < kFftSize; ++i)
		{
			window[static_cast<size_t>(i)] = static_cast<float>(
				0.5 * (1.0 - std::cos(2.0 * juce::MathConstants<double>::pi * i / (kFftSize - 1))));
		}

		juce::dsp::FFT fft(kFftOrder);
		std::vector<float> fftBuf(static_cast<size_t>(kFftSize * 2), 0.0f);

		const int numBins = kFftSize / 2;
		// Low band (~40 Hz - 200 Hz)
		const double binHz = rate / static_cast<double>(kFftSize);
		const int lowStart = std::max(1, static_cast<int>(std::floor(40.0 / binHz)));
		const int lowEnd   = std::min(numBins - 1, static_cast<int>(std::ceil(220.0 / binHz)));

		std::vector<float> prevLogMag(static_cast<size_t>(numBins), 0.0f);
		constexpr float kLogScale = 10.0f;

		for (int f = 0; f < numFrames; ++f)
		{
			const int start = f * kHopSize;
			std::fill(fftBuf.begin(), fftBuf.end(), 0.0f);
			for (int i = 0; i < kFftSize; ++i)
				fftBuf[static_cast<size_t>(i)] = monoDownsampled[static_cast<size_t>(start + i)] * window[static_cast<size_t>(i)];

			fft.performRealOnlyForwardTransform(fftBuf.data(), true);

			float fullF = 0.0f;
			float lowF  = 0.0f;
			float fullE = 0.0f;
			float lowE  = 0.0f;

			for (int b = 1; b < numBins; ++b)
			{
				const float re = fftBuf[static_cast<size_t>(2 * b)];
				const float im = fftBuf[static_cast<size_t>(2 * b + 1)];
				const float mag = std::sqrt(re * re + im * im);
				const float logMag = std::log1p(kLogScale * mag);
				const float diff = logMag - prevLogMag[static_cast<size_t>(b)];
				prevLogMag[static_cast<size_t>(b)] = logMag;

				const float e = mag * mag;
				fullE += e;
				if (diff > 0.0f)
					fullF += diff;

				if (b >= lowStart && b <= lowEnd)
				{
					lowE += e;
					if (diff > 0.0f)
						lowF += diff;
				}
			}

			out.fullFlux[static_cast<size_t>(f)]   = fullF;
			out.lowFlux[static_cast<size_t>(f)]    = lowF;
			out.fullEnergy[static_cast<size_t>(f)] = fullE;
			out.lowEnergy[static_cast<size_t>(f)]  = lowE;
		}

		// Keep raw copies for phase/downbeat scoring; build whitened curve for tempo search.
		std::vector<float> whitenedFull = out.fullFlux;
		std::vector<float> whitenedLow  = out.lowFlux;
		const int halfWin = static_cast<int>(std::round(0.25 * out.envRate));
		adaptiveMeanSubtract(whitenedFull, halfWin);
		adaptiveMeanSubtract(whitenedLow, halfWin);

		// Normalize scales so low and full contribute meaningfully.
		auto rmsOf = [](const std::vector<float>& v) {
			double s = 0.0;
			for (float x : v) s += static_cast<double>(x) * static_cast<double>(x);
			return v.empty() ? 0.0 : std::sqrt(s / static_cast<double>(v.size()));
		};
		const double rFull = rmsOf(whitenedFull);
		const double rLow  = rmsOf(whitenedLow);

		if (rFull > 1e-6)
		{
			const float inv = static_cast<float>(1.0 / rFull);
			for (float& x : whitenedFull) x *= inv;
		}
		if (rLow > 1e-6)
		{
			const float inv = static_cast<float>(1.0 / rLow);
			for (float& x : whitenedLow) x *= inv;
		}

		for (int f = 0; f < numFrames; ++f)
			out.combined[static_cast<size_t>(f)] = whitenedFull[static_cast<size_t>(f)]
			                                     + 0.6f * whitenedLow[static_cast<size_t>(f)];

		return out;
	}

	// Score a candidate BPM by phase-folding the onset curve over the whole track.
	// Returns the peak smoothed folded onset strength normalized by the mean.
	double scoreTempoFolded(const std::vector<float>& onset, double envRate, double bpm,
	                        double* outBestPhaseNorm = nullptr, double* outMean = nullptr)
	{
		if (bpm <= 0.0 || onset.empty())
			return 0.0;

		const double periodFrames = 60.0 * envRate / bpm;
		if (periodFrames < 4.0)
			return 0.0;

		double bins[kPhaseBins] = {};
		const int n = static_cast<int>(onset.size());
		const double invPeriod = static_cast<double>(kPhaseBins) / periodFrames;

		for (int i = 0; i < n; ++i)
		{
			const float val = onset[static_cast<size_t>(i)];
			if (val <= 0.0f)
				continue;
			double pos = std::fmod(static_cast<double>(i) * invPeriod, static_cast<double>(kPhaseBins));
			if (pos < 0.0)
				pos += static_cast<double>(kPhaseBins);
			const int b0 = static_cast<int>(pos) & (kPhaseBins - 1);
			const int b1 = (b0 + 1) & (kPhaseBins - 1);
			const double frac = pos - std::floor(pos);
			bins[b0] += val * (1.0 - frac);
			bins[b1] += val * frac;
		}

		double sum = 0.0;
		double best = 0.0;
		int bestBin = 0;
		for (int b = 0; b < kPhaseBins; ++b)
		{
			const double s = 0.25 * bins[(b - 1 + kPhaseBins) & (kPhaseBins - 1)]
			               + 0.50 * bins[b]
			               + 0.25 * bins[(b + 1) & (kPhaseBins - 1)];
			sum += s;
			if (s > best)
			{
				best = s;
				bestBin = b;
			}
		}

		const double mean = sum / static_cast<double>(kPhaseBins);
		if (outBestPhaseNorm != nullptr)
			*outBestPhaseNorm = static_cast<double>(bestBin) / static_cast<double>(kPhaseBins);
		if (outMean != nullptr)
			*outMean = mean;

		return (mean > 1e-9) ? (best / mean) : 0.0;
	}

	// Refine around a seed BPM in two stages: ±2.0 BPM @ 0.1, then ±0.2 BPM @ 0.01.
	double refineTempo(const std::vector<float>& onset, double envRate, double seedBpm, double& outScore)
	{
		double bestBpm = seedBpm;
		double bestScore = 0.0;

		const double lo1 = std::max(55.0, seedBpm - 2.0);
		const double hi1 = std::min(210.0, seedBpm + 2.0);
		for (double bpm = lo1; bpm <= hi1 + 1e-9; bpm += 0.1)
		{
			const double s = scoreTempoFolded(onset, envRate, bpm);
			if (s > bestScore)
			{
				bestScore = s;
				bestBpm = bpm;
			}
		}

		const double lo2 = std::max(55.0, bestBpm - 0.20);
		const double hi2 = std::min(210.0, bestBpm + 0.20);
		for (double bpm = lo2; bpm <= hi2 + 1e-9; bpm += 0.01)
		{
			const double s = scoreTempoFolded(onset, envRate, bpm);
			if (s > bestScore)
			{
				bestScore = s;
				bestBpm = bpm;
			}
		}

		outScore = bestScore;
		return bestBpm;
	}

	// Find top candidate lag via autocorrelation of onset curve.
	struct AcfPeak
	{
		double bpm = 0.0;
		double strength = 0.0;
	};

	std::vector<AcfPeak> findAcfCandidates(const std::vector<float>& onset, double envRate, double& outRatio)
	{
		std::vector<AcfPeak> peaks;
		outRatio = 0.0;

		const int n = static_cast<int>(onset.size());
		const int minLag = std::max(1, static_cast<int>(std::floor(60.0 * envRate / kMaxBpm)));
		const int maxLag = std::min(n - 2, static_cast<int>(std::ceil(60.0 * envRate / kMinBpm)));
		if (minLag >= maxLag)
			return peaks;

		// Subtract mean for unbiased autocorrelation.
		double mean = 0.0;
		for (float x : onset) mean += x;
		mean /= static_cast<double>(n);

		std::vector<float> centered(static_cast<size_t>(n));
		double var = 0.0;
		for (int i = 0; i < n; ++i)
		{
			const float c = onset[static_cast<size_t>(i)] - static_cast<float>(mean);
			centered[static_cast<size_t>(i)] = c;
			var += static_cast<double>(c) * static_cast<double>(c);
		}
		if (var < 1e-9)
			return peaks;

		const int numLags = maxLag - minLag + 1;
		std::vector<double> acf(static_cast<size_t>(numLags), 0.0);
		double sumAbs = 0.0;
		double maxRaw = 0.0;

		for (int lag = minLag; lag <= maxLag; ++lag)
		{
			double sum = 0.0;
			const int count = n - lag;
			for (int i = 0; i < count; ++i)
				sum += static_cast<double>(centered[static_cast<size_t>(i)])
				     * static_cast<double>(centered[static_cast<size_t>(i + lag)]);

			const double raw = sum / static_cast<double>(count);
			const double bpm = 60.0 * envRate / static_cast<double>(lag);
			acf[static_cast<size_t>(lag - minLag)] = raw * tempoPrior(bpm);
			sumAbs += std::abs(raw);
			if (raw > maxRaw)
				maxRaw = raw;
		}

		const double avgAbs = sumAbs / static_cast<double>(numLags);
		outRatio = (avgAbs > 1e-12) ? (maxRaw / avgAbs) : 0.0;

		// Gather local maxima in ACF
		for (int i = 1; i < numLags - 1; ++i)
		{
			const double v = acf[static_cast<size_t>(i)];
			if (v > 0.0 && v >= acf[static_cast<size_t>(i - 1)] && v >= acf[static_cast<size_t>(i + 1)])
			{
				const double lag = static_cast<double>(minLag + i);
				AcfPeak p;
				p.bpm = 60.0 * envRate / lag;
				p.strength = v;
				peaks.push_back(p);
			}
		}

		std::sort(peaks.begin(), peaks.end(), [](const AcfPeak& a, const AcfPeak& b) {
			return a.strength > b.strength;
		});

		if (peaks.size() > 5)
			peaks.resize(5);
		return peaks;
	}

	// Detect the first beat offset in 1 ms steps, bass-weighted, with attack walk-back.
	double detectFirstBeatOffset(const OnsetCurves& curves, double bpm,
	                             double& outDownbeatOffset, bool& outUncertain)
	{
		outDownbeatOffset = 0.0;
		outUncertain = true;

		if (bpm <= 0.0 || curves.fullFlux.empty())
			return 0.0;

		const double beatPeriod = 60.0 / bpm;
		const int periodMs = std::max(50, static_cast<int>(std::round(beatPeriod * 1000.0)));
		const int numFrames = static_cast<int>(curves.fullFlux.size());
		const double frameSecs = 1.0 / curves.envRate;
		const double halfWinSecs = static_cast<double>(kFftSize) * 0.5 / kTargetRate;

		// Build bass-weighted onset score folded at 1 ms resolution.
		std::vector<double> phaseScore(static_cast<size_t>(periodMs), 0.0);

		// Compute simple scales so lowFlux dominates slightly (kick marks the beat).
		double lowSum = 0.0, fullSum = 0.0;
		for (int f = 0; f < numFrames; ++f)
		{
			lowSum  += curves.lowFlux[static_cast<size_t>(f)];
			fullSum += curves.fullFlux[static_cast<size_t>(f)];
		}
		const double lowGain  = (lowSum  > 1e-6) ? (2.0 / lowSum)  : 0.0;
		const double fullGain = (fullSum > 1e-6) ? (1.0 / fullSum) : 0.0;

		for (int f = 0; f < numFrames; ++f)
		{
			const double w = lowGain  * curves.lowFlux[static_cast<size_t>(f)]
			               + fullGain * curves.fullFlux[static_cast<size_t>(f)];
			if (w <= 0.0)
				continue;

			// Frame f represents audio centered around f * frameSecs + halfWinSecs.
			const double t = static_cast<double>(f) * frameSecs + halfWinSecs;
			double mod = std::fmod(t, beatPeriod);
			if (mod < 0.0) mod += beatPeriod;
			const int ms = static_cast<int>(std::round(mod * 1000.0)) % periodMs;
			phaseScore[static_cast<size_t>(ms)] += w;
		}

		// Smooth slightly (5 ms triangle/boxcar) to suppress single-ms jitter.
		std::vector<double> smooth(static_cast<size_t>(periodMs), 0.0);
		double bestVal = -1.0;
		int bestMs = 0;
		for (int m = 0; m < periodMs; ++m)
		{
			double s = 0.0;
			for (int k = -3; k <= 3; ++k)
			{
				const double weight = 4.0 - static_cast<double>(std::abs(k));
				const int idx = (m + k + periodMs) % periodMs;
				s += weight * phaseScore[static_cast<size_t>(idx)];
			}
			smooth[static_cast<size_t>(m)] = s;
			if (s > bestVal)
			{
				bestVal = s;
				bestMs = m;
			}
		}

		// Walk back from strongest onset peak to start of attack (typically 5-15 ms).
		int attackMs = bestMs;
		if (bestVal > 0.0)
		{
			const double thresh = bestVal * 0.25;
			for (int step = 1; step <= 18; ++step)
			{
				const int prev = (bestMs - step + periodMs) % periodMs;
				if (smooth[static_cast<size_t>(prev)] <= thresh)
				{
					attackMs = prev;
					break;
				}
				attackMs = prev;
			}
		}

		// Frame center accounts for FFT window latency; keep offset in [0, beatPeriod).
		double offsetSecs = static_cast<double>(attackMs) / 1000.0;
		offsetSecs = std::fmod(offsetSecs, beatPeriod);
		if (offsetSecs < 0.0)
			offsetSecs += beatPeriod;

		// Estimate bar downbeat (beat 1 of 4) from energy modulation every 4 beats.
		double barEnergy[4] = { 0.0, 0.0, 0.0, 0.0 };
		const int totalBeats = static_cast<int>((numFrames * frameSecs - offsetSecs) / beatPeriod);
		for (int b = 0; b < totalBeats; ++b)
		{
			const double beatTime = offsetSecs + b * beatPeriod;
			const int startF = std::max(0, static_cast<int>(std::floor((beatTime - 0.02) * curves.envRate)));
			const int endF   = std::min(numFrames - 1, static_cast<int>(std::ceil((beatTime + 0.12) * curves.envRate)));
			double e = 0.0;
			for (int f = startF; f <= endF; ++f)
				e += curves.lowEnergy[static_cast<size_t>(f)] + 0.25 * curves.fullEnergy[static_cast<size_t>(f)];
			barEnergy[b & 3] += e;
		}

		int bestBarPhase = 0;
		double topE = barEnergy[0];
		double secondE = 0.0;
		for (int p = 1; p < 4; ++p)
		{
			if (barEnergy[p] > topE)
			{
				secondE = topE;
				topE = barEnergy[p];
				bestBarPhase = p;
			}
			else if (barEnergy[p] > secondE)
			{
				secondE = barEnergy[p];
			}
		}

		outUncertain = (topE <= 1e-12) || ((topE - secondE) / topE < 0.08);
		outDownbeatOffset = std::fmod(offsetSecs + bestBarPhase * beatPeriod, 4.0 * beatPeriod);
		return offsetSecs;
	}
} // namespace

//==============================================================================
// Read BPM from metadata via TagLib
//==============================================================================

double BpmDetector::readBpmFromMetadata(const juce::String& filePath)
{
#if JUCE_WINDOWS
	TagLib::FileRef fileRef(filePath.toWideCharPointer());
#else
	TagLib::FileRef fileRef(filePath.toRawUTF8());
#endif
	if (fileRef.isNull() || fileRef.tag() == nullptr)
		return 0.0;

	TagLib::PropertyMap props = fileRef.tag()->properties();
	if (props.contains("BPM"))
	{
		TagLib::StringList bpmList = props["BPM"];
		if (!bpmList.isEmpty())
		{
			juce::String bpmStr(bpmList.front().toCString());
			double bpm = bpmStr.getDoubleValue();
			if (isPlausibleBpm(bpm))
				return bpm;
		}
	}
	return 0.0;
}

//==============================================================================
// Single-pass analysis from mono buffer
//==============================================================================

BpmResult BpmDetector::analyzeSamples(const float* monoSamples, int numSamples, double sampleRate)
{
	BpmResult result;
	if (monoSamples == nullptr || numSamples <= 0 || sampleRate <= 0.0)
		return result;

	const double durationSecs = static_cast<double>(numSamples) / sampleRate;
	if (durationSecs < kMinTrackSecs)
		return result;

	// Downsample to ~11025 Hz using boxcar anti-aliasing average.
	const double ratio = sampleRate / kTargetRate;
	const int outLen = std::max(0, static_cast<int>(std::floor(static_cast<double>(numSamples) / ratio)));
	std::vector<float> downsampled;
	downsampled.reserve(static_cast<size_t>(outLen));

	double pos = 0.0;
	for (int i = 0; i < outLen; ++i)
	{
		const int start = static_cast<int>(pos);
		const int end   = std::min(numSamples, std::max(start + 1, static_cast<int>(pos + ratio)));
		double sum = 0.0;
		for (int s = start; s < end; ++s)
			sum += monoSamples[s];
		downsampled.push_back(static_cast<float>(sum / static_cast<double>(end - start)));
		pos += ratio;
	}

	const double actualRate = (ratio >= 1.0) ? (sampleRate / ratio) : sampleRate;
	OnsetCurves curves = computeOnsetCurves(downsampled, actualRate);
	if (curves.combined.size() < 64 || curves.rms < kSilenceRms)
		return result;

	double acfPeakRatio = 0.0;
	auto acfCandidates = findAcfCandidates(curves.combined, curves.envRate, acfPeakRatio);
	if (acfCandidates.empty())
		return result;

	// Reject clearly non-periodic audio (speech, pink/white noise).
	if (acfPeakRatio < 1.8)
		return result;

	// Refine the top ACF candidates and keep the best-scoring grid alignment.
	double bestBpm = 0.0;
	double bestScore = 0.0;
	double bestWeighted = 0.0;

	for (const auto& cand : acfCandidates)
	{
		double rawScore = 0.0;
		const double refined = refineTempo(curves.combined, curves.envRate, cand.bpm, rawScore);
		const double weighted = rawScore * tempoPrior(refined);
		if (weighted > bestWeighted)
		{
			bestWeighted = weighted;
			bestScore = rawScore;
			bestBpm = refined;
		}
	}

	if (bestBpm <= 0.0 || bestScore < 2.2)
		return result;

	// Compare half, same, and double tempo by the same folded-grid score.
	struct OctaveCandidate { double bpm; double rawScore; double weighted; };
	std::vector<OctaveCandidate> octaves;
	const double multipliers[3] = { 0.5, 1.0, 2.0 };
	for (double m : multipliers)
	{
		const double c = bestBpm * m;
		if (c < 55.0 || c > 210.0)
			continue;
		const double s = scoreTempoFolded(curves.combined, curves.envRate, c);
		// Slight boost for 90-180 BPM range.
		double w = s * tempoPrior(c);
		// Mild penalty if doubling gives virtually identical score (avoids turning 87 into 174
		// on sparse beats) while still letting true 174 BPM win when every beat is strong.
		if (m == 2.0 && c > 165.0)
			w *= 0.99;
		octaves.push_back({ c, s, w });
	}

	std::sort(octaves.begin(), octaves.end(), [](const OctaveCandidate& a, const OctaveCandidate& b) {
		return a.weighted > b.weighted;
	});

	double finalBpm = octaves[0].bpm;
	double altBpm = (octaves.size() > 1) ? octaves[1].bpm : 0.0;

	// Snap to integer if within 0.03 BPM.
	auto snapBpm = [](double b) {
		if (b <= 0.0) return 0.0;
		const double nearestInt = std::round(b);
		if (std::abs(b - nearestInt) <= 0.03)
			return nearestInt;
		return std::round(b * 100.0) / 100.0;
	};

	finalBpm = snapBpm(finalBpm);
	altBpm   = snapBpm(altBpm);

	// Calibrated confidence from grid peak-to-mean ratio and ACF periodicity.
	const double foldConf = juce::jlimit(0.0, 1.0, (octaves[0].rawScore - 1.8) / 8.0);
	const double acfConf  = juce::jlimit(0.0, 1.0, (acfPeakRatio - 1.5) / 6.0);
	double confidence = 0.65 * foldConf + 0.35 * acfConf;

	// Penalise confidence slightly if an octave alternative scored very closely.
	if (octaves.size() > 1 && octaves[0].weighted > 0.0)
	{
		const double margin = (octaves[0].weighted - octaves[1].weighted) / octaves[0].weighted;
		if (margin < 0.05)
			confidence *= 0.85;
	}
	confidence = juce::jlimit(0.0, 0.99, confidence);

	// Detect first beat offset & bar downbeat estimate.
	double downbeatOffset = 0.0;
	bool downbeatUncertain = true;
	const double offsetSecs = detectFirstBeatOffset(curves, finalBpm, downbeatOffset, downbeatUncertain);

	result.bpm                = finalBpm;
	result.altBpm             = altBpm;
	result.confidence         = confidence;
	result.gridOffsetSecs     = offsetSecs;
	result.downbeatOffsetSecs = downbeatOffset;
	result.downbeatUncertain  = downbeatUncertain;
	return result;
}

//==============================================================================
// Single-pass analysis from AudioFormatReader (streaming in chunks)
//==============================================================================

BpmResult BpmDetector::analyze(juce::AudioFormatReader* reader)
{
	BpmResult result;
	if (reader == nullptr)
		return result;

	const juce::int64 totalSamples = reader->lengthInSamples;
	const double sampleRate        = reader->sampleRate;
	const int numChannels          = static_cast<int>(reader->numChannels);

	if (sampleRate <= 0.0 || numChannels <= 0)
		return result;

	const double durationSecs = static_cast<double>(totalSamples) / sampleRate;
	if (durationSecs < kMinTrackSecs)
		return result;

	// Stream the entire track in chunks, mixing to mono and downsampling directly
	// to ~11 kHz so peak memory stays small (~13 MB for a 5-minute track).
	const double ratio = std::max(1.0, sampleRate / kTargetRate);
	const double actualRate = sampleRate / ratio;
	const int outEstimate = static_cast<int>(std::ceil(static_cast<double>(totalSamples) / ratio));

	std::vector<float> downsampled;
	downsampled.reserve(static_cast<size_t>(outEstimate));

	constexpr int kChunkFrames = 32768;
	juce::AudioBuffer<float> chunk(numChannels, kChunkFrames);

	juce::int64 readPos = 0;
	double carryPos = 0.0;
	double accum = 0.0;
	int accumCount = 0;
	const float invCh = 1.0f / static_cast<float>(numChannels);

	while (readPos < totalSamples)
	{
		const int toRead = static_cast<int>(std::min<juce::int64>(kChunkFrames, totalSamples - readPos));
		reader->read(&chunk, 0, toRead, readPos, true, true);

		for (int i = 0; i < toRead; ++i)
		{
			float mono = 0.0f;
			for (int ch = 0; ch < numChannels; ++ch)
				mono += chunk.getSample(ch, i);
			mono *= invCh;

			accum += mono;
			accumCount += 1;
			carryPos += 1.0;

			if (carryPos >= ratio)
			{
				downsampled.push_back(static_cast<float>(accum / static_cast<double>(accumCount)));
				accum = 0.0;
				accumCount = 0;
				carryPos -= ratio;
			}
		}
		readPos += toRead;
	}

	if (accumCount > 0)
		downsampled.push_back(static_cast<float>(accum / static_cast<double>(accumCount)));

	return analyzeSamples(downsampled.data(), static_cast<int>(downsampled.size()), actualRate);
}
