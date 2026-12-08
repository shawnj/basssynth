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

constexpr int clampSteps (int steps) noexcept
{
    return steps < kMinSteps ? kMinSteps : (steps > kMaxSteps ? kMaxSteps : steps);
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
// Bits 0-3 note, 4-5 octave + 1, 6 gate, 7 accent, 8 slide.
constexpr uint32_t packStep (Step s) noexcept
{
    s = clampStep (s);
    return static_cast<uint32_t> (s.note)
         | (static_cast<uint32_t> (s.octave + 1) << 4)
         | (s.gate ? 1u << 6 : 0u)
         | (s.accent ? 1u << 7 : 0u)
         | (s.slide ? 1u << 8 : 0u);
}

constexpr Step unpackStep (uint32_t bits) noexcept
{
    Step s;
    s.note = static_cast<int> (bits & 0xfu);
    s.octave = static_cast<int> ((bits >> 4) & 0x3u) - 1;
    s.gate = (bits & (1u << 6)) != 0;
    s.accent = (bits & (1u << 7)) != 0;
    s.slide = (bits & (1u << 8)) != 0;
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

    constexpr bool operator== (const Pattern&) const = default;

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

constexpr Pattern clampPattern (Pattern p) noexcept
{
    p.length = clampSteps (p.length);
    p.transpose = clampTranspose (p.transpose);
    for (auto& s : p.steps)
        s = clampStep (s);
    return p;
}

// The line a new project starts with in pattern 1, so Play makes a sound
// straight away: a 16-step line in C minor with accents and slides.
inline Pattern starterPattern() noexcept
{
    //                     note oct  gate   accent slide
    constexpr Step line[16] { { 0, 0, true, true, false },
                              { 0, 0, true, false, false },
                              { 12, 0, true, false, true },
                              { 10, 0, true, false, false },
                              { 0, 0, false, false, false },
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
    }
    return p;
}

} // namespace basssynth
