#include <JuceHeader.h>
#include "AppSettings.h"

static constexpr const char* kHeadphoneStateTag = "HeadphoneDeviceState";
static constexpr const char* kMasterStateTag = "MasterDeviceState";
static constexpr const char* kMasterGainAttr = "masterGain";
static constexpr const char* kHeadphoneGainAttr = "headphoneGain";
static constexpr const char* kCrossfaderCurveAttr = "crossfaderCurve";
static constexpr const char* kStartAtFirstHotCueAttr = "startAtFirstHotCue";
static constexpr const char* kCueMasterMixAttr = "cueMasterMix";
static constexpr const char* kMuteMasterOnCuePreviewAttr = "muteMasterOnCuePreview";
static constexpr const char* kUseOutputs34Attr = "useOutputs34ForHeadphones";

juce::File AppSettings::getSettingsFile()
{
	return juce::File::getSpecialLocation(juce::File::userHomeDirectory)
	           .getChildFile(".otodecks/AppSettings.xml");
}

std::unique_ptr<juce::XmlElement> AppSettings::loadHeadphoneDeviceState()
{
	const juce::File f = getSettingsFile();
	if (!f.existsAsFile())
		return nullptr;

	auto root = juce::XmlDocument::parse(f);
	if (root == nullptr)
		return nullptr;

	if (auto* wrapper = root->getChildByName(kHeadphoneStateTag))
	{
		if (auto* inner = wrapper->getFirstChildElement())
			return std::make_unique<juce::XmlElement>(*inner);

		return std::make_unique<juce::XmlElement>(*wrapper);
	}

	return nullptr;
}

std::unique_ptr<juce::XmlElement> AppSettings::loadMasterDeviceState()
{
	const juce::File f = getSettingsFile();
	if (!f.existsAsFile())
		return nullptr;

	auto root = juce::XmlDocument::parse(f);
	if (root == nullptr)
		return nullptr;

	if (auto* wrapper = root->getChildByName(kMasterStateTag))
	{
		if (auto* inner = wrapper->getFirstChildElement())
			return std::make_unique<juce::XmlElement>(*inner);

		return std::make_unique<juce::XmlElement>(*wrapper);
	}

	return nullptr;
}

void AppSettings::saveMasterDeviceState(const juce::XmlElement* state)
{
	const juce::File f = getSettingsFile();
	f.getParentDirectory().createDirectory();

	std::unique_ptr<juce::XmlElement> root;
	if (f.existsAsFile())
		root = juce::XmlDocument::parse(f);
	if (root == nullptr)
		root = std::make_unique<juce::XmlElement>("OtoDecksSettings");

	root->deleteAllChildElementsWithTagName(kMasterStateTag);

	if (state != nullptr)
	{
		auto* wrapper = new juce::XmlElement(kMasterStateTag);
		wrapper->addChildElement(new juce::XmlElement(*state));
		root->addChildElement(wrapper);
	}

	root->writeTo(f, juce::XmlElement::TextFormat{});
}

bool AppSettings::loadStartAtFirstHotCue()
{
	const juce::File f = getSettingsFile();
	if (!f.existsAsFile())
		return false;

	auto root = juce::XmlDocument::parse(f);
	if (root == nullptr)
		return false;

	return root->getBoolAttribute(kStartAtFirstHotCueAttr, false);
}

void AppSettings::saveStartAtFirstHotCue(bool value)
{
	const juce::File f = getSettingsFile();
	f.getParentDirectory().createDirectory();

	std::unique_ptr<juce::XmlElement> root;
	if (f.existsAsFile())
		root = juce::XmlDocument::parse(f);
	if (root == nullptr)
		root = std::make_unique<juce::XmlElement>("OtoDecksSettings");

	root->setAttribute(kStartAtFirstHotCueAttr, value);
	root->writeTo(f, juce::XmlElement::TextFormat{});
}

juce::String AppSettings::loadMidiDeviceId()
{
	const juce::File f = getSettingsFile();
	if (!f.existsAsFile())
		return {};

	auto root = juce::XmlDocument::parse(f);
	if (root == nullptr)
		return {};

	return root->getStringAttribute("midiDeviceId", {});
}

void AppSettings::saveMidiDeviceId(const juce::String& deviceId)
{
	const juce::File f = getSettingsFile();
	f.getParentDirectory().createDirectory();

	std::unique_ptr<juce::XmlElement> root;
	if (f.existsAsFile())
		root = juce::XmlDocument::parse(f);
	if (root == nullptr)
		root = std::make_unique<juce::XmlElement>("OtoDecksSettings");

	root->setAttribute("midiDeviceId", deviceId);
	root->writeTo(f, juce::XmlElement::TextFormat{});
}

juce::String AppSettings::loadMidiDeviceName()
{
	const juce::File f = getSettingsFile();
	if (!f.existsAsFile())
		return {};

	auto root = juce::XmlDocument::parse(f);
	if (root == nullptr)
		return {};

	return root->getStringAttribute("midiDeviceName", {});
}

void AppSettings::saveMidiDeviceName(const juce::String& deviceName)
{
	const juce::File f = getSettingsFile();
	f.getParentDirectory().createDirectory();

	std::unique_ptr<juce::XmlElement> root;
	if (f.existsAsFile())
		root = juce::XmlDocument::parse(f);
	if (root == nullptr)
		root = std::make_unique<juce::XmlElement>("OtoDecksSettings");

	root->setAttribute("midiDeviceName", deviceName);
	root->writeTo(f, juce::XmlElement::TextFormat{});
}

juce::String AppSettings::loadMidiOutputDeviceId()
{
	const juce::File f = getSettingsFile();
	if (!f.existsAsFile())
		return {};

	auto root = juce::XmlDocument::parse(f);
	if (root == nullptr)
		return {};

	return root->getStringAttribute("midiOutputDeviceId", {});
}

void AppSettings::saveMidiOutputDeviceId(const juce::String& deviceId)
{
	const juce::File f = getSettingsFile();
	f.getParentDirectory().createDirectory();

	std::unique_ptr<juce::XmlElement> root;
	if (f.existsAsFile())
		root = juce::XmlDocument::parse(f);
	if (root == nullptr)
		root = std::make_unique<juce::XmlElement>("OtoDecksSettings");

	root->setAttribute("midiOutputDeviceId", deviceId);
	root->writeTo(f, juce::XmlElement::TextFormat{});
}

juce::String AppSettings::loadMidiOutputDeviceName()
{
	const juce::File f = getSettingsFile();
	if (!f.existsAsFile())
		return {};

	auto root = juce::XmlDocument::parse(f);
	if (root == nullptr)
		return {};

	return root->getStringAttribute("midiOutputDeviceName", {});
}

void AppSettings::saveMidiOutputDeviceName(const juce::String& deviceName)
{
	const juce::File f = getSettingsFile();
	f.getParentDirectory().createDirectory();

	std::unique_ptr<juce::XmlElement> root;
	if (f.existsAsFile())
		root = juce::XmlDocument::parse(f);
	if (root == nullptr)
		root = std::make_unique<juce::XmlElement>("OtoDecksSettings");

	root->setAttribute("midiOutputDeviceName", deviceName);
	root->writeTo(f, juce::XmlElement::TextFormat{});
}


void AppSettings::saveHeadphoneDeviceState(const juce::XmlElement* state)
{
	const juce::File f = getSettingsFile();
	f.getParentDirectory().createDirectory();

	// Load or create root document.
	std::unique_ptr<juce::XmlElement> root;
	if (f.existsAsFile())
		root = juce::XmlDocument::parse(f);
	if (root == nullptr)
		root = std::make_unique<juce::XmlElement>("OtoDecksSettings");

	// Replace the headphone state child.
	root->deleteAllChildElementsWithTagName(kHeadphoneStateTag);

	if (state != nullptr)
	{
		auto* wrapper = new juce::XmlElement(kHeadphoneStateTag);
		wrapper->addChildElement(new juce::XmlElement(*state));
		root->addChildElement(wrapper);
	}

	root->writeTo(f, juce::XmlElement::TextFormat{});
}

float AppSettings::loadMasterGain()
{
	const juce::File f = getSettingsFile();
	if (!f.existsAsFile())
		return 1.0f;

	auto root = juce::XmlDocument::parse(f);
	if (root == nullptr)
		return 1.0f;

	if (root->hasAttribute(kMasterGainAttr))
	{
		const float gain = root->getDoubleAttribute(kMasterGainAttr, 1.0);
		return juce::jlimit(0.0f, 1.0f, static_cast<float>(gain));
	}

	return 1.0f;
}

void AppSettings::saveMasterGain(float gain)
{
	const juce::File f = getSettingsFile();
	f.getParentDirectory().createDirectory();

	std::unique_ptr<juce::XmlElement> root;
	if (f.existsAsFile())
		root = juce::XmlDocument::parse(f);
	if (root == nullptr)
		root = std::make_unique<juce::XmlElement>("OtoDecksSettings");

	root->setAttribute(kMasterGainAttr, static_cast<double>(gain));
	root->writeTo(f, juce::XmlElement::TextFormat{});
}

float AppSettings::loadHeadphoneGain()
{
	const juce::File f = getSettingsFile();
	if (!f.existsAsFile())
		return 1.0f;

	auto root = juce::XmlDocument::parse(f);
	if (root == nullptr)
		return 1.0f;

	if (root->hasAttribute(kHeadphoneGainAttr))
	{
		const float gain = root->getDoubleAttribute(kHeadphoneGainAttr, 1.0);
		return juce::jlimit(0.0f, 1.0f, static_cast<float>(gain));
	}

	return 1.0f;
}

void AppSettings::saveHeadphoneGain(float gain)
{
	const juce::File f = getSettingsFile();
	f.getParentDirectory().createDirectory();

	std::unique_ptr<juce::XmlElement> root;
	if (f.existsAsFile())
		root = juce::XmlDocument::parse(f);
	if (root == nullptr)
		root = std::make_unique<juce::XmlElement>("OtoDecksSettings");

	root->setAttribute(kHeadphoneGainAttr, static_cast<double>(gain));
	root->writeTo(f, juce::XmlElement::TextFormat{});
}

int AppSettings::loadCrossfaderCurve()
{
	const juce::File f = getSettingsFile();
	if (!f.existsAsFile())
		return 0;

	auto root = juce::XmlDocument::parse(f);
	if (root == nullptr)
		return 0;

	return juce::jlimit(0, 2, root->getIntAttribute(kCrossfaderCurveAttr, 0));
}

void AppSettings::saveCrossfaderCurve(int curveIndex)
{
	const juce::File f = getSettingsFile();
	f.getParentDirectory().createDirectory();

	std::unique_ptr<juce::XmlElement> root;
	if (f.existsAsFile())
		root = juce::XmlDocument::parse(f);
	if (root == nullptr)
		root = std::make_unique<juce::XmlElement>("OtoDecksSettings");

	root->setAttribute(kCrossfaderCurveAttr, juce::jlimit(0, 2, curveIndex));
	root->writeTo(f, juce::XmlElement::TextFormat{});
}

float AppSettings::loadCueMasterMix()
{
	const juce::File f = getSettingsFile();
	if (!f.existsAsFile())
		return 0.0f;

	auto root = juce::XmlDocument::parse(f);
	if (root == nullptr)
		return 0.0f;

	return juce::jlimit(0.0f, 1.0f, static_cast<float>(root->getDoubleAttribute(kCueMasterMixAttr, 0.0)));
}

void AppSettings::saveCueMasterMix(float mix)
{
	const juce::File f = getSettingsFile();
	f.getParentDirectory().createDirectory();

	std::unique_ptr<juce::XmlElement> root;
	if (f.existsAsFile())
		root = juce::XmlDocument::parse(f);
	if (root == nullptr)
		root = std::make_unique<juce::XmlElement>("OtoDecksSettings");

	root->setAttribute(kCueMasterMixAttr, static_cast<double>(juce::jlimit(0.0f, 1.0f, mix)));
	root->writeTo(f, juce::XmlElement::TextFormat{});
}

bool AppSettings::loadMuteMasterOnCuePreview()
{
	const juce::File f = getSettingsFile();
	if (!f.existsAsFile())
		return true;

	auto root = juce::XmlDocument::parse(f);
	if (root == nullptr)
		return true;

	return root->getBoolAttribute(kMuteMasterOnCuePreviewAttr, true);
}

void AppSettings::saveMuteMasterOnCuePreview(bool mute)
{
	const juce::File f = getSettingsFile();
	f.getParentDirectory().createDirectory();

	std::unique_ptr<juce::XmlElement> root;
	if (f.existsAsFile())
		root = juce::XmlDocument::parse(f);
	if (root == nullptr)
		root = std::make_unique<juce::XmlElement>("OtoDecksSettings");

	root->setAttribute(kMuteMasterOnCuePreviewAttr, mute);
	root->writeTo(f, juce::XmlElement::TextFormat{});
}

bool AppSettings::loadUseOutputs34ForHeadphones()
{
	const juce::File f = getSettingsFile();
	if (!f.existsAsFile())
		return false;

	auto root = juce::XmlDocument::parse(f);
	if (root == nullptr)
		return false;

	return root->getBoolAttribute(kUseOutputs34Attr, false);
}

void AppSettings::saveUseOutputs34ForHeadphones(bool use)
{
	const juce::File f = getSettingsFile();
	f.getParentDirectory().createDirectory();

	std::unique_ptr<juce::XmlElement> root;
	if (f.existsAsFile())
		root = juce::XmlDocument::parse(f);
	if (root == nullptr)
		root = std::make_unique<juce::XmlElement>("OtoDecksSettings");

	root->setAttribute(kUseOutputs34Attr, use);
	root->writeTo(f, juce::XmlElement::TextFormat{});
}
