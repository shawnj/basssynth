#pragma once

#include "BassVoice.h"
#include "Mixer.h"

#include <juce_audio_basics/juce_audio_basics.h>

#include <cmath>

// How the synth's controls travel and read, shared by the knobs in the window
// and the parameters a plugin's host sees.
namespace paramformat
{
inline juce::String formatHz (double hz)
{
    return hz >= 1000.0 ? juce::String (hz / 1000.0, 2) + " kHz" : juce::String (juce::roundToInt (hz)) + " Hz";
}

inline juce::String formatPercent (double value) { return juce::String (juce::roundToInt (value * 100.0)) + "%"; }

inline juce::String formatValue (const basssynth::ParamSpec& spec, double value)
{
    using U = basssynth::ParamUnit;
    switch (spec.unit)
    {
        case U::hz: return formatHz (value);
        case U::seconds:
            return value < 1.0 ? juce::String (juce::roundToInt (value * 1000.0)) + " ms" : juce::String (value, 2) + " s";
        case U::milliseconds: return juce::String (juce::roundToInt (value)) + " ms";
        case U::semitones:
        {
            const auto rounded = std::round (value * 10.0) / 10.0;
            return (rounded > 0.0 ? "+" : "") + juce::String (rounded, std::abs (rounded - std::round (rounded)) < 0.05 ? 0 : 1) + " st";
        }
        case U::percent: return formatPercent (value);
    }
    return juce::String (value, 2);
}

// The other way round, for a value typed into the host. A number without a
// unit is taken in the unit the control shows.
inline float parseValue (const basssynth::ParamSpec& spec, const juce::String& text)
{
    using U = basssynth::ParamUnit;
    const auto t = text.trim().toLowerCase();
    const float number = t.getFloatValue();
    switch (spec.unit)
    {
        case U::hz: return number * (t.containsChar ('k') ? 1000.0f : 1.0f);
        case U::seconds: return number * (t.endsWith ("ms") ? 0.001f : 1.0f);
        case U::milliseconds: return number * (t.endsWithChar ('s') && ! t.endsWith ("ms") ? 1000.0f : 1.0f);
        case U::semitones: return number;
        case U::percent: return number / 100.0f;
    }
    return number;
}

inline juce::String formatVolume (double db)
{
    return db <= basssynth::kMinVolumeDb ? juce::String ("Off") : juce::String (db, 1) + " dB";
}

// Knob travel for a parameter: even per octave for log parameters.
template <typename Value>
juce::NormalisableRange<Value> rangeFor (const basssynth::ParamSpec& spec)
{
    const auto lo = (Value) spec.min, hi = (Value) spec.max;

    if (spec.logScale)
        return { lo, hi,
                 [] (Value from, Value to, Value p) { return from * std::pow (to / from, p); },
                 [] (Value from, Value to, Value v) { return std::log (v / from) / std::log (to / from); },
                 [] (Value from, Value to, Value v) { return juce::jlimit (from, to, v); } };

    return { lo, hi };
}

template <typename Value>
juce::NormalisableRange<Value> volumeRange()
{
    juce::NormalisableRange<Value> range ((Value) basssynth::kMinVolumeDb, (Value) basssynth::kMaxVolumeDb, (Value) 0.1);
    range.setSkewForCentre ((Value) -12);
    return range;
}
} // namespace paramformat
