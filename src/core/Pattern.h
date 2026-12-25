#pragma once

#include <array>
#include <cstdint>

namespace basssynth
{

// A bass-line pattern: up to 32 sixteenth-note steps, each with a note, an
// octave shift, and gate, accent and slide switches. Plain C++ so it can be
// unit tested.
//
// - Gate: the step plays a note. A step with the gate off is a rest.
// - Accent: the note is louder and its filter sweep is brighter and snappier.
// - Slide: the note is held into the next step, and the pitch glides to the
//   next step's note without restarting the envelopes. Slide into a rest
//   simply holds the note until the rest starts.
// - Tie: the step does not start a note of its own; it carries on the note
//   before it, so a note tied over three steps lasts three steps. A tie after
//   a rest is silent. The step keeps its own note, gate and accent, unused
//   while the tie is on, so switching the tie off brings them back.

constexpr int kMinSteps = 1;
constexpr int kMaxSteps = 32;
constexpr int kDefaultSteps = 16;
constexpr int kNumPatterns = 8;

// A step's note is a semitone from 0 (C) to 12 (the C an octave up).
constexpr int kMinNote = 0;
constexpr int kMaxNote = 12;
// MIDI note of a step's note 0 at octave 0 with no transpose: C1, about 65 Hz
// (with middle C, MIDI 60, called C3).
constexpr int kBaseMidiNote = 36;
constexpr int kMinTranspose = -12;
constexpr int kMaxTranspose = 12;

// The cutoff lane: one value per step, 0..127 like a MIDI CC (the same
// travel CC 74 gives the Cutoff knob), or kNoLaneValue for a step that just
// holds the value before it.
constexpr int kNoLaneValue = -1;
constexpr int kMaxLaneValue = 127;
using Lane = std::array<int, kMaxSteps>;

constexpr Lane emptyLane() noexcept
{
    Lane lane {};
    for (auto& v : lane)
        v = kNoLaneValue;
    return lane;
}

constexpr int clampLaneValue (int value) noexcept
{
    return value < 0 ? kNoLaneValue : (value > kMaxLaneValue ? kMaxLaneValue : value);
}

// How smoothly the cutoff moves between lane values, in percent: 0 glides
// over ~10 ms like a knob move, 100 takes the whole step to get there.
constexpr int kMaxLaneSmooth = 100;

constexpr int clampLaneSmooth (int percent) noexcept
{
    return percent < 0 ? 0 : (percent > kMaxLaneSmooth ? kMaxLaneSmooth : percent);
}

constexpr int clampSteps (int steps) noexcept
{
    return steps < kMinSteps ? kMinSteps : (steps > kMaxSteps ? kMaxSteps : steps);
}

constexpr int clampPatternIndex (int index) noexcept
{
    return index < 0 ? 0 : (index >= kNumPatterns ? kNumPatterns - 1 : index);
}

constexpr int clampTranspose (int semitones) noexcept
{
    return semitones < kMinTranspose ? kMinTranspose : (semitones > kMaxTranspose ? kMaxTranspose : semitones);
}

struct Step
{
    int note = 0;    // 0..12, semitones above C
    int octave = 0;  // -1 (down), 0 or +1 (up)
    bool gate = false;
    bool accent = false;
    bool slide = false;
    bool tie = false;   // carry on the previous step's note instead of starting one

    // True if the step sounds: it plays a note or ties one over.
    constexpr bool isActive() const noexcept { return gate || tie; }

    constexpr bool operator== (const Step&) const = default;
};

constexpr Step clampStep (Step s) noexcept
{
    s.note = s.note < kMinNote ? kMinNote : (s.note > kMaxNote ? kMaxNote : s.note);
    s.octave = s.octave < -1 ? -1 : (s.octave > 1 ? 1 : s.octave);
    return s;
}

// A step packed into one word, so the sequencer can hold a pattern in atomics
// that the UI writes and the audio thread reads without locks.
// Bits 0-3 note, 4-5 octave + 1, 6 gate, 7 accent, 8 slide, 9 tie.
constexpr uint32_t packStep (Step s) noexcept
{
    s = clampStep (s);
    return static_cast<uint32_t> (s.note)
         | (static_cast<uint32_t> (s.octave + 1) << 4)
         | (s.gate ? 1u << 6 : 0u)
         | (s.accent ? 1u << 7 : 0u)
         | (s.slide ? 1u << 8 : 0u)
         | (s.tie ? 1u << 9 : 0u);
}

constexpr Step unpackStep (uint32_t bits) noexcept
{
    Step s;
    s.note = static_cast<int> (bits & 0xfu);
    s.octave = static_cast<int> ((bits >> 4) & 0x3u) - 1;
    s.gate = (bits & (1u << 6)) != 0;
    s.accent = (bits & (1u << 7)) != 0;
    s.slide = (bits & (1u << 8)) != 0;
    s.tie = (bits & (1u << 9)) != 0;
    return clampStep (s);
}

// The MIDI note a step plays.
constexpr int midiNoteFor (const Step& s, int transpose) noexcept
{
    const auto c = clampStep (s);
    return kBaseMidiNote + c.note + 12 * c.octave + clampTranspose (transpose);
}

struct Pattern
{
    int length = kDefaultSteps;
    int transpose = 0; // semitones, -12..12
    std::array<Step, kMaxSteps> steps {};
    // Cutoff automation, one value per step (see Lane). Steps past the
    // length keep their values, like the steps do.
    Lane cutoffLane = emptyLane();
    int cutoffSmooth = 0; // percent, see kMaxLaneSmooth

    constexpr bool operator== (const Pattern&) const = default;

    // True if any step within the length has a cutoff value.
    constexpr bool hasCutoffLane() const noexcept
    {
        for (int i = 0; i < clampSteps (length); ++i)
            if (cutoffLane[static_cast<std::size_t> (i)] != kNoLaneValue)
                return true;
        return false;
    }

    // True if no step within the length plays a note.
    constexpr bool isSilent() const noexcept
    {
        for (int i = 0; i < clampSteps (length); ++i)
            if (steps[static_cast<std::size_t> (i)].gate)
                return false;
        return true;
    }

    // True if the pattern is exactly a new, empty one.
    constexpr bool isEmpty() const noexcept { return *this == Pattern {}; }
};

// The step whose note a step plays: itself if it starts a note, or for a tied
// step the note it is tied to, following ties back (across the start of the
// pattern too). -1 if the step is a rest or ties to a rest.
constexpr int noteSourceStep (const Pattern& p, int step) noexcept
{
    const int n = clampSteps (p.length);
    if (step < 0 || step >= n)
        return -1;

    for (int i = 0; i < n; ++i)
    {
        const auto& s = p.steps[static_cast<std::size_t> (step)];
        if (! s.tie)
            return s.gate ? step : -1;
        step = step == 0 ? n - 1 : step - 1;
    }
    return -1; // every step is tied: nothing ever starts a note
}

// The cutoff value in force on a step: the step's own, or the last one set
// before it, wrapping round the end of the pattern so every pass sounds the
// same. kNoLaneValue if the lane is empty (the Cutoff knob is in charge).
constexpr int cutoffLaneValueAt (const Pattern& p, int step) noexcept
{
    const int n = clampSteps (p.length);
    if (step < 0 || step >= n)
        return kNoLaneValue;

    for (int i = 0; i < n; ++i)
    {
        const int v = p.cutoffLane[static_cast<std::size_t> (step)];
        if (v != kNoLaneValue)
            return v;
        step = step == 0 ? n - 1 : step - 1;
    }
    return kNoLaneValue;
}

constexpr Pattern clampPattern (Pattern p) noexcept
{
    p.length = clampSteps (p.length);
    p.transpose = clampTranspose (p.transpose);
    for (auto& s : p.steps)
        s = clampStep (s);
    for (auto& v : p.cutoffLane)
        v = clampLaneValue (v);
    p.cutoffSmooth = clampLaneSmooth (p.cutoffSmooth);
    return p;
}

// The line a new project starts with in pattern 1, so Play makes a sound
// straight away: a 16-step line in C minor with accents, slides and a tie.
inline Pattern starterPattern() noexcept
{
    //                     note oct  gate   accent slide  tie
    constexpr Step line[16] { { 0, 0, true, true, false },
                              { 0, 0, true, false, false },
                              { 12, 0, true, false, true },
                              { 10, 0, true, false, false },
                              { 0, 0, false, false, false, true },
                              { 3, 0, true, false, false },
                              { 0, 0, true, true, false },
                              { 7, 0, true, false, true },
                              { 7, 0, true, false, false },
                              { 0, -1, true, false, false },
                              { 0, 0, false, false, false },
                              { 5, 0, true, true, true },
                              { 3, 0, true, false, false },
                              { 0, 0, true, false, false },
                              { 10, -1, true, true, false },
                              { 0, 0, true, false, true } };
    Pattern p;
    for (std::size_t i = 0; i < 16; ++i)
        p.steps[i] = line[i];
    return p;
}

// A random line in a minor pentatonic scale: mostly notes, some rests, some
// accents and slides, now and then an octave jump. The same seed always
// gives the same pattern. Steps past the length are left empty.
inline Pattern randomPattern (uint32_t seed, int length, int transpose = 0) noexcept
{
    uint32_t state = seed != 0 ? seed : 0x9e3779b9u;
    auto next = [&state] () noexcept
    {
        // xorshift32
        state ^= state << 13;
        state ^= state >> 17;
        state ^= state << 5;
        return state;
    };
    auto chance = [&next] (uint32_t percent) noexcept { return next() % 100u < percent; };

    constexpr int scale[] { 0, 3, 5, 7, 10, 12 };
    constexpr uint32_t scaleSize = sizeof (scale) / sizeof (scale[0]);

    Pattern p;
    p.length = clampSteps (length);
    p.transpose = clampTranspose (transpose);

    for (int i = 0; i < p.length; ++i)
    {
        auto& s = p.steps[static_cast<std::size_t> (i)];
        s.gate = i == 0 || chance (75);
        // Lean on the root so the line has a home.
        s.note = chance (35) ? 0 : scale[next() % scaleSize];
        const auto oct = next() % 100u;
        s.octave = oct < 12u ? 1 : (oct < 22u ? -1 : 0);
        s.accent = s.gate && chance (25);
        s.slide = s.gate && chance (20);

        // Now and then a rest after a note becomes a tie, for a longer note.
        if (! s.gate && i > 0 && p.steps[static_cast<std::size_t> (i - 1)].isActive() && chance (40))
            s.tie = true;
    }
    return p;
}

} // namespace basssynth
