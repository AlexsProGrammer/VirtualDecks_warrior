
#pragma once
#include <JuceHeader.h>
#include <cmath>
#include "FxProcessor.h"

/*
 * Concrete FxProcessor implementations.
 *
 * Conventions:
 *   - Parameter 0 of every effect is the wet/dry mix in [0, 1].
 *   - Beat-synced effects expose a parameter with id "beat_division" and
 *     format FxParamFormat::Beats (0..6 -> 1/16..4 beats).
 *   - Time-in-seconds effects (VinylBrake, BackSpin) use id "time_seconds"
 *     and format FxParamFormat::Seconds so they are never confused with beat
 *     divisions.
 *   - No effect allocates, locks, or clears whole buffers in process() or
 *     onEngageChanged() (M8). Ring/delay buffers track validSamples instead.
 *
 * All public methods on this hierarchy are audio-thread safe once
 * prepareToPlay() has been called.
 */

namespace fx_detail
{
	/** Convert a beat-division code (0..6 -> 1/16..4 beats) to seconds at given BPM.
	    Returns 0 if BPM is invalid. */
	inline double beatDivisionToSeconds(int code, double bpm) noexcept
	{
		if (bpm <= 1.0) return 0.0;
		static constexpr double table[] = { 0.0625, 0.125, 0.25, 0.5, 1.0, 2.0, 4.0 };
		const int safe = juce::jlimit(0, 6, code);
		return table[safe] * 60.0 / bpm;
	}

	/** Linear interpolation. */
	inline float lerp(float a, float b, float t) noexcept { return a + (b - a) * t; }

	/** Logarithmic map from [0, 1] -> [minVal, maxVal] (both > 0). */
	inline float logMap(float norm, float minVal, float maxVal) noexcept
	{
		const float t = juce::jlimit(0.0f, 1.0f, norm);
		return minVal * std::pow(maxVal / minVal, t);
	}

	/** -60 dB linear amplitude threshold for tail silence detection. */
	constexpr float kTailSilenceThreshold = 0.001f;
}

//==============================================================================
// Echo / Delay (additive wet send + tail decay, no full buffer clears)
//==============================================================================

class EchoFxBase : public FxProcessor
{
public:
	EchoFxBase()
	{
		params.emplace_back("Wet",      "", 0.0, 1.0,  0.5,  FxParamFormat::Percent, "wet");
		params.emplace_back("Time",     "", 0.0, 6.0,  3.0,  FxParamFormat::Beats,   "beat_division"); // 1/2 beat default
		params.emplace_back("Feedback", "", 0.0, 0.95, 0.45, FxParamFormat::Percent, "feedback");
	}

	bool hasTail() const noexcept override { return true; }
	bool isTailSilent() const noexcept override { return tailing && tailPeak < fx_detail::kTailSilenceThreshold; }

	void prepareToPlay(int blockSize_, double sr) override
	{
		FxProcessor::prepareToPlay(blockSize_, sr);
		const int maxDelaySamples = (int) (sr * 4.0) + 4; // up to 4 s
		delayBuf.setSize(2, maxDelaySamples, false, true, true);
		writePos = 0;
		validSamples = 0;
		tailing = false;
		tailPeak = 0.0f;
	}

	void onEngageChanged(bool nowEngaged) override
	{
		if (nowEngaged)
		{
			if (! tailing)
			{
				// Fresh start: mark history invalid instead of clearing whole buffer (M8).
				writePos = 0;
				validSamples = 0;
				tailPeak = 0.0f;
			}
			tailing = false;
		}
		else
		{
			// Stop feeding new input; let delayed repeats decay out.
			tailing = true;
			tailPeak = 1.0f; // ensure at least one tail block runs
		}
	}

	void onParametersReset() override
	{
		writePos = 0;
		validSamples = 0;
		tailPeak = 0.0f;
	}

	void process(juce::AudioBuffer<float>& buffer) override
	{
		const int   numSamples = buffer.getNumSamples();
		const int   numCh      = juce::jmin(2, buffer.getNumChannels());
		const float wet        = (float) params[0].get();
		const float fb         = (float) params[2].get();
		const int   bufLen     = delayBuf.getNumSamples();
		if (bufLen <= 1 || numCh <= 0) return;

		double seconds = fx_detail::beatDivisionToSeconds((int) std::round(params[1].get()), getBpm());
		if (seconds <= 0.0) seconds = 0.25; // 250 ms fallback
		const int delaySamples = juce::jlimit(1, bufLen - 1, (int) (seconds * sampleRate));

		float blockPeak = 0.0f;
		const int baseWp = writePos;
		const int baseValid = validSamples;

		for (int ch = 0; ch < numCh; ++ch)
		{
			float* in   = buffer.getWritePointer(ch);
			float* dbuf = delayBuf.getWritePointer(ch);
			int    wp   = baseWp;
			int    val  = baseValid;

			for (int i = 0; i < numSamples; ++i)
			{
				float delayed = 0.0f;
				if (val >= delaySamples)
				{
					int rp = wp - delaySamples;
					if (rp < 0) rp += bufLen;
					delayed = dbuf[rp];
				}

				const float dry = in[i];
				const float feed = tailing ? 0.0f : dry;
				dbuf[wp] = feed + delayed * fb;

				// Additive send: keep dry at full level (no 6 dB drop at wet = 0.5).
				const float wetOut = delayed * wet;
				in[i] = dry + wetOut;

				const float absW = std::abs(wetOut);
				const float absD = std::abs(delayed);
				if (absW > blockPeak) blockPeak = absW;
				if (absD > blockPeak) blockPeak = absD;

				if (++wp >= bufLen) wp = 0;
				if (val < bufLen) ++val;
			}
		}

		writePos = (baseWp + numSamples) % bufLen;
		validSamples = juce::jmin(bufLen, baseValid + numSamples);
		tailPeak = juce::jmax(blockPeak, tailPeak * 0.9f);
	}

private:
	juce::AudioBuffer<float> delayBuf;
	int   writePos     = 0;
	int   validSamples = 0;
	bool  tailing      = false;
	float tailPeak     = 0.0f;
};

class PadEchoFx : public EchoFxBase
{
public:
	FxId getId() const noexcept override { return FxId::PadEcho; }
	juce::String getName() const override { return "Echo"; }
};

class BeatEchoFx : public EchoFxBase
{
public:
	FxId getId() const noexcept override { return FxId::BeatEcho; }
	juce::String getName() const override { return "Echo"; }
};

class BeatDelayFx : public EchoFxBase
{
public:
	BeatDelayFx() { params[2].defaultValue = 0.2; params[2].set(0.2); } // shorter feedback for "Delay"
	FxId getId() const noexcept override { return FxId::BeatDelay; }
	juce::String getName() const override { return "Delay"; }
};

//==============================================================================
// Reverb (level-matched + tail decay)
//==============================================================================

class ReverbFxBase : public FxProcessor
{
public:
	ReverbFxBase()
	{
		params.emplace_back("Wet",     "", 0.0, 1.0, 0.4, FxParamFormat::Percent, "wet");
		params.emplace_back("Size",    "", 0.0, 1.0, 0.6, FxParamFormat::Percent, "size");
		params.emplace_back("Damping", "", 0.0, 1.0, 0.5, FxParamFormat::Percent, "damping");
	}

	bool hasTail() const noexcept override { return true; }
	bool isTailSilent() const noexcept override { return tailing && tailPeak < fx_detail::kTailSilenceThreshold; }

	void prepareToPlay(int b, double sr) override
	{
		FxProcessor::prepareToPlay(b, sr);
		reverb.setSampleRate(sr);
		reverb.reset();
		const int maxBlock = juce::jmax(2048, b);
		wetBuf.setSize(2, maxBlock, false, true, true);
		tailing = false;
		tailPeak = 0.0f;
	}

	void onEngageChanged(bool nowEngaged) override
	{
		if (nowEngaged)
		{
			if (! tailing)
			{
				reverb.reset();
				tailPeak = 0.0f;
			}
			tailing = false;
		}
		else
		{
			tailing = true;
			tailPeak = 1.0f;
		}
	}

	void onParametersReset() override
	{
		reverb.reset();
		tailPeak = 0.0f;
	}

	void process(juce::AudioBuffer<float>& buffer) override
	{
		const int n  = buffer.getNumSamples();
		const int ch = juce::jmin(2, buffer.getNumChannels());
		if (n <= 0 || ch <= 0) return;

		// Scale reverb wet output so normal settings match dry level (~-3 dB trim).
		const float wetLevel = (float) params[0].get() * 0.35f;

		juce::Reverb::Parameters p;
		p.roomSize   = (float) params[1].get();
		p.damping    = (float) params[2].get();
		p.wetLevel   = wetLevel;
		p.dryLevel   = 0.0f; // wet-only buffer; we add onto dry below
		p.width      = 1.0f;
		p.freezeMode = 0.0f;
		reverb.setParameters(p);

		const int maxChunk = wetBuf.getNumSamples();
		float blockPeak = 0.0f;
		int offset = 0;

		while (offset < n)
		{
			const int chunk = juce::jmin(maxChunk, n - offset);
			for (int c = 0; c < ch; ++c)
			{
				if (tailing)
					wetBuf.clear(c, 0, chunk);
				else
					wetBuf.copyFrom(c, 0, buffer, c, offset, chunk);
			}

			if (ch >= 2)
				reverb.processStereo(wetBuf.getWritePointer(0), wetBuf.getWritePointer(1), chunk);
			else
				reverb.processMono(wetBuf.getWritePointer(0), chunk);

			for (int c = 0; c < ch; ++c)
			{
				float* dst = buffer.getWritePointer(c) + offset;
				const float* w = wetBuf.getReadPointer(c);
				for (int i = 0; i < chunk; ++i)
				{
					dst[i] += w[i];
					const float a = std::abs(w[i]);
					if (a > blockPeak) blockPeak = a;
				}
			}
			offset += chunk;
		}

		tailPeak = juce::jmax(blockPeak, tailPeak * 0.85f);
	}

private:
	juce::Reverb reverb;
	juce::AudioBuffer<float> wetBuf;
	bool  tailing  = false;
	float tailPeak = 0.0f;
};

class PadReverbFx  : public ReverbFxBase { public: FxId getId() const noexcept override { return FxId::PadReverb;  } juce::String getName() const override { return "Reverb"; } };
class BeatReverbFx : public ReverbFxBase { public: FxId getId() const noexcept override { return FxId::BeatReverb; } juce::String getName() const override { return "Reverb"; } };

//==============================================================================
// Filter (LP/HP morph: centre +-2% neutral, logarithmic scale, smoothed cutoff)
//==============================================================================

class BeatFilterFx : public FxProcessor
{
public:
	BeatFilterFx()
	{
		params.emplace_back("Wet",       "", 0.0, 1.0, 1.0, FxParamFormat::Percent, "wet");
		params.emplace_back("Cutoff",    "", 0.0, 1.0, 0.5, FxParamFormat::Percent, "cutoff"); // <0.48 LP, 0.48..0.52 neutral, >0.52 HP
		params.emplace_back("Resonance", "", 0.1, 4.0, 0.7, FxParamFormat::Number,  "resonance");
	}

	FxId getId() const noexcept override { return FxId::BeatFilter; }
	juce::String getName() const override { return "Filter"; }

	void prepareToPlay(int b, double sr) override
	{
		FxProcessor::prepareToPlay(b, sr);
		const int maxBlock = juce::jmax(2048, b);
		wetBuf.setSize(2, maxBlock, false, true, true);

		juce::dsp::ProcessSpec spec { sr, (juce::uint32) maxBlock, 2 };
		svf.prepare(spec);
		svf.reset();

		cutoffSmoothed.reset(sr, 0.015); // 15 ms smooth
		cutoffSmoothed.setCurrentAndTargetValue(20000.0f);
		lastIsHP = false;
	}

	void onEngageChanged(bool nowEngaged) override
	{
		if (nowEngaged) svf.reset();
	}

	void onParametersReset() override
	{
		svf.reset();
		cutoffSmoothed.setCurrentAndTargetValue(20000.0f);
	}

	void process(juce::AudioBuffer<float>& buffer) override
	{
		const float c   = (float) params[1].get(); // 0..1
		const float res = (float) params[2].get();
		const float wet = (float) params[0].get();

		// Centre +-2% is neutral: pass signal unchanged.
		if (std::abs(c - 0.5f) <= 0.02f || wet <= 0.0f)
			return;

		const bool isHP = (c > 0.5f);
		float targetCutoff = 20000.0f;
		if (isHP)
		{
			// 0.52 -> 20 Hz, 1.0 -> 8 kHz (logarithmic)
			const float norm = (c - 0.52f) / 0.48f;
			targetCutoff = fx_detail::logMap(norm, 20.0f, 8000.0f);
		}
		else
		{
			// 0.48 -> 20 kHz, 0.0 -> 80 Hz (logarithmic)
			const float norm = c / 0.48f;
			targetCutoff = fx_detail::logMap(norm, 80.0f, 20000.0f);
		}

		using Mode = juce::dsp::StateVariableTPTFilterType;
		if (isHP != lastIsHP)
		{
			svf.setType(isHP ? Mode::highpass : Mode::lowpass);
			svf.reset();
			cutoffSmoothed.setCurrentAndTargetValue(targetCutoff);
			lastIsHP = isHP;
		}
		else
		{
			svf.setType(isHP ? Mode::highpass : Mode::lowpass);
			cutoffSmoothed.setTargetValue(targetCutoff);
		}

		svf.setResonance(res);

		const int n  = buffer.getNumSamples();
		const int ch = juce::jmin(2, buffer.getNumChannels());
		const int maxChunk = wetBuf.getNumSamples();
		int offset = 0;

		while (offset < n)
		{
			const int chunk = juce::jmin(maxChunk, n - offset);
			for (int k = 0; k < chunk; ++k)
			{
				const float freq = cutoffSmoothed.getNextValue();
				svf.setCutoffFrequency(freq);
				for (int chIdx = 0; chIdx < ch; ++chIdx)
				{
					const float dry = buffer.getSample(chIdx, offset + k);
					const float filtered = svf.processSample(chIdx, dry);
					buffer.setSample(chIdx, offset + k, dry * (1.0f - wet) + filtered * wet);
				}
			}
			offset += chunk;
		}
	}

private:
	juce::dsp::StateVariableTPTFilter<float> svf;
	juce::AudioBuffer<float> wetBuf;
	juce::SmoothedValue<float, juce::ValueSmoothingTypes::Multiplicative> cutoffSmoothed;
	bool lastIsHP = false;
};

//==============================================================================
// Flanger (LFO-modulated short delay, no full buffer clears)
//==============================================================================

class FlangerFxBase : public FxProcessor
{
public:
	FlangerFxBase()
	{
		params.emplace_back("Wet",      "",   0.0,  1.0, 0.5, FxParamFormat::Percent, "wet");
		params.emplace_back("Rate",     "Hz", 0.05, 5.0, 0.3, FxParamFormat::Hertz,   "rate");
		params.emplace_back("Depth",    "",   0.0,  1.0, 0.5, FxParamFormat::Percent, "depth");
		params.emplace_back("Feedback", "",   0.0,  0.9, 0.3, FxParamFormat::Percent, "feedback");
	}

	void prepareToPlay(int b, double sr) override
	{
		FxProcessor::prepareToPlay(b, sr);
		const int maxDelay = (int) (sr * 0.012) + 4; // up to 12 ms
		delayBuf.setSize(2, maxDelay, false, true, true);
		writePos = 0;
		validSamples = 0;
		lfoPhase = 0.0;
	}

	void onEngageChanged(bool nowEngaged) override
	{
		if (nowEngaged)
		{
			writePos = 0;
			validSamples = 0;
			lfoPhase = 0.0;
		}
	}

	void onParametersReset() override
	{
		writePos = 0;
		validSamples = 0;
		lfoPhase = 0.0;
	}

	void process(juce::AudioBuffer<float>& buffer) override
	{
		const int n   = buffer.getNumSamples();
		const int ch  = juce::jmin(2, buffer.getNumChannels());
		const float wet   = (float) params[0].get();
		const double rate = params[1].get();
		const float depth = (float) params[2].get();
		const float fb    = (float) params[3].get();

		const int   bufLen = delayBuf.getNumSamples();
		if (bufLen <= 2) return;
		const float maxDel = (float) (bufLen - 2);
		const float minDel = 1.0f;
		const double phaseInc = juce::MathConstants<double>::twoPi * rate / sampleRate;

		for (int i = 0; i < n; ++i)
		{
			const float lfo = 0.5f + 0.5f * std::sin((float) lfoPhase);
			const float delaySamples = minDel + (maxDel - minDel) * (depth * lfo);

			for (int c = 0; c < ch; ++c)
			{
				float* in   = buffer.getWritePointer(c);
				float* dbuf = delayBuf.getWritePointer(c);
				const float dry = in[i];

				float delayed = 0.0f;
				if ((float) validSamples >= delaySamples)
				{
					float rp = (float) writePos - delaySamples;
					while (rp < 0.0f) rp += (float) bufLen;
					const int   rpi  = (int) rp;
					const float frac = rp - (float) rpi;
					const int   rp2  = (rpi + 1) % bufLen;
					delayed = fx_detail::lerp(dbuf[rpi], dbuf[rp2], frac);
				}

				dbuf[writePos] = dry + delayed * fb;
				in[i]          = dry * (1.0f - wet) + delayed * wet;
			}

			if (++writePos >= bufLen) writePos = 0;
			if (validSamples < bufLen) ++validSamples;
			lfoPhase += phaseInc;
			if (lfoPhase > juce::MathConstants<double>::twoPi) lfoPhase -= juce::MathConstants<double>::twoPi;
		}
	}

private:
	juce::AudioBuffer<float> delayBuf;
	int    writePos     = 0;
	int    validSamples = 0;
	double lfoPhase     = 0.0;
};

class PadFlangerFx  : public FlangerFxBase { public: FxId getId() const noexcept override { return FxId::PadFlanger;  } juce::String getName() const override { return "Flanger"; } };
class BeatFlangerFx : public FlangerFxBase { public: FxId getId() const noexcept override { return FxId::BeatFlanger; } juce::String getName() const override { return "Flanger"; } };

//==============================================================================
// Phaser (juce::dsp::Phaser)
//==============================================================================

class BeatPhaserFx : public FxProcessor
{
public:
	BeatPhaserFx()
	{
		params.emplace_back("Wet",      "",   0.0,   1.0,  0.5, FxParamFormat::Percent, "wet");
		params.emplace_back("Rate",     "Hz", 0.05,  5.0,  0.5, FxParamFormat::Hertz,   "rate");
		params.emplace_back("Depth",    "",   0.0,   1.0,  0.5, FxParamFormat::Percent, "depth");
		params.emplace_back("Feedback", "",  -0.95,  0.95, 0.0, FxParamFormat::Percent, "feedback");
	}

	FxId getId() const noexcept override { return FxId::BeatPhaser; }
	juce::String getName() const override { return "Phaser"; }

	void prepareToPlay(int b, double sr) override
	{
		FxProcessor::prepareToPlay(b, sr);
		juce::dsp::ProcessSpec spec { sr, (juce::uint32) juce::jmax(2048, b), 2 };
		phaser.prepare(spec);
		phaser.reset();
	}

	void onEngageChanged(bool nowEngaged) override { if (nowEngaged) phaser.reset(); }
	void onParametersReset() override { phaser.reset(); }

	void process(juce::AudioBuffer<float>& buffer) override
	{
		phaser.setRate     ((float) params[1].get());
		phaser.setDepth    ((float) params[2].get());
		phaser.setFeedback ((float) params[3].get());
		phaser.setMix      ((float) params[0].get());
		phaser.setCentreFrequency(1300.0f);

		juce::dsp::AudioBlock<float> block (buffer);
		juce::dsp::ProcessContextReplacing<float> ctx (block);
		phaser.process(ctx);
	}

private:
	juce::dsp::Phaser<float> phaser;
};

//==============================================================================
// Roll (capture N beats on engage, loop them)
//==============================================================================

class RollFxBase : public FxProcessor
{
public:
	RollFxBase()
	{
		params.emplace_back("Wet",  "", 0.0, 1.0, 1.0, FxParamFormat::Percent, "wet");
		params.emplace_back("Time", "", 0.0, 6.0, 2.0, FxParamFormat::Beats,   "beat_division");
	}

	void prepareToPlay(int b, double sr) override
	{
		FxProcessor::prepareToPlay(b, sr);
		const int maxLen = (int) (sr * 4.0) + 4;
		captureBuf.setSize(2, maxLen, false, true, true);
		captureLen = 0;
		readPos    = 0;
		armed      = true;
	}

	void onEngageChanged(bool nowEngaged) override
	{
		armed = nowEngaged;
		readPos = 0;
		captureLen = 0;
	}

	void onParametersReset() override
	{
		readPos = 0;
		captureLen = 0;
	}

	void process(juce::AudioBuffer<float>& buffer) override
	{
		const int n  = buffer.getNumSamples();
		const int ch = juce::jmin(2, buffer.getNumChannels());
		const float wet = (float) params[0].get();

		double seconds = fx_detail::beatDivisionToSeconds((int) std::round(params[1].get()), getBpm());
		if (seconds <= 0.0) seconds = 0.5;
		const int targetLen = juce::jlimit(64, captureBuf.getNumSamples(), (int) (seconds * sampleRate));

		if (armed && captureLen < targetLen)
		{
			const int toCapture = juce::jmin(n, targetLen - captureLen);
			for (int c = 0; c < ch; ++c)
				captureBuf.copyFrom(c, captureLen, buffer, c, 0, toCapture);
			captureLen += toCapture;
			if (captureLen >= targetLen) armed = false;

			if (captureLen < targetLen) return;
		}

		if (captureLen <= 0) return;

		for (int i = 0; i < n; ++i)
		{
			for (int c = 0; c < ch; ++c)
			{
				float* in = buffer.getWritePointer(c);
				const float* cap = captureBuf.getReadPointer(c);
				const float dry = in[i];
				const float wetSamp = cap[readPos];
				in[i] = dry * (1.0f - wet) + wetSamp * wet;
			}
			if (++readPos >= captureLen) readPos = 0;
		}
	}

private:
	juce::AudioBuffer<float> captureBuf;
	int  captureLen = 0;
	int  readPos    = 0;
	bool armed      = false;
};

class PadRollFx  : public RollFxBase { public: FxId getId() const noexcept override { return FxId::PadRoll;  } juce::String getName() const override { return "Roll"; } };
class BeatRollFx : public RollFxBase { public: FxId getId() const noexcept override { return FxId::BeatRoll; } juce::String getName() const override { return "Roll"; } };

//==============================================================================
// Vinyl Brake (fade out as speed -> 0, spin up in ~150 ms on release)
//==============================================================================

class VinylBrakeFxBase : public FxProcessor
{
public:
	VinylBrakeFxBase()
	{
		params.emplace_back("Wet",  "",  0.0, 1.0, 1.0, FxParamFormat::Percent, "wet");
		params.emplace_back("Time", "s", 0.1, 4.0, 1.0, FxParamFormat::Seconds, "time_seconds");
	}

	bool needsHistory() const noexcept override { return true; }

	void setSharedHistory(const juce::AudioBuffer<float>* history,
	                      int wp,
	                      int valid) noexcept override
	{
		sharedHistory = history;
		sharedWritePos = wp;
		sharedValid = valid;
	}

	void prepareToPlay(int b, double sr) override
	{
		FxProcessor::prepareToPlay(b, sr);
		brakePos = 0.0;
		rate = 1.0f;
		brakeDec = 0.0f;
		spinUpInc = (float) (1.0 / (0.150 * sr)); // ~150 ms spin-up
		ramping = false;
	}

	void onEngageChanged(bool nowEngaged) override
	{
		if (nowEngaged)
		{
			const int hLen = sharedHistory != nullptr ? sharedHistory->getNumSamples() : 0;
			brakePos = hLen > 0 ? (double) ((sharedWritePos - 1 + hLen) % hLen) : 0.0;
			rate = 1.0f;
			const double brakeSecs = juce::jmax(0.05, params[1].get());
			brakeDec = (float) (1.0 / (brakeSecs * sampleRate));
			ramping = true;
		}
		else
		{
			ramping = false;
		}
	}

	void onParametersReset() override
	{
		rate = 1.0f;
		ramping = false;
	}

	void process(juce::AudioBuffer<float>& buffer) override
	{
		const int n  = buffer.getNumSamples();
		const int ch = juce::jmin(2, buffer.getNumChannels());
		const float wet = (float) params[0].get();

		if (sharedHistory == nullptr || sharedHistory->getNumSamples() <= 2)
			return;

		const int len = sharedHistory->getNumSamples();
		const int maxCh = juce::jmin(ch, sharedHistory->getNumChannels());

		for (int i = 0; i < n; ++i)
		{
			// Fade out smoothly as speed approaches zero to avoid DC offset / click.
			const float stopFade = juce::jlimit(0.0f, 1.0f, rate / 0.1f);

			const double floorPos = std::floor(brakePos);
			int rpi = ((int) floorPos) % len;
			if (rpi < 0) rpi += len;
			const int rp2 = (rpi + 1) % len;
			const float frac = (float) (brakePos - floorPos);

			for (int c = 0; c < maxCh; ++c)
			{
				float* dry = buffer.getWritePointer(c);
				const float* cap = sharedHistory->getReadPointer(c);
				const float wetSamp = fx_detail::lerp(cap[rpi], cap[rp2], frac) * stopFade;
				dry[i] = dry[i] * (1.0f - wet) + wetSamp * wet;
			}

			brakePos += rate;
			if (brakePos >= (double) len) brakePos -= (double) len;

			if (ramping)
			{
				rate -= brakeDec;
				if (rate <= 0.0f) rate = 0.0f;
			}
			else
			{
				// Spin up smoothly over ~150 ms after release.
				rate += spinUpInc;
				if (rate > 1.0f) rate = 1.0f;
			}
		}
	}

protected:
	const juce::AudioBuffer<float>* sharedHistory = nullptr;
	int    sharedWritePos = 0;
	int    sharedValid    = 0;
	double brakePos       = 0.0;
	float  rate           = 1.0f;
	float  brakeDec       = 0.0f;
	float  spinUpInc      = 0.0f;
	bool   ramping        = false;
};

class PadVinylBrakeFx     : public VinylBrakeFxBase { public: FxId getId() const noexcept override { return FxId::PadVinylBrake;     } juce::String getName() const override { return "V.Brake"; } };
class ReleaseVinylBrakeFx : public VinylBrakeFxBase { public: FxId getId() const noexcept override { return FxId::ReleaseVinylBrake; } juce::String getName() const override { return "V.Brake"; } };

//==============================================================================
// Back Spin (shared 8 s history, exact interpolation, fixed deceleration,
//            short forward-to-reverse transition)
//==============================================================================

class ReleaseBackSpinFx : public FxProcessor
{
public:
	ReleaseBackSpinFx()
	{
		params.emplace_back("Wet",  "",  0.0, 1.0, 1.0, FxParamFormat::Percent, "wet");
		params.emplace_back("Time", "s", 0.2, 4.0, 1.5, FxParamFormat::Seconds, "time_seconds");
		params.emplace_back("Spin", "",  1.0, 8.0, 4.0, FxParamFormat::Number,  "spin");
	}

	FxId getId() const noexcept override { return FxId::ReleaseBackSpin; }
	juce::String getName() const override { return "BackSpin"; }
	bool needsHistory() const noexcept override { return true; }

	void setSharedHistory(const juce::AudioBuffer<float>* history,
	                      int wp,
	                      int valid) noexcept override
	{
		sharedHistory = history;
		sharedWritePos = wp;
		sharedValid = valid;
	}

	void prepareToPlay(int b, double sr) override
	{
		FxProcessor::prepareToPlay(b, sr);
		readPos = 0.0;
		speed = 0.0f;
		targetSpeed = 4.0f;
		fixedDecrement = 0.0f;
		transitionSamples = juce::jmax(1, (int) (0.010 * sr)); // 10 ms fwd->rev transition
		transitionElapsed = 0;
		samplesWalkedBack = 0.0;
	}

	void onEngageChanged(bool nowEngaged) override
	{
		if (nowEngaged)
		{
			const int hLen = sharedHistory != nullptr ? sharedHistory->getNumSamples() : 0;
			readPos = hLen > 0 ? (double) ((sharedWritePos - 1 + hLen) % hLen) : 0.0;
			targetSpeed = (float) params[2].get();
			const double spinSecs = juce::jmax(0.05, params[1].get());
			// Fixed per-sample deceleration so the spin actually stops cleanly.
			fixedDecrement = (float) (targetSpeed / (spinSecs * sampleRate));
			speed = -1.0f; // starts moving slightly forward, transitions to +targetSpeed reverse
			transitionElapsed = 0;
			samplesWalkedBack = 0.0;
		}
	}

	void onParametersReset() override
	{
		speed = 0.0f;
		transitionElapsed = 0;
		samplesWalkedBack = 0.0;
	}

	void process(juce::AudioBuffer<float>& buffer) override
	{
		if (sharedHistory == nullptr || sharedHistory->getNumSamples() <= 2 || sharedValid <= 1)
			return;

		const int n     = buffer.getNumSamples();
		const int ch    = juce::jmin(2, buffer.getNumChannels());
		const int maxCh = juce::jmin(ch, sharedHistory->getNumChannels());
		const int len   = sharedHistory->getNumSamples();
		const float wet = (float) params[0].get();

		for (int i = 0; i < n; ++i)
		{
			// Short forward-to-reverse transition during first 10 ms.
			float currentReverseSpeed = speed;
			if (transitionElapsed < transitionSamples)
			{
				const float t = (float) transitionElapsed / (float) transitionSamples;
				// Smoothly sweep from -1.0 (forward) through 0 to +targetSpeed (reverse).
				currentReverseSpeed = fx_detail::lerp(-1.0f, targetSpeed, t);
				++transitionElapsed;
				if (transitionElapsed >= transitionSamples)
					speed = targetSpeed;
			}
			else
			{
				speed -= fixedDecrement;
				if (speed < 0.0f) speed = 0.0f;
				currentReverseSpeed = speed;
			}

			// Fade out once reverse speed approaches 0 or runs out of valid history.
			const bool hasHistory = (samplesWalkedBack < (double) (sharedValid - 2));
			const float env = hasHistory
				? juce::jlimit(0.0f, 1.0f, std::abs(currentReverseSpeed) / 0.1f)
				: 0.0f;

			// Exact linear interpolation with the next sample (floor + 1).
			const double floorPos = std::floor(readPos);
			int rpi = ((int) floorPos) % len;
			if (rpi < 0) rpi += len;
			const int rp2 = (rpi + 1) % len;
			const float frac = (float) (readPos - floorPos);

			for (int c = 0; c < maxCh; ++c)
			{
				float* dry = buffer.getWritePointer(c);
				const float* cap = sharedHistory->getReadPointer(c);
				const float wetSamp = fx_detail::lerp(cap[rpi], cap[rp2], frac) * env;
				dry[i] = dry[i] * (1.0f - wet) + wetSamp * wet;
			}

			readPos -= (double) currentReverseSpeed;
			while (readPos < 0.0) readPos += (double) len;
			while (readPos >= (double) len) readPos -= (double) len;
			samplesWalkedBack += (double) currentReverseSpeed;
			if (samplesWalkedBack < 0.0) samplesWalkedBack = 0.0;
		}
	}

private:
	const juce::AudioBuffer<float>* sharedHistory = nullptr;
	int    sharedWritePos    = 0;
	int    sharedValid       = 0;
	double readPos           = 0.0;
	float  speed             = 0.0f;
	float  targetSpeed       = 4.0f;
	float  fixedDecrement    = 0.0f;
	int    transitionSamples = 441;
	int    transitionElapsed = 0;
	double samplesWalkedBack = 0.0;
};

//==============================================================================
// R.Echo (Record/Reverse Echo) - higher-feedback echo variant
//==============================================================================

class PadRecordEchoFx : public EchoFxBase
{
public:
	PadRecordEchoFx()
	{
		params[0].defaultValue = 0.4; params[0].set(0.4);
		params[2].defaultValue = 0.6; params[2].set(0.6);
	}
	FxId getId() const noexcept override { return FxId::PadRecordEcho; }
	juce::String getName() const override { return "R.Echo"; }
};

class ReleaseRecordEchoFx : public EchoFxBase
{
public:
	ReleaseRecordEchoFx()
	{
		params[0].defaultValue = 0.35; params[0].set(0.35);
		params[2].defaultValue = 0.7;  params[2].set(0.7);
	}
	FxId getId() const noexcept override { return FxId::ReleaseRecordEcho; }
	juce::String getName() const override { return "R.Echo"; }
};

//==============================================================================
// Stub effects (unavailable - hidden in UI, IDs preserved for settings)
//==============================================================================

class StubFx : public FxProcessor
{
public:
	StubFx(FxId id_, juce::String displayName)
		: id(id_), displayName(std::move(displayName))
	{
		params.emplace_back("Wet",     "", 0.0, 1.0, 0.5, FxParamFormat::Percent, "wet");
		params.emplace_back("Param 1", "", 0.0, 1.0, 0.5);
		params.emplace_back("Param 2", "", 0.0, 1.0, 0.5);
	}
	FxId getId() const noexcept override { return id; }
	juce::String getName() const override { return displayName; }
	bool isAvailable() const noexcept override { return false; }
	void process(juce::AudioBuffer<float>&) override { /* identity */ }

private:
	FxId         id;
	juce::String displayName;
};
