#pragma once

#include <JuceHeader.h>
#include "../midi/MidiMapper.h"

namespace MidiMappings
{
    inline constexpr int kCurrentVersion = 2;

    juce::File getMappingsFile();

    bool saveMappings(const std::vector<Midi::MidiMappingEntry>& entries,
                      const juce::String& deviceId);

    bool saveMappings(const std::vector<Midi::MidiMappingEntry>& entries,
                      const juce::String& deviceId,
                      const juce::File& targetFile);

    bool saveOutputMappings(const std::vector<Midi::MidiOutputEntry>& entries,
                            const juce::String& outputDeviceId);

    bool saveOutputMappings(const std::vector<Midi::MidiOutputEntry>& entries,
                            const juce::String& outputDeviceId,
                            const juce::File& targetFile);

    std::vector<Midi::MidiMappingEntry> loadMappings(juce::String& outDeviceId,
                                                     int* outSkippedCount = nullptr);
    std::vector<Midi::MidiMappingEntry> loadMappingsFromFile(const juce::File& file,
                                                             juce::String& outDeviceId,
                                                             int* outSkippedCount = nullptr);

    std::vector<Midi::MidiOutputEntry> loadOutputMappings(juce::String& outOutputDeviceId,
                                                          int* outSkippedCount = nullptr);
    std::vector<Midi::MidiOutputEntry> loadOutputMappingsFromFile(const juce::File& file,
                                                                 juce::String& outOutputDeviceId,
                                                                 int* outSkippedCount = nullptr);

    bool exportMappings(const std::vector<Midi::MidiMappingEntry>& entries,
                        const juce::String& deviceId,
                        const juce::File& targetFile);

    /// Ready-made preset matching Arduino_DJ_Script/sketch_dj_midi.ino.
    std::vector<Midi::MidiMappingEntry> getArduinoPresetMappings();

    /// Returns true if any entry uses the legacy HotCueSet action.
    bool hasLegacyHotCueSetMappings(const std::vector<Midi::MidiMappingEntry>& entries) noexcept;

    /// Converts legacy HotCueSet_1..6 entries to unified HotCue_1..6 entries.
    int convertLegacyHotCueSetToUnified(std::vector<Midi::MidiMappingEntry>& entries) noexcept;

    juce::String actionToString(Midi::MidiActionTarget action);
    Midi::MidiActionTarget stringToAction(const juce::String& actionString);
    juce::String getDisplayName(Midi::MidiActionTarget action);
    std::vector<std::pair<Midi::MidiActionTarget, juce::String>> getAllInputChoices();
    std::vector<std::pair<Midi::MidiActionTarget, juce::String>> getAllOutputChoices();
}
