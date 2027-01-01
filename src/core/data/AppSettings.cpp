#include <JuceHeader.h>
#include "AppSettings.h"
#include "SafeFileWriter.h"

namespace
{
	static constexpr const char* kHeadphoneStateTag          = "HeadphoneDeviceState";
	static constexpr const char* kMasterStateTag             = "MasterDeviceState";
	static constexpr const char* kMasterGainAttr             = "masterGain";
	static constexpr const char* kHeadphoneGainAttr          = "headphoneGain";
	static constexpr const char* kCrossfaderCurveAttr        = "crossfaderCurve";
	static constexpr const char* kStartAtFirstHotCueAttr     = "startAtFirstHotCue";
	static constexpr const char* kCueMasterMixAttr           = "cueMasterMix";
	static constexpr const char* kMuteMasterOnCuePreviewAttr = "muteMasterOnCuePreview";
	static constexpr const char* kUseOutputs34Attr           = "useOutputs34ForHeadphones";
	static constexpr const char* kLockPlayingDeckAttr        = "lockPlayingDeck";
	static constexpr const char* kOverviewClickJumpsAttr     = "overviewClickJumpsWhilePlaying";
	static constexpr const char* kLibrarySortColumnAttr      = "librarySortColumn";
	static constexpr const char* kLibrarySortForwardsAttr    = "librarySortForwards";
	static constexpr const char* kLibrarySearchScopeAllAttr  = "librarySearchScopeAll";

	/**
	 * In-memory cached copy of ~/.otodecks/AppSettings.xml (Plan 10, M11/M12).
	 * Read once on first access, mutated in memory, and flushed safely to disk
	 * 500 ms after the last change (and immediately on shutdown).
	 */
	class SettingsStore : private juce::Timer
	{
	public:
		static SettingsStore& instance()
		{
			static SettingsStore store;
			return store;
		}

		~SettingsStore() override
		{
			stopTimer();
			flushNow();
		}

		void ensureLoadedLocked()
		{
			if (loaded)
				return;
			loaded = true;

			const juce::File f = AppSettings::getSettingsFile();
			if (f.existsAsFile())
				root = juce::XmlDocument::parse(f);
			if (root == nullptr)
				root = std::make_unique<juce::XmlElement>("OtoDecksSettings");
		}

		juce::CriticalSection& getLock() { return lock; }

		juce::XmlElement& rootLocked()
		{
			ensureLoadedLocked();
			return *root;
		}

		void markDirtyAndScheduleSave()
		{
			{
				juce::ScopedLock sl(lock);
				dirty = true;
			}
			// Timer must be started on the message thread.
			if (auto* mm = juce::MessageManager::getInstanceWithoutCreating())
			{
				if (mm->isThisTheMessageThread())
				{
					startTimer(500);
				}
				else
				{
					juce::MessageManager::callAsync([this]() {
						startTimer(500);
					});
				}
			}
		}

		void flushNow()
		{
			juce::String xmlText;
			juce::File target;
			{
				juce::ScopedLock sl(lock);
				if (! dirty || root == nullptr)
					return;
				xmlText = root->toString(juce::XmlElement::TextFormat{});
				target = AppSettings::getSettingsFile();
				dirty = false;
			}
			SafeFileWriter::writeFileSafely(target, xmlText);
		}

	private:
		SettingsStore() = default;

		void timerCallback() override
		{
			stopTimer();
			flushNow();
		}

		juce::CriticalSection lock;
		std::unique_ptr<juce::XmlElement> root;
		bool loaded = false;
		bool dirty  = false;
	};
} // namespace

juce::File AppSettings::getSettingsFile()
{
	return juce::File::getSpecialLocation(juce::File::userHomeDirectory)
	           .getChildFile(".otodecks/AppSettings.xml");
}

void AppSettings::flushPendingSave()
{
	SettingsStore::instance().flushNow();
}

std::unique_ptr<juce::XmlElement> AppSettings::loadHeadphoneDeviceState()
{
	auto& store = SettingsStore::instance();
	juce::ScopedLock sl(store.getLock());
	auto& root = store.rootLocked();
	if (auto* wrapper = root.getChildByName(kHeadphoneStateTag))
	{
		if (auto* inner = wrapper->getFirstChildElement())
			return std::make_unique<juce::XmlElement>(*inner);
		return std::make_unique<juce::XmlElement>(*wrapper);
	}
	return nullptr;
}

void AppSettings::saveHeadphoneDeviceState(const juce::XmlElement* state)
{
	auto& store = SettingsStore::instance();
	{
		juce::ScopedLock sl(store.getLock());
		auto& root = store.rootLocked();
		root.deleteAllChildElementsWithTagName(kHeadphoneStateTag);
		if (state != nullptr)
		{
			auto* wrapper = new juce::XmlElement(kHeadphoneStateTag);
			wrapper->addChildElement(new juce::XmlElement(*state));
			root.addChildElement(wrapper);
		}
	}
	store.markDirtyAndScheduleSave();
}

std::unique_ptr<juce::XmlElement> AppSettings::loadMasterDeviceState()
{
	auto& store = SettingsStore::instance();
	juce::ScopedLock sl(store.getLock());
	auto& root = store.rootLocked();
	if (auto* wrapper = root.getChildByName(kMasterStateTag))
	{
		if (auto* inner = wrapper->getFirstChildElement())
			return std::make_unique<juce::XmlElement>(*inner);
		return std::make_unique<juce::XmlElement>(*wrapper);
	}
	return nullptr;
}

void AppSettings::saveMasterDeviceState(const juce::XmlElement* state)
{
	auto& store = SettingsStore::instance();
	{
		juce::ScopedLock sl(store.getLock());
		auto& root = store.rootLocked();
		root.deleteAllChildElementsWithTagName(kMasterStateTag);
		if (state != nullptr)
		{
			auto* wrapper = new juce::XmlElement(kMasterStateTag);
			wrapper->addChildElement(new juce::XmlElement(*state));
			root.addChildElement(wrapper);
		}
	}
	store.markDirtyAndScheduleSave();
}

bool AppSettings::loadStartAtFirstHotCue()
{
	auto& store = SettingsStore::instance();
	juce::ScopedLock sl(store.getLock());
	return store.rootLocked().getBoolAttribute(kStartAtFirstHotCueAttr, false);
}

void AppSettings::saveStartAtFirstHotCue(bool value)
{
	auto& store = SettingsStore::instance();
	{
		juce::ScopedLock sl(store.getLock());
		store.rootLocked().setAttribute(kStartAtFirstHotCueAttr, value);
	}
	store.markDirtyAndScheduleSave();
}

juce::String AppSettings::loadMidiDeviceId()
{
	auto& store = SettingsStore::instance();
	juce::ScopedLock sl(store.getLock());
	return store.rootLocked().getStringAttribute("midiDeviceId", {});
}

void AppSettings::saveMidiDeviceId(const juce::String& deviceId)
{
	auto& store = SettingsStore::instance();
	{
		juce::ScopedLock sl(store.getLock());
		store.rootLocked().setAttribute("midiDeviceId", deviceId);
	}
	store.markDirtyAndScheduleSave();
}

juce::String AppSettings::loadMidiDeviceName()
{
	auto& store = SettingsStore::instance();
	juce::ScopedLock sl(store.getLock());
	return store.rootLocked().getStringAttribute("midiDeviceName", {});
}

void AppSettings::saveMidiDeviceName(const juce::String& deviceName)
{
	auto& store = SettingsStore::instance();
	{
		juce::ScopedLock sl(store.getLock());
		store.rootLocked().setAttribute("midiDeviceName", deviceName);
	}
	store.markDirtyAndScheduleSave();
}

juce::String AppSettings::loadMidiOutputDeviceId()
{
	auto& store = SettingsStore::instance();
	juce::ScopedLock sl(store.getLock());
	return store.rootLocked().getStringAttribute("midiOutputDeviceId", {});
}

void AppSettings::saveMidiOutputDeviceId(const juce::String& deviceId)
{
	auto& store = SettingsStore::instance();
	{
		juce::ScopedLock sl(store.getLock());
		store.rootLocked().setAttribute("midiOutputDeviceId", deviceId);
	}
	store.markDirtyAndScheduleSave();
}

juce::String AppSettings::loadMidiOutputDeviceName()
{
	auto& store = SettingsStore::instance();
	juce::ScopedLock sl(store.getLock());
	return store.rootLocked().getStringAttribute("midiOutputDeviceName", {});
}

void AppSettings::saveMidiOutputDeviceName(const juce::String& deviceName)
{
	auto& store = SettingsStore::instance();
	{
		juce::ScopedLock sl(store.getLock());
		store.rootLocked().setAttribute("midiOutputDeviceName", deviceName);
	}
	store.markDirtyAndScheduleSave();
}

float AppSettings::loadMasterGain()
{
	auto& store = SettingsStore::instance();
	juce::ScopedLock sl(store.getLock());
	auto& root = store.rootLocked();
	if (root.hasAttribute(kMasterGainAttr))
		return juce::jlimit(0.0f, 1.0f, static_cast<float>(root.getDoubleAttribute(kMasterGainAttr, 1.0)));
	return 1.0f;
}

void AppSettings::saveMasterGain(float gain)
{
	auto& store = SettingsStore::instance();
	{
		juce::ScopedLock sl(store.getLock());
		store.rootLocked().setAttribute(kMasterGainAttr, static_cast<double>(juce::jlimit(0.0f, 1.0f, gain)));
	}
	store.markDirtyAndScheduleSave();
}

float AppSettings::loadHeadphoneGain()
{
	auto& store = SettingsStore::instance();
	juce::ScopedLock sl(store.getLock());
	auto& root = store.rootLocked();
	if (root.hasAttribute(kHeadphoneGainAttr))
		return juce::jlimit(0.0f, 1.0f, static_cast<float>(root.getDoubleAttribute(kHeadphoneGainAttr, 1.0)));
	return 1.0f;
}

void AppSettings::saveHeadphoneGain(float gain)
{
	auto& store = SettingsStore::instance();
	{
		juce::ScopedLock sl(store.getLock());
		store.rootLocked().setAttribute(kHeadphoneGainAttr, static_cast<double>(juce::jlimit(0.0f, 1.0f, gain)));
	}
	store.markDirtyAndScheduleSave();
}

int AppSettings::loadCrossfaderCurve()
{
	auto& store = SettingsStore::instance();
	juce::ScopedLock sl(store.getLock());
	return juce::jlimit(0, 2, store.rootLocked().getIntAttribute(kCrossfaderCurveAttr, 0));
}

void AppSettings::saveCrossfaderCurve(int curveIndex)
{
	auto& store = SettingsStore::instance();
	{
		juce::ScopedLock sl(store.getLock());
		store.rootLocked().setAttribute(kCrossfaderCurveAttr, juce::jlimit(0, 2, curveIndex));
	}
	store.markDirtyAndScheduleSave();
}

float AppSettings::loadCueMasterMix()
{
	auto& store = SettingsStore::instance();
	juce::ScopedLock sl(store.getLock());
	auto& root = store.rootLocked();
	if (root.hasAttribute(kCueMasterMixAttr))
		return juce::jlimit(0.0f, 1.0f, static_cast<float>(root.getDoubleAttribute(kCueMasterMixAttr, 0.0)));
	return 0.0f;
}

void AppSettings::saveCueMasterMix(float mix)
{
	auto& store = SettingsStore::instance();
	{
		juce::ScopedLock sl(store.getLock());
		store.rootLocked().setAttribute(kCueMasterMixAttr, static_cast<double>(juce::jlimit(0.0f, 1.0f, mix)));
	}
	store.markDirtyAndScheduleSave();
}

bool AppSettings::loadMuteMasterOnCuePreview()
{
	auto& store = SettingsStore::instance();
	juce::ScopedLock sl(store.getLock());
	return store.rootLocked().getBoolAttribute(kMuteMasterOnCuePreviewAttr, true);
}

void AppSettings::saveMuteMasterOnCuePreview(bool mute)
{
	auto& store = SettingsStore::instance();
	{
		juce::ScopedLock sl(store.getLock());
		store.rootLocked().setAttribute(kMuteMasterOnCuePreviewAttr, mute);
	}
	store.markDirtyAndScheduleSave();
}

bool AppSettings::loadUseOutputs34ForHeadphones()
{
	auto& store = SettingsStore::instance();
	juce::ScopedLock sl(store.getLock());
	return store.rootLocked().getBoolAttribute(kUseOutputs34Attr, false);
}

void AppSettings::saveUseOutputs34ForHeadphones(bool use)
{
	auto& store = SettingsStore::instance();
	{
		juce::ScopedLock sl(store.getLock());
		store.rootLocked().setAttribute(kUseOutputs34Attr, use);
	}
	store.markDirtyAndScheduleSave();
}

// ── Plan 11 settings ──────────────────────────────────────────────────────────

bool AppSettings::loadLockPlayingDeck()
{
	auto& store = SettingsStore::instance();
	juce::ScopedLock sl(store.getLock());
	return store.rootLocked().getBoolAttribute(kLockPlayingDeckAttr, true);
}

void AppSettings::saveLockPlayingDeck(bool lock)
{
	auto& store = SettingsStore::instance();
	{
		juce::ScopedLock sl(store.getLock());
		store.rootLocked().setAttribute(kLockPlayingDeckAttr, lock);
	}
	store.markDirtyAndScheduleSave();
}

bool AppSettings::loadOverviewClickJumpsWhilePlaying()
{
	auto& store = SettingsStore::instance();
	juce::ScopedLock sl(store.getLock());
	return store.rootLocked().getBoolAttribute(kOverviewClickJumpsAttr, false);
}

void AppSettings::saveOverviewClickJumpsWhilePlaying(bool jump)
{
	auto& store = SettingsStore::instance();
	{
		juce::ScopedLock sl(store.getLock());
		store.rootLocked().setAttribute(kOverviewClickJumpsAttr, jump);
	}
	store.markDirtyAndScheduleSave();
}

int AppSettings::loadLibrarySortColumn()
{
	auto& store = SettingsStore::instance();
	juce::ScopedLock sl(store.getLock());
	return store.rootLocked().getIntAttribute(kLibrarySortColumnAttr, 0);
}

void AppSettings::saveLibrarySortColumn(int columnId)
{
	auto& store = SettingsStore::instance();
	{
		juce::ScopedLock sl(store.getLock());
		store.rootLocked().setAttribute(kLibrarySortColumnAttr, columnId);
	}
	store.markDirtyAndScheduleSave();
}

bool AppSettings::loadLibrarySortForwards()
{
	auto& store = SettingsStore::instance();
	juce::ScopedLock sl(store.getLock());
	return store.rootLocked().getBoolAttribute(kLibrarySortForwardsAttr, true);
}

void AppSettings::saveLibrarySortForwards(bool forwards)
{
	auto& store = SettingsStore::instance();
	{
		juce::ScopedLock sl(store.getLock());
		store.rootLocked().setAttribute(kLibrarySortForwardsAttr, forwards);
	}
	store.markDirtyAndScheduleSave();
}

bool AppSettings::loadLibrarySearchScopeAll()
{
	auto& store = SettingsStore::instance();
	juce::ScopedLock sl(store.getLock());
	return store.rootLocked().getBoolAttribute(kLibrarySearchScopeAllAttr, false);
}

void AppSettings::saveLibrarySearchScopeAll(bool searchAll)
{
	auto& store = SettingsStore::instance();
	{
		juce::ScopedLock sl(store.getLock());
		store.rootLocked().setAttribute(kLibrarySearchScopeAllAttr, searchAll);
	}
	store.markDirtyAndScheduleSave();
}

void AppSettings::saveQueueState(int deckIndex,
                                 const juce::StringArray& trackIdentities,
                                 const juce::StringArray& trackUrls,
                                 const juce::StringArray& trackTitles,
                                 const juce::Array<double>& trackLengths,
                                 const juce::StringArray& trackHashes,
                                 const juce::Array<double>& trackBpms)
{
	const juce::String tag = "DeckQueue" + juce::String(deckIndex);
	auto& store = SettingsStore::instance();
	{
		juce::ScopedLock sl(store.getLock());
		auto& root = store.rootLocked();
		root.deleteAllChildElementsWithTagName(tag);
		const int n = trackUrls.size();
		if (n > 0)
		{
			auto* q = new juce::XmlElement(tag);
			for (int i = 0; i < n; ++i)
			{
				auto* item = new juce::XmlElement("Item");
				item->setAttribute("id", i < trackIdentities.size() ? trackIdentities[i] : juce::String());
				item->setAttribute("url", trackUrls[i]);
				item->setAttribute("title", i < trackTitles.size() ? trackTitles[i] : juce::String());
				item->setAttribute("length", i < trackLengths.size() ? trackLengths[i] : 0.0);
				item->setAttribute("hash", i < trackHashes.size() ? trackHashes[i] : juce::String());
				item->setAttribute("bpm", i < trackBpms.size() ? trackBpms[i] : 0.0);
				q->addChildElement(item);
			}
			root.addChildElement(q);
		}
	}
	store.markDirtyAndScheduleSave();
}

int AppSettings::loadQueueState(int deckIndex,
                                juce::StringArray& trackIdentities,
                                juce::StringArray& trackUrls,
                                juce::StringArray& trackTitles,
                                juce::Array<double>& trackLengths,
                                juce::StringArray& trackHashes,
                                juce::Array<double>& trackBpms)
{
	trackIdentities.clear();
	trackUrls.clear();
	trackTitles.clear();
	trackLengths.clear();
	trackHashes.clear();
	trackBpms.clear();

	const juce::String tag = "DeckQueue" + juce::String(deckIndex);
	auto& store = SettingsStore::instance();
	juce::ScopedLock sl(store.getLock());
	auto& root = store.rootLocked();
	auto* q = root.getChildByName(tag);
	if (q == nullptr)
		return 0;

	int count = 0;
	for (auto* item : q->getChildIterator())
	{
		if (! item->hasTagName("Item"))
			continue;
		const auto url = item->getStringAttribute("url");
		if (url.isEmpty())
			continue;
		trackIdentities.add(item->getStringAttribute("id"));
		trackUrls.add(url);
		trackTitles.add(item->getStringAttribute("title"));
		trackLengths.add(item->getDoubleAttribute("length", 0.0));
		trackHashes.add(item->getStringAttribute("hash"));
		trackBpms.add(item->getDoubleAttribute("bpm", 0.0));
		++count;
	}
	return count;
}

// ── Plan 13 settings ──────────────────────────────────────────────────────────

namespace
{
	int sanitiseTempoRangePercent(int percent) noexcept
	{
		if (percent <= 6)  return 6;
		if (percent <= 10) return 10;
		if (percent <= 16) return 16;
		return 50;
	}
}

int AppSettings::loadTempoRangePercent(int deckIndex)
{
	const juce::String attr = "deck" + juce::String(deckIndex) + "TempoRangePercent";
	auto& store = SettingsStore::instance();
	juce::ScopedLock sl(store.getLock());
	return sanitiseTempoRangePercent(store.rootLocked().getIntAttribute(attr, 10));
}

void AppSettings::saveTempoRangePercent(int deckIndex, int percent)
{
	const juce::String attr = "deck" + juce::String(deckIndex) + "TempoRangePercent";
	auto& store = SettingsStore::instance();
	{
		juce::ScopedLock sl(store.getLock());
		store.rootLocked().setAttribute(attr, sanitiseTempoRangePercent(percent));
	}
	store.markDirtyAndScheduleSave();
}

bool AppSettings::loadTempoFaderInverted()
{
	auto& store = SettingsStore::instance();
	juce::ScopedLock sl(store.getLock());
	return store.rootLocked().getBoolAttribute("tempoFaderInverted", true);
}

void AppSettings::saveTempoFaderInverted(bool inverted)
{
	auto& store = SettingsStore::instance();
	{
		juce::ScopedLock sl(store.getLock());
		store.rootLocked().setAttribute("tempoFaderInverted", inverted);
	}
	store.markDirtyAndScheduleSave();
}

int AppSettings::loadInterfaceScalePercent()
{
	auto& store = SettingsStore::instance();
	juce::ScopedLock sl(store.getLock());
	return juce::jlimit(80, 150, store.rootLocked().getIntAttribute("interfaceScalePercent", 100));
}

void AppSettings::saveInterfaceScalePercent(int percent)
{
	auto& store = SettingsStore::instance();
	{
		juce::ScopedLock sl(store.getLock());
		store.rootLocked().setAttribute("interfaceScalePercent", juce::jlimit(80, 150, percent));
	}
	store.markDirtyAndScheduleSave();
}

int AppSettings::loadDeckActiveTab(int deckIndex)
{
	const juce::String attr = "deck" + juce::String(deckIndex) + "ActiveTab";
	auto& store = SettingsStore::instance();
	juce::ScopedLock sl(store.getLock());
	return juce::jlimit(0, 2, store.rootLocked().getIntAttribute(attr, 0));
}

void AppSettings::saveDeckActiveTab(int deckIndex, int tabIndex)
{
	const juce::String attr = "deck" + juce::String(deckIndex) + "ActiveTab";
	auto& store = SettingsStore::instance();
	{
		juce::ScopedLock sl(store.getLock());
		store.rootLocked().setAttribute(attr, juce::jlimit(0, 2, tabIndex));
	}
	store.markDirtyAndScheduleSave();
}

bool AppSettings::loadDeckShowRemainingTime(int deckIndex)
{
	const juce::String attr = "deck" + juce::String(deckIndex) + "ShowRemainingTime";
	auto& store = SettingsStore::instance();
	juce::ScopedLock sl(store.getLock());
	return store.rootLocked().getBoolAttribute(attr, true);
}

void AppSettings::saveDeckShowRemainingTime(int deckIndex, bool showRemaining)
{
	const juce::String attr = "deck" + juce::String(deckIndex) + "ShowRemainingTime";
	auto& store = SettingsStore::instance();
	{
		juce::ScopedLock sl(store.getLock());
		store.rootLocked().setAttribute(attr, showRemaining);
	}
	store.markDirtyAndScheduleSave();
}
