#pragma once

namespace basssynth
{

// How MIDI input plays the synth. Notes play it directly (one voice, the
// newest held key wins, and a key pressed while another is held slides to
// it). A note-on at or above the accent velocity plays accented.
// channel 0 means "any channel", otherwise 1-16.
struct MidiMap
{
    static constexpr int kDefaultAccentVelocity = 100;

    int channel = 0;
    int accentVelocity = kDefaultAccentVelocity; // 1..127, MIDI velocity

    constexpr bool accepts (int noteChannel) const noexcept
    {
        return channel == 0 || noteChannel == channel;
    }

    constexpr bool isAccent (int velocity) const noexcept
    {
        return velocity >= accentVelocity;
    }
};

constexpr int clampMidiChannel (int channel) noexcept
{
    return channel < 0 ? 0 : (channel > 16 ? 16 : channel);
}

constexpr int clampAccentVelocity (int velocity) noexcept
{
    return velocity < 1 ? 1 : (velocity > 127 ? 127 : velocity);
}

} // namespace basssynth
