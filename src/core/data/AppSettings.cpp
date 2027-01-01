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
