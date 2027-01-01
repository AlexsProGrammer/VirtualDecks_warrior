
#pragma once
#include <JuceHeader.h>
#include <atomic>

enum class FxParamFormat : int
{
	Number = 0,
	Percent,
	Milliseconds,
	Seconds,
	Beats,
	Hertz
};

/**
 * Parameter descriptor for an FxProcessor.
 *
 * Defines a single named, ranged parameter. Values are stored as a
 * std::atomic<double> so they can be updated from the UI thread (via the
 * AudioCommand FIFO drain on the audio thread, which writes here) and read
 * lock-free by the audio-thread process() implementation.
 */
struct FxParameter
{
	juce::String     name;          ///< UI label, e.g. "Time", "Feedback"
	juce::String     id;            ///< Stable identifier, e.g. "beat_division", "time_seconds"
	juce::String     unit;          ///< UI suffix, e.g. "ms", "%", "" (none)
	FxParamFormat    format = FxParamFormat::Number;
	double           minValue = 0.0;
	double           maxValue = 1.0;
	double           defaultValue = 0.0;
	std::atomic<double> value { 0.0 };

	FxParameter() = default;

	FxParameter(juce::String n, juce::String u, double mn, double mx, double dv,
	            FxParamFormat fmt = FxParamFormat::Number, juce::String paramId = {})
		: name(std::move(n)),
		  id(paramId.isNotEmpty() ? std::move(paramId) : name),
		  unit(std::move(u)),
		  format(fmt),
		  minValue(mn), maxValue(mx), defaultValue(dv), value(dv) {}

	// std::atomic<double> is non-copyable; provide explicit copy/move.
	FxParameter(const FxParameter& o)
		: name(o.name), id(o.id), unit(o.unit), format(o.format),
		  minValue(o.minValue), maxValue(o.maxValue),
		  defaultValue(o.defaultValue), value(o.value.load()) {}

	FxParameter& operator=(const FxParameter& o)
	{
		name = o.name; id = o.id; unit = o.unit; format = o.format;
		minValue = o.minValue; maxValue = o.maxValue;
		defaultValue = o.defaultValue;
		value.store(o.value.load());
		return *this;
	}

	bool isBeatDivision() const noexcept
	{
		return format == FxParamFormat::Beats || id == "beat_division";
	}

	static juce::String beatDivisionLabel(int code)
	{
		static const char* const labels[7] = { "1/16", "1/8", "1/4", "1/2", "1 BEAT", "2 BEAT", "4 BEAT" };
		const int safe = juce::jlimit(0, 6, code);
		return labels[safe];
	}

	juce::String formatValue(double v) const
	{
		switch (format)
		{
			case FxParamFormat::Percent:
				return juce::String((int) std::round(v * 100.0)) + "%";
			case FxParamFormat::Milliseconds:
				return juce::String((int) std::round(v)) + " ms";
			case FxParamFormat::Seconds:
				return juce::String(v, 2) + " s";
			case FxParamFormat::Beats:
				return beatDivisionLabel((int) std::round(v));
			case FxParamFormat::Hertz:
				return v >= 1000.0
					? juce::String(v / 1000.0, 2) + " kHz"
					: juce::String(v, 2) + " Hz";
			case FxParamFormat::Number:
			default:
				return juce::String(v, 2) + unit;
		}
	}

	double get() const noexcept { return value.load(std::memory_order_relaxed); }
	void   set(double v) noexcept
	{
		v = juce::jlimit(minValue, maxValue, v);
		value.store(v, std::memory_order_relaxed);
	}
	void resetToDefault() noexcept { value.store(defaultValue, std::memory_order_relaxed); }
};
