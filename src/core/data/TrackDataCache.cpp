#include "TrackDataCache.h"
#include "BackgroundJobs.h"
#include "SafeFileWriter.h"
#include "../analysis/WaveformBandAnalyzer.h"

#include <cmath>

//==============================================================================

namespace
{
	bool isHexChar(juce::juce_wchar c) noexcept
	{
		return (c >= '0' && c <= '9')
		    || (c >= 'a' && c <= 'f')
		    || (c >= 'A' && c <= 'F');
	}

	double finiteOr(double v, double fallback) noexcept
	{
		return std::isfinite(v) ? v : fallback;
	}

	float finiteOrFloat(float v, float fallback) noexcept
	{
		return std::isfinite(v) ? v : fallback;
	}
} // namespace

//==============================================================================

bool TrackDataCache::isValidHash(const juce::String& fileHash)
{
	juce::String hex = fileHash;
	if (hex.startsWith("a2-"))
		hex = hex.substring(3);

	const int len = hex.length();
	if (len < 1 || len > 16)
		return false;

	for (int i = 0; i < len; ++i)
		if (! isHexChar(hex[i]))
			return false;

	return true;
}

bool TrackDataCache::migrateFromLegacyHash(const juce::String& newHash,
                                           const juce::String& legacyHash)
{
	if (! isValidHash(newHash) || ! isValidHash(legacyHash) || newHash == legacyHash)
		return false;

	const juce::File newJson = getCacheFile(newHash);
	const juce::File oldJson = getCacheFile(legacyHash);
	bool migrated = false;

	if (! newJson.existsAsFile() && oldJson.existsAsFile())
	{
		if (oldJson.copyFileTo(newJson))
			migrated = true;
	}

	const juce::File newBands = getBandsFile(newHash);
	const juce::File oldBands = getBandsFile(legacyHash);
	if (! newBands.existsAsFile() && oldBands.existsAsFile())
	{
		if (oldBands.copyFileTo(newBands))
			migrated = true;
	}

	return migrated;
}

//==============================================================================

/**
 * Implementation of load method for TrackDataCache
 *
 * Reads a JSON file from ~/.otodecks/trackdata/<fileHash>.json
 * and populates a TrackData struct. Returns defaults if the file
 * does not exist or cannot be parsed.
 */
TrackData TrackDataCache::load(const juce::String& fileHash)
{
	TrackData data;

	const juce::File file = getCacheFile(fileHash);
	if (file == juce::File() || ! file.existsAsFile())
		return data;

	const juce::String content = file.loadFileAsString();
	const juce::var parsed = juce::JSON::parse(content);

	if (parsed.isObject())
	{
		if (parsed.hasProperty("analysisVersion"))
			data.analysisVersion = static_cast<int>(parsed["analysisVersion"]);
		if (parsed.hasProperty("detectedBpm"))
		{
			const double bpm = finiteOr(static_cast<double>(parsed["detectedBpm"]), 0.0);
			data.detectedBpm = isPlausibleBpm(bpm) ? bpm : 0.0;
		}
		if (parsed.hasProperty("confidence"))
			data.confidence = juce::jlimit(0.0, 1.0, finiteOr(static_cast<double>(parsed["confidence"]), 0.0));

		// Legacy beatGrid fields
		juce::var bg = parsed["beatGrid"];
		if (bg.isObject())
		{
			if (bg.hasProperty("bpm"))
			{
				const double bpm = finiteOr(static_cast<double>(bg["bpm"]), 0.0);
				data.beatGrid.bpm = isPlausibleBpm(bpm) ? bpm : 0.0;
			}
			if (bg.hasProperty("gridOffsetSecs"))
				data.beatGrid.gridOffsetSecs = finiteOr(static_cast<double>(bg["gridOffsetSecs"]), 0.0);
			if (bg.hasProperty("isManualBpm"))
				data.beatGrid.isManualBpm = static_cast<bool>(bg["isManualBpm"]);
			if (bg.hasProperty("isManualOffset"))
				data.beatGrid.isManualOffset = static_cast<bool>(bg["isManualOffset"]);
		}

		// Plan 08 (H20): separated detected/manual objects with legacy migration.
		juce::var detVar = parsed["detected"];
		if (detVar.isObject())
		{
			if (detVar.hasProperty("bpm"))
			{
				const double bpm = finiteOr(static_cast<double>(detVar["bpm"]), 0.0);
				data.detected.bpm = isPlausibleBpm(bpm) ? bpm : 0.0;
			}
			if (detVar.hasProperty("offsetSecs"))
				data.detected.offsetSecs = finiteOr(static_cast<double>(detVar["offsetSecs"]), 0.0);
			if (detVar.hasProperty("altBpm"))
			{
				const double alt = finiteOr(static_cast<double>(detVar["altBpm"]), 0.0);
				data.detected.altBpm = isPlausibleBpm(alt) ? alt : 0.0;
			}
			if (detVar.hasProperty("confidence"))
				data.detected.confidence = juce::jlimit(0.0, 1.0, finiteOr(static_cast<double>(detVar["confidence"]), 0.0));
			if (detVar.hasProperty("version"))
				data.detected.version = static_cast<int>(detVar["version"]);
			if (detVar.hasProperty("downbeatUncertain"))
				data.detected.downbeatUncertain = static_cast<bool>(detVar["downbeatUncertain"]);
		}
		else
		{
			data.detected.bpm        = data.detectedBpm;
			data.detected.offsetSecs = data.beatGrid.isManualOffset ? 0.0 : data.beatGrid.gridOffsetSecs;
			data.detected.confidence = data.confidence;
			data.detected.version    = data.analysisVersion;
		}

		juce::var manVar = parsed["manual"];
		if (manVar.isObject())
		{
			if (manVar.hasProperty("bpm"))
			{
				const double bpm = finiteOr(static_cast<double>(manVar["bpm"]), 0.0);
				if (isPlausibleBpm(bpm))
				{
					data.manual.hasBpm = true;
					data.manual.bpm    = bpm;
				}
			}
			if (manVar.hasProperty("offsetSecs"))
			{
				const double offs = finiteOr(static_cast<double>(manVar["offsetSecs"]), std::numeric_limits<double>::quiet_NaN());
				if (std::isfinite(offs))
				{
					data.manual.hasOffset  = true;
					data.manual.offsetSecs = offs;
				}
			}
		}
		else
		{
			// Migrate old files: preserve manual flags as manual overrides.
			if (data.beatGrid.isManualBpm && isPlausibleBpm(data.beatGrid.bpm))
			{
				data.manual.hasBpm = true;
				data.manual.bpm    = data.beatGrid.bpm;
			}
			if (data.beatGrid.isManualOffset)
			{
				data.manual.hasOffset  = true;
				data.manual.offsetSecs = data.beatGrid.gridOffsetSecs;
			}
		}

		data.resolveEffectiveBeatGrid();

		// Validate hot cues (positions in [0, 1], hue in [0, 1], no NaN).
		juce::var hotCuesVar = parsed["hotCues"];
		if (hotCuesVar.isArray())
		{
			auto& array = *hotCuesVar.getArray();
			const int maxItems = juce::jmin((int)array.size(), 6);
			for (int i = 0; i < maxItems; ++i)
			{
				if (array[i].isObject())
				{
					auto* obj = array[i].getDynamicObject();
					if (obj != nullptr)
					{
						if (obj->hasProperty("relativePos"))
						{
							const double pos = finiteOr(static_cast<double>(obj->getProperty("relativePos")), -1.0);
							data.hotCues[i].relativePos = (pos >= 0.0 && pos <= 1.0) ? pos : -1.0;
						}
						if (obj->hasProperty("hue"))
						{
							const float hue = finiteOrFloat(static_cast<float>(obj->getProperty("hue")), 0.0f);
							data.hotCues[i].hue = juce::jlimit(0.0f, 1.0f, hue);
						}
					}
				}
			}
		}

		// Validate loop bounds: both in [0, 1] and loopOut > loopIn.
		if (parsed.hasProperty("loopInRelative"))
			data.loopInRelative = finiteOr(static_cast<double>(parsed["loopInRelative"]), -1.0);
		if (parsed.hasProperty("loopOutRelative"))
			data.loopOutRelative = finiteOr(static_cast<double>(parsed["loopOutRelative"]), -1.0);
		if (parsed.hasProperty("loopActive"))
			data.loopActive = static_cast<bool>(parsed["loopActive"]);

		if (! (data.loopInRelative >= 0.0 && data.loopInRelative <= 1.0
		    && data.loopOutRelative >= 0.0 && data.loopOutRelative <= 1.0
		    && data.loopOutRelative > data.loopInRelative))
		{
			data.loopInRelative  = -1.0;
			data.loopOutRelative = -1.0;
			data.loopActive      = false;
		}

		if (parsed.hasProperty("cuePointRelative"))
		{
			const double cueRel = finiteOr(static_cast<double>(parsed["cuePointRelative"]), -1.0);
			data.cuePointRelative = (cueRel >= 0.0 && cueRel <= 1.0) ? cueRel : -1.0;
		}
		if (parsed.hasProperty("trimDb"))
		{
			const double trim = finiteOr(static_cast<double>(parsed["trimDb"]), 0.0);
			data.trimDb = juce::jlimit(-12.0, 12.0, trim);
		}
	}

	return data;
}

/**
 * Implementation of save method for TrackDataCache
 *
 * Writes a TrackData as a JSON file to ~/.otodecks/trackdata/<fileHash>.json
 * using SafeFileWriter (temporary file + verification + .bak backup).
 */
void TrackDataCache::save(const juce::String& fileHash, const TrackData& data)
{
	const juce::File file = getCacheFile(fileHash);
	if (file == juce::File())
		return;

	TrackData resolved = data;
	resolved.resolveEffectiveBeatGrid();

	auto* gridObj = new juce::DynamicObject();
	gridObj->setProperty("bpm", resolved.beatGrid.bpm);
	gridObj->setProperty("gridOffsetSecs", resolved.beatGrid.gridOffsetSecs);
	gridObj->setProperty("isManualBpm", resolved.beatGrid.isManualBpm);
	gridObj->setProperty("isManualOffset", resolved.beatGrid.isManualOffset);
	gridObj->setProperty("downbeatUncertain", resolved.beatGrid.downbeatUncertain);

	auto* detObj = new juce::DynamicObject();
	detObj->setProperty("bpm", resolved.detected.bpm);
	detObj->setProperty("offsetSecs", resolved.detected.offsetSecs);
	detObj->setProperty("altBpm", resolved.detected.altBpm);
	detObj->setProperty("confidence", resolved.detected.confidence);
	detObj->setProperty("version", resolved.detected.version);
	detObj->setProperty("downbeatUncertain", resolved.detected.downbeatUncertain);

	auto* obj = new juce::DynamicObject();
	obj->setProperty("formatVersion", TrackData::kFormatVersion);
	obj->setProperty("analysisVersion", resolved.detected.version);
	obj->setProperty("detectedBpm", resolved.detected.bpm);
	obj->setProperty("confidence", resolved.detected.confidence);
	obj->setProperty("detected", juce::var(detObj));
	if (resolved.manual.hasAny())
	{
		auto* manObj = new juce::DynamicObject();
		if (resolved.manual.hasBpm)
			manObj->setProperty("bpm", resolved.manual.bpm);
		if (resolved.manual.hasOffset)
			manObj->setProperty("offsetSecs", resolved.manual.offsetSecs);
		obj->setProperty("manual", juce::var(manObj));
	}
	obj->setProperty("beatGrid", juce::var(gridObj));

	juce::Array<juce::var> hotCueArray;
	hotCueArray.ensureStorageAllocated(6);
	for (int i = 0; i < 6; ++i)
	{
		auto* cueObj = new juce::DynamicObject();
		cueObj->setProperty("relativePos", data.hotCues[i].relativePos);
		cueObj->setProperty("hue", data.hotCues[i].hue);
		hotCueArray.add(juce::var(cueObj));
	}
	obj->setProperty("hotCues", juce::var(hotCueArray));
	obj->setProperty("loopInRelative", data.loopInRelative);
	obj->setProperty("loopOutRelative", data.loopOutRelative);
	obj->setProperty("loopActive", data.loopActive);
	obj->setProperty("cuePointRelative", data.cuePointRelative);
	obj->setProperty("trimDb", data.trimDb);

	const juce::var jsonVar(obj);
	const juce::String jsonString = juce::JSON::toString(jsonVar);
	SafeFileWriter::writeFileSafely(file, jsonString);
}

/**
 * Implementation of exists method for TrackDataCache
 */
bool TrackDataCache::exists(const juce::String& fileHash)
{
	const juce::File file = getCacheFile(fileHash);
	return file != juce::File() && file.existsAsFile();
}

/**
 * Returns the directory where track data cache files are stored.
 */
juce::File TrackDataCache::getCacheDirectory()
{
	return juce::File::getSpecialLocation(juce::File::userHomeDirectory)
		.getChildFile(".otodecks")
		.getChildFile("trackdata");
}

/**
 * Returns the file for a specific track's cached data, or empty File if invalid.
 */
juce::File TrackDataCache::getCacheFile(const juce::String& fileHash)
{
	if (! isValidHash(fileHash))
		return {};
	return getCacheDirectory().getChildFile(fileHash + ".json");
}

/**
 * Returns the file for a specific track's cached waveform band data, or empty File if invalid.
 */
juce::File TrackDataCache::getBandsFile(const juce::String& fileHash)
{
	if (! isValidHash(fileHash))
		return {};
	return getCacheDirectory().getChildFile(fileHash + ".bands");
}

//==============================================================================

void TrackDataCache::loadAsync(const juce::String& fileHash,
                               std::function<void(TrackData)> onLoaded)
{
	if (! onLoaded || ! isValidHash(fileHash))
		return;

	BackgroundJobs::instance().trackDataPool().addJob([hash = fileHash, cb = std::move(onLoaded)]() mutable {
		TrackData data = TrackDataCache::load(hash);
		juce::MessageManager::callAsync([cb = std::move(cb), data = std::move(data)]() mutable {
			cb(std::move(data));
		});
	});
}

void TrackDataCache::updateAsync(const juce::String& fileHash,
                                 std::function<void(TrackData&)> mutator)
{
	if (! mutator || ! isValidHash(fileHash))
		return;

	BackgroundJobs::instance().trackDataPool().addJob([hash = fileHash, mut = std::move(mutator)]() mutable {
		TrackData data = TrackDataCache::load(hash);
		mut(data);
		TrackDataCache::save(hash, data);
	});
}

//==============================================================================
// Waveform data v2 - binary on-disk format:
//   [4 bytes] magic 'B','N','D','2' (old 'BND1' files are ignored & replaced)
//   [8 bytes] double durationSeconds
//   [4 bytes] uint32 numLevels (3)
//   For each level:
//     [8 bytes] double framesPerSecond
//     [4 bytes] uint32 frameCount
//     [4*N    ] BandFrame { low, mid, high, amp } as raw uint8 quadruplets
//==============================================================================

namespace {
	constexpr char kBandMagic0 = 'B';
	constexpr char kBandMagic1 = 'N';
	constexpr char kBandMagic2 = 'D';
	constexpr char kBandMagic3 = '2';
	constexpr int  kMaxFramesPerLevel = 500000;
}

std::shared_ptr<const WaveformData>
TrackDataCache::loadBands(const juce::String& fileHash)
{
	const juce::File file = getBandsFile(fileHash);
	if (file == juce::File() || ! file.existsAsFile())
		return nullptr;

	juce::FileInputStream in(file);
	if (! in.openedOk())
		return nullptr;

	char magic[4] = {};
	if (in.read(magic, 4) != 4
	    || magic[0] != kBandMagic0 || magic[1] != kBandMagic1
	    || magic[2] != kBandMagic2 || magic[3] != kBandMagic3)
		return nullptr;

	auto data = std::make_shared<WaveformData>();
	data->durationSeconds = in.readDouble();
	if (! std::isfinite(data->durationSeconds) || data->durationSeconds <= 0.0)
		return nullptr;

	const int numLevels = (int) in.readInt();
	if (numLevels != (int) data->levels.size())
		return nullptr;

	for (int l = 0; l < numLevels; ++l)
	{
		auto& lvl = data->levels[(size_t) l];
		lvl.framesPerSecond = in.readDouble();
		const int frameCount = (int) in.readInt();
		if (! std::isfinite(lvl.framesPerSecond) || lvl.framesPerSecond <= 0.0
		    || frameCount < 0 || frameCount > kMaxFramesPerLevel)
			return nullptr;

		if (frameCount > 0)
		{
			lvl.frames.resize((size_t) frameCount);
			const int bytesExpected = frameCount * (int) sizeof(BandFrame);
			const int bytesRead = in.read(lvl.frames.data(), bytesExpected);
			if (bytesRead != bytesExpected)
				return nullptr;
		}
	}

	data->isComplete    = true;
	data->filledSeconds = data->durationSeconds;
	if (data->empty())
		return nullptr;

	return std::shared_ptr<const WaveformData>(std::move(data));
}

void TrackDataCache::saveBands(const juce::String& fileHash,
                               const WaveformData& data)
{
	if (data.empty() || data.durationSeconds <= 0.0)
		return;

	const juce::File file = getBandsFile(fileHash);
	if (file == juce::File())
		return;

	size_t totalBytes = 4 + 8 + 4;
	for (const auto& lvl : data.levels)
		totalBytes += 8 + 4 + lvl.frames.size() * sizeof(BandFrame);

	juce::MemoryBlock buf;
	buf.ensureSize(totalBytes);
	juce::MemoryOutputStream out(buf, false);
	out.writeByte(kBandMagic0);
	out.writeByte(kBandMagic1);
	out.writeByte(kBandMagic2);
	out.writeByte(kBandMagic3);
	out.writeDouble(data.durationSeconds);
	out.writeInt(static_cast<int>(data.levels.size()));
	for (const auto& lvl : data.levels)
	{
		out.writeDouble(lvl.framesPerSecond);
		out.writeInt(static_cast<int>(lvl.frames.size()));
		if (! lvl.frames.empty())
			out.write(lvl.frames.data(), lvl.frames.size() * sizeof(BandFrame));
	}
	out.flush();

	SafeFileWriter::writeFileSafely(file, buf.getData(), buf.getSize());
}
