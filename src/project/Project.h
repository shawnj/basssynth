#pragma once

#include "BassVoice.h"
#include "Effects.h"
#include "Mixer.h"
#include "Pattern.h"
#include "Timing.h"

#include <juce_core/juce_core.h>

#include <array>

// Everything a project saves. Plain data, so saving and loading can be tested
// without any UI.
struct ProjectState
{
    ProjectState() { patterns[0] = basssynth::starterPattern(); }

    double bpm = basssynth::kDefaultBpm;
    double swing = basssynth::kStraightSwing; // percent, 50 (straight) .. 75
    basssynth::SynthSound sound;              // waveform and knobs
    float volumeDb = basssynth::kDefaultVolumeDb;
    basssynth::EffectsSettings effects;       // delay and reverb
    std::array<basssynth::Pattern, basssynth::kNumPatterns> patterns;
    int currentPattern = 0;                   // 0 .. kNumPatterns - 1
};

// A project is one JSON file, "<name>.basssynth".
namespace project
{
constexpr const char* extension = ".basssynth";
constexpr int formatVersion = 1;

// Saves state to file (its folder is created if needed). Returns an error
// message, or empty on success.
juce::String save (const ProjectState& state, const juce::File& file);

// Loads a project file. Anything missing or out of range falls back to the
// defaults. Returns an error message, or empty on success.
juce::String load (const juce::File& file, ProjectState& state);

// The same, as the JSON tree inside the file. A plugin keeps this in its
// host's project instead of a file of its own.
juce::var toVar (const ProjectState& state);
juce::String fromVar (const juce::var& root, ProjectState& state);

// Makes sure a chosen path ends in ".basssynth".
juce::File withExtension (const juce::File& chosen);

// Steps are saved as short text so the file stays readable:
// "C#+ AS" is C sharp an octave up, accented, sliding; "-" is a rest; a tie
// is "~" before what the step holds underneath it ("~ -", "~ G S").
// A pattern's cutoff lane, if it has values, is saved as "cutoffLane": one
// number 0..127 per step, null where a step holds the value before it, and
// its Smooth amount as "cutoffSmooth" (percent, left out when 0).
juce::String stepToText (const basssynth::Step& step);
basssynth::Step stepFromText (const juce::String& text);
} // namespace project
