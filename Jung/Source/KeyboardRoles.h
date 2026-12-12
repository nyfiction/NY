// Two keyboards (0.79.0): a main keyboard (patterns, bass, drums) and a second one that loads presets.
//
// Logic merges every MIDI input into the track: a plugin is told a note's pitch, velocity and channel, never its
// keyboard. So Jung tells the keyboards apart by MIDI CHANNEL while playing (recording and bouncing keep working), and
// learns which channel is which by DEVICE only while a role is unknown: the processor then also listens to the MIDI
// devices itself (CoreMIDI, JungProcessor::updateKeyboards) and matches each note Logic hands it to the device that
// sent it (same note and channel, within a moment). This class is that bookkeeping; it is pure and tested.
//
//   - The first keyboard heard becomes the main one; the next, different keyboard the preset keyboard.
//   - Each keyboard's channels are collected while listening. The preset keyboard's channels route its notes to presets.
//   - Both on one channel = a clash: Jung can't tell them apart, the preset keyboard does nothing until it has its own.
//   - Swap (a long press): the devices change roles and their channels are learnt again from the next notes.
//   - 0.84.0: a note Logic handed over that no device sent (Jung couldn't see that keyboard: e.g. Logic re-sent it on
//     another channel, or it came through a route Jung can't open) still counts while the main keyboard is unknown:
//     its channel is the main keyboard's, and the next keyboard Jung does see on another channel is the preset one.
//     (Before, that next keyboard became the main one: the user played a pattern on the main keyboard, then a key on
//     the second, and the second was announced as "Main Keyboard".)
// Each step that tells the player something gives a card (title, subtitle) for 2 seconds.

#pragma once

#include <algorithm>
#include <cstdint>
#include <string>
#include <optional>
#include <utility>

namespace jung
{
struct KeyboardRoles
{
    std::string mainDevice, presetDevice;
    uint16_t mainChannels = 0, presetChannels = 0;   // bit c-1 = MIDI channel c
    uint16_t unseenChannels = 0;                     // 0.84.0: channels of notes no device was seen sending
    static constexpr const char* unseenMain = "The first keyboard";

    struct Card { std::string title, subtitle; };

    static uint16_t bit (int channel) { return (uint16_t) (1u << (std::clamp (channel, 1, 16) - 1)); }
    static int firstChannel (uint16_t mask)
    {
        for (int c = 1; c <= 16; ++c)
            if ((mask & bit (c)) != 0)
                return c;
        return 0;
    }

    bool clash() const { return (mainChannels & presetChannels) != 0; }
    // the preset keyboard's notes can be routed: it is known, its channel too, and it shares none with the main one
    bool presetReady() const { return ! presetDevice.empty() && presetChannels != 0 && ! clash(); }
    // something is still unknown: listen to the devices
    bool needsListening() const { return mainDevice.empty() || presetDevice.empty() || presetChannels == 0 || mainChannels == 0; }
    uint16_t routingMask() const { return presetReady() ? presetChannels : (uint16_t) 0; }

    // 0.84.0: a note Logic handed over that no device was seen sending (while the main keyboard is unknown)
    void unseen (int channel)
    {
        if (mainDevice.empty())
            unseenChannels |= bit (channel);
    }

    // A note Logic handed over, matched to the device that sent it. Returns a card when something new is known.
    std::optional<Card> observe (const std::string& device, int channel, const std::string& firstPresetName)
    {
        if (device.empty())
            return std::nullopt;
        const auto b = bit (channel);
        const bool clashBefore = clash();
        std::optional<Card> card;
        if (mainDevice.empty() && unseenChannels != 0 && (unseenChannels & b) == 0 && device != presetDevice)
        {
            // the main keyboard already played (unseen) on other channels: this one is the preset keyboard
            mainDevice = unseenMain;
            mainChannels = unseenChannels;
        }
        if (mainDevice.empty() && device != presetDevice)
        {
            mainDevice = device;
            mainChannels |= b;
            card = Card { "Main Keyboard", device + ": patterns, bass and drums" };
        }
        else if (device == mainDevice)
        {
            if (mainChannels == 0)
                card = Card { "Main Keyboard", device + ": patterns, bass and drums" };
            mainChannels |= b;
        }
        else if (presetDevice.empty() || device == presetDevice)
        {
            const bool first = presetDevice.empty() || presetChannels == 0;
            presetDevice = device;
            presetChannels |= b;
            if (first)
                card = Card { "Preset Keyboard", device + ", channel " + std::to_string (channel) + ": C2 loads "
                                                     + firstPresetName + ", each key up the next preset" };
        }
        else
            return std::nullopt;   // a third keyboard: not part of this
        if (clash() && ! clashBefore)
            card = Card { "Same Channel!", mainDevice + " and " + presetDevice + " both send on channel "
                                               + std::to_string (firstChannel (mainChannels & presetChannels))
                                               + ": give the preset keyboard a channel of its own" };
        return card;
    }

    // A long press: the two keyboards change roles; their channels are learnt again from the next notes.
    Card swap()
    {
        std::swap (mainDevice, presetDevice);
        mainChannels = presetChannels = unseenChannels = 0;
        return { "Keyboards Swapped", (presetDevice.empty() ? std::string ("The other keyboard") : presetDevice)
                                          + " loads presets now: play a key on each to confirm" };
    }

    void reset() { *this = {}; }
};
} // namespace jung
