#pragma once

#include "BassVoice.h"

#include <array>
#include <cmath>

namespace basssynth
{

// How MIDI input plays the synth. Notes play it directly (one voice, the
// newest held key wins, and a key pressed while another is held slides to
// it). A note-on at or above the accent velocity plays accented.
// channel 0 means "any channel", otherwise 1-16.
//
// Control changes turn the filter knobs: each of Cutoff, Res, Env Mod and
// Decay follows one CC number (or none), and the CC value 0..127 sweeps the
// knob's whole travel, the same way dragging it does.
struct MidiMap
{
    static constexpr int kDefaultAccentVelocity = 100;

    // The knobs MIDI CCs can turn, and the CC each follows by default.
    // 74 (brightness) and 71 (timbre) are the General MIDI 2 filter cutoff
    // and resonance controllers, and 75 is decay time. Env Mod has no
    // standard CC; 12 (effect control 1) is free on most controllers.
    static constexpr int kNumKnobCcs = 4;
    static constexpr std::array<int, kNumKnobCcs> kKnobCcParams { cutoff, resonance, envMod, decay };
    static constexpr std::array<int, kNumKnobCcs> kDefaultKnobCcs { 74, 71, 12, 75 };
    static constexpr int kNoCc = -1;
    // CCs 120-127 are channel mode messages (All Notes Off and so on), not controls.
    static constexpr int kMaxKnobCc = 119;

    int channel = 0;
    int accentVelocity = kDefaultAccentVelocity; // 1..127, MIDI velocity
    std::array<int, kNumKnobCcs> knobCc = kDefaultKnobCcs; // 0..kMaxKnobCc, or kNoCc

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

// A CC number a knob can follow, 0..119; anything else means "no CC".
constexpr int clampCcNumber (int cc) noexcept
{
    return cc < 0 || cc > MidiMap::kMaxKnobCc ? MidiMap::kNoCc : cc;
}

// The knob value for a CC value 0..127: 0 is the knob's minimum, 127 its
// maximum, and log-scaled knobs move evenly per octave in between, so the
// controller feels like the knob on screen.
inline float ccToParamValue (int param, int ccValue) noexcept
{
    const auto& spec = paramSpecs()[static_cast<std::size_t> (param)];
    const float n = static_cast<float> (ccValue < 0 ? 0 : (ccValue > 127 ? 127 : ccValue)) / 127.0f;
    const float v = spec.logScale ? spec.min * std::pow (spec.max / spec.min, n)
                                  : spec.min + (spec.max - spec.min) * n;
    return clampParam (param, v);
}

} // namespace basssynth
