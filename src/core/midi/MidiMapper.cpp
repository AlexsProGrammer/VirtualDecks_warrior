#include "MidiMapper.h"
#include <cmath>

namespace Midi {

MidiMapper::MidiMapper() = default;
MidiMapper::~MidiMapper() = default;

void MidiMapper::setActionCallback(std::function<void(MidiActionTarget, int, bool)> cb)
{
    actionCallback = std::move(cb);
}

std::function<void(MidiActionTarget, int, bool)> MidiMapper::getActionCallback() const noexcept
{
    return actionCallback;
}

void MidiMapper::setJogCallback(std::function<void(int deck, double deltaSeconds, bool shiftFast)> cb)
{
    jogCallback = std::move(cb);
}

void MidiMapper::setPickupCallback(std::function<void(MidiActionTarget, const PickupStatus&)> cb)
{
    pickupCallback = std::move(cb);
}

void MidiMapper::setLearnCallback(std::function<void(int channel, int messageType, int number, int value)> cb)
{
    learnCallback   = std::move(cb);
    learnCcTracking = false;
    learnCcChannel  = -1;
    learnCcNumber   = -1;
    learnCcStartVal = 0;
}

void MidiMapper::clearLearnCallback() noexcept
{
    learnCallback   = nullptr;
    learnCcTracking = false;
    learnCcChannel  = -1;
    learnCcNumber   = -1;
    learnCcStartVal = 0;
}

void MidiMapper::setMappings(std::vector<MidiMappingEntry> newMappings)
{
    mappings = std::move(newMappings);
    heldActions.clear();
    pickupTracks.clear();
    pendingJogSeconds[0] = 0.0;
    pendingJogSeconds[1] = 0.0;
}

const std::vector<MidiMappingEntry>& MidiMapper::getMappings() const noexcept
{
    return mappings;
}

bool MidiMapper::openDevice(const juce::String& identifier)
{
    closeDevice();
    if (identifier.isEmpty())
        return false;

    auto input = juce::MidiInput::openDevice(identifier, this);
    if (input != nullptr)
    {
        input->start();
        midiInput = std::move(input);
        return true;
    }

    return false;
}

void MidiMapper::closeDevice()
{
    if (midiInput != nullptr)
    {
        midiInput->stop();
        midiInput.reset();
    }
    releaseAllHeldActions();
}

juce::String MidiMapper::getActiveDeviceIdentifier() const noexcept
{
    return midiInput != nullptr ? midiInput->getIdentifier() : juce::String();
}

bool MidiMapper::openOutputDevice(const juce::String& identifier)
{
    closeOutputDevice();
    if (identifier.isEmpty())
        return false;

    auto output = juce::MidiOutput::openDevice(identifier);
    if (output != nullptr)
    {
        midiOutput = std::move(output);
        return true;
    }

    return false;
}

void MidiMapper::closeOutputDevice()
{
    midiOutput.reset();
}

juce::String MidiMapper::getActiveOutputDeviceIdentifier() const noexcept
{
    return midiOutput != nullptr ? midiOutput->getIdentifier() : juce::String();
}

void MidiMapper::setOutputMappings(std::vector<MidiOutputEntry> newMappings)
{
    outputMappings = std::move(newMappings);
}

const std::vector<MidiOutputEntry>& MidiMapper::getOutputMappings() const noexcept
{
    return outputMappings;
}

static void sendMidiMessageForEntry(juce::MidiOutput& output, const MidiOutputEntry& entry, int value)
{
    auto message = entry.messageType == 0
        ? juce::MidiMessage::noteOn(entry.channel, entry.number, (juce::uint8) juce::jlimit(0, 127, value))
        : juce::MidiMessage::controllerEvent(entry.channel, entry.number, (juce::uint8) juce::jlimit(0, 127, value));

    output.sendMessageNow(message);
}

void MidiMapper::sendBoolFeedback(MidiActionTarget target, bool active)
{
    if (midiOutput == nullptr)
        return;

    for (const auto& entry : outputMappings)
    {
        if (entry.target != target)
            continue;

        const int value = active ? entry.onValue : entry.offValue;
        sendMidiMessageForEntry(*midiOutput, entry, value);
    }
}

void MidiMapper::sendValueFeedback(MidiActionTarget target, int value)
{
    if (midiOutput == nullptr)
        return;

    for (const auto& entry : outputMappings)
    {
        if (entry.target != target)
            continue;

        sendMidiMessageForEntry(*midiOutput, entry, value);
    }
}

void MidiMapper::sendAllFeedbackOff()
{
    if (midiOutput == nullptr)
        return;

    for (const auto& entry : outputMappings)
    {
        if (entry.target == MidiActionTarget::None)
            continue;
        sendMidiMessageForEntry(*midiOutput, entry, entry.offValue);
    }
}

void MidiMapper::releaseAllHeldActions()
{
    for (auto& kv : heldActions)
    {
        if (! kv.second)
            continue;
        kv.second = false;
        const int idx = kv.first;
        if (idx >= 0 && idx < static_cast<int>(mappings.size()))
        {
            const auto target = mappings[idx].target;
            if (target == MidiActionTarget::Shift)
                shiftHeld = false;
            else if (actionCallback != nullptr)
                actionCallback(target, 0, false);
        }
    }
    heldActions.clear();
    shiftHeld = false;
}

void MidiMapper::notifyExternalControlValue(MidiActionTarget target, double normalizedValue)
{
    const double clamped = juce::jlimit(0.0, 1.0, normalizedValue);
    for (int i = 0; i < static_cast<int>(mappings.size()); ++i)
    {
        if (mappings[i].target != target || ! mappings[i].pickup)
            continue;
        auto& track = pickupTracks[i];
        track.targetNorm  = clamped;
        track.initialized = true;
        track.armed       = true;
    }
}

void MidiMapper::resetAllPickup()
{
    for (auto& kv : pickupTracks)
        kv.second.armed = true;
}

int MidiMapper::decodeEncoderDelta(EncoderType type, int value) noexcept
{
    const int v = juce::jlimit(0, 127, value);
    switch (type)
    {
        case EncoderType::TwosComplement:
            return (v < 64) ? v : (v - 128);
        case EncoderType::Offset64:
            return v - 64;
        case EncoderType::SignBit:
            return (v & 0x40) ? -(v & 0x3f) : (v & 0x3f);
    }
    return 0;
}

void MidiMapper::flushPendingJog()
{
    if (jogCallback == nullptr)
    {
        pendingJogSeconds[0] = 0.0;
        pendingJogSeconds[1] = 0.0;
        return;
    }

    for (int deck = 0; deck < 2; ++deck)
    {
        if (std::abs(pendingJogSeconds[deck]) > 1e-6)
        {
            const double delta = pendingJogSeconds[deck];
            pendingJogSeconds[deck] = 0.0;
            jogCallback(deck, delta, shiftHeld);
        }
    }
}

void MidiMapper::handleIncomingMidiMessage(juce::MidiInput*, const juce::MidiMessage& message)
{
    juce::MessageManager::callAsync([self = weakSelf, message]
    {
        if (self != nullptr)
            self->handleMessageOnUiThread(message);
    });
}

void MidiMapper::handleAbsoluteControl(const MidiMappingEntry& mapping, int rawValue, int indexKey)
{
    double physNorm = juce::jlimit(0.0, 1.0, rawValue / 127.0);
    if (mapping.invert)
        physNorm = 1.0 - physNorm;

    if (mapping.pickup)
    {
        auto& track = pickupTracks[indexKey];
        if (! track.initialized)
        {
            track.initialized  = true;
            track.armed        = false;
            track.targetNorm   = physNorm;
            track.lastPhysNorm = physNorm;
            track.hasLastPhys  = true;
        }
        else if (track.armed)
        {
            const double target = track.targetNorm;
            const bool closeEnough = std::abs(physNorm - target) <= (1.5 / 127.0);
            const bool crossed = track.hasLastPhys &&
                ((track.lastPhysNorm < target && physNorm >= target)
                 || (track.lastPhysNorm > target && physNorm <= target));

            track.lastPhysNorm = physNorm;
            track.hasLastPhys  = true;

            if (! closeEnough && ! crossed)
            {
                if (pickupCallback)
                    pickupCallback(mapping.target, { true, physNorm, target });
                return;
            }

            track.armed = false;
            if (pickupCallback)
                pickupCallback(mapping.target, { false, physNorm, target });
        }
        else
        {
            track.lastPhysNorm = physNorm;
            track.hasLastPhys  = true;
            track.targetNorm   = physNorm;
        }
    }

    const int outValue = static_cast<int>(std::round(physNorm * 127.0));
    if (actionCallback != nullptr)
        actionCallback(mapping.target, outValue, true);
}

void MidiMapper::accumulateJog(const MidiMappingEntry& mapping, int rawValue)
{
    const int deck = (mapping.target == MidiActionTarget::Deck1_JogWheel) ? 0 : 1;
    int ticks = decodeEncoderDelta(mapping.encoder, rawValue);
    if (mapping.invert)
        ticks = -ticks;
    if (ticks == 0)
        return;

    const double ticksPerTurn = juce::jmax(1.0, static_cast<double>(mapping.ticksPerTurn));
    const double deltaSeconds = (static_cast<double>(ticks) / ticksPerTurn)
                              * kJogSecondsPerTurn
                              * mapping.sensitivity;

    pendingJogSeconds[deck] += deltaSeconds;
    if (jogCallback != nullptr)
        flushPendingJog();
    else if (actionCallback != nullptr)
        actionCallback(mapping.target, rawValue, true);
}

void MidiMapper::handleMessageOnUiThread(const juce::MidiMessage& message)
{
    const int channel = message.getChannel();
    const bool isNote = message.isNoteOn() || message.isNoteOff();
    const bool isCC   = message.isController();
    if (! isNote && ! isCC)
        return;

    const int messageType = isNote ? 0 : 1;
    const int number      = isNote ? message.getNoteNumber() : message.getControllerNumber();
    const int value       = isNote ? message.getVelocity() : message.getControllerValue();

    // Note-off (including velocity-0 note-on) is a release event.
    const bool isNotePress   = isNote && message.isNoteOn();
    const bool isNoteRelease = isNote && ! isNotePress;

    // Step 6 (H31): While learning, do not run any actions.
    if (learnCallback)
    {
        if (isNoteRelease)
            return;

        if (isNotePress)
        {
            auto cb = learnCallback;
            clearLearnCallback();
            cb(channel, messageType, number, value);
            return;
        }

        // For CC in learn mode: button-like jumps (0/127) or movement >= 3 steps.
        if (! learnCcTracking || learnCcChannel != channel || learnCcNumber != number)
        {
            learnCcTracking = true;
            learnCcChannel  = channel;
            learnCcNumber   = number;
            learnCcStartVal = value;
            if (value >= 120 || value <= 7)
            {
                auto cb = learnCallback;
                clearLearnCallback();
                cb(channel, messageType, number, value);
            }
            return;
        }

        if (std::abs(value - learnCcStartVal) >= 3)
        {
            auto cb = learnCallback;
            clearLearnCallback();
            cb(channel, messageType, number, value);
        }
        return;
    }

    if (actionCallback == nullptr && jogCallback == nullptr)
        return;

    for (int i = 0; i < static_cast<int>(mappings.size()); ++i)
    {
        const auto& mapping = mappings[i];
        if (mapping.target == MidiActionTarget::None)
            continue;

        if (mapping.messageType != messageType)
            continue;

        if (mapping.number != number)
            continue;

        if (mapping.channel != 0 && mapping.channel != channel)
            continue;

        // Shift layer matching: Shift button itself ignores layer filter.
        if (mapping.target != MidiActionTarget::Shift && mapping.shift != shiftHeld)
            continue;

        if (mapping.target == MidiActionTarget::Shift)
        {
            const bool pressed = isNote ? isNotePress : (value >= 64);
            if (pressed != shiftHeld)
            {
                shiftHeld = pressed;
                heldActions[i] = pressed;
                resetAllPickup();
            }
            continue;
        }

        if (isJogAction(mapping.target))
        {
            if (isCC)
                accumulateJog(mapping, value);
            continue;
        }

        if (isMomentaryAction(mapping.target))
        {
            // H30: For hold actions on a CC, 0..63 is release and 64..127 is press.
            if (isNote)
            {
                if (isNoteRelease)
                {
                    heldActions[i] = false;
                    if (actionCallback != nullptr)
                        actionCallback(mapping.target, 0, false);
                }
                else
                {
                    heldActions[i] = true;
                    if (actionCallback != nullptr)
                        actionCallback(mapping.target, value, true);
                }
            }
            else
            {
                const bool press = (value >= 64);
                const bool wasHeld = heldActions[i];
                if (press && ! wasHeld)
                {
                    heldActions[i] = true;
                    if (actionCallback != nullptr)
                        actionCallback(mapping.target, value, true);
                }
                else if (! press && wasHeld)
                {
                    heldActions[i] = false;
                    if (actionCallback != nullptr)
                        actionCallback(mapping.target, 0, false);
                }
            }
            continue;
        }

        if (isContinuousAction(mapping.target))
        {
            if (isCC)
                handleAbsoluteControl(mapping, value, i);
            continue;
        }

        // Button / Press actions:
        if (isNoteRelease)
            continue;

        if (isCC)
        {
            // CC button: 0..63 release (ignored for toggle press), 64..127 press.
            if (value < 64)
                continue;
        }
        else if (value == 0)
        {
            continue;
        }

        if (actionCallback != nullptr)
            actionCallback(mapping.target, value, true);
    }
}

} // namespace Midi
