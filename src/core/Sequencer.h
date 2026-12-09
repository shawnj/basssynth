#pragma once

#include "Pattern.h"
#include "Timing.h"

#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>

namespace basssynth
{

// A note starting or ending inside an audio block, or the cutoff lane
// setting the filter cutoff at the start of a step.
struct NoteEvent
{
    enum class Type
    {
        noteOn,
        noteOff,
        cutoff      // value: the lane's value 0..127, or kNoLaneValue to hand back to the knob
    };

    int offset = 0;          // frame within the block
    Type type = Type::noteOn;
    int note = 0;            // MIDI note (note-on only)
    bool accent = false;     // note-on only
    bool legato = false;     // note-on only: glide from the held note without restarting the envelopes
    int step = -1;           // pattern step, or -1 for a live note
    int value = kNoLaneValue; // cutoff only
    int rampFrames = 0;       // cutoff only: glide there over this many frames (0 = the usual ~10 ms)
};

// The pattern plus the musical clock. The UI writes the pattern through the
// setters (atomics, safe from any thread); the audio thread calls advance()
// once per block.
//
// Each step with its gate on starts a note at the step and ends it halfway
// through (the gate time; with swing, halfway through the swung step). A step with slide keeps its note held into the
// next step, so the next note glides in without a new attack; if the next
// step is a rest, the note ends when the rest starts. A tied step starts no
// note: the note before it stays held through it, so ties make longer notes.
//
// At the start of every step the sequencer also says what the cutoff lane
// wants (a cutoff event, before the step's note), so the lane is heard from
// the first step and an empty lane hands the cutoff back to the knob.
//
// The clock runs in beats, not samples, so changing the BPM while playing
// keeps the pattern in phase instead of jumping.
class Sequencer
{
public:
    static constexpr double kGateFraction = 0.5; // how much of a step a note sounds without slide

    Sequencer()
    {
        for (auto& s : steps)
            s.store (packStep ({}));
        for (auto& v : lane)
            v.store (kNoLaneValue);
    }

    // --- Any thread ------------------------------------------------------

    void setPattern (const Pattern& pattern) noexcept
    {
        const auto p = clampPattern (pattern);
        for (std::size_t i = 0; i < steps.size(); ++i)
            steps[i].store (packStep (p.steps[i]));
        // Store each step's value in force, so the audio thread need not search.
        for (int i = 0; i < kMaxSteps; ++i)
            lane[static_cast<std::size_t> (i)].store (cutoffLaneValueAt (p, i));
        length.store (p.length);
        transpose.store (p.transpose);
        laneSmooth.store (p.cutoffSmooth);
    }

    void setSwing (double swing) noexcept { swingAmount.store (clampSwing (swing)); }
    double getSwing() const noexcept { return swingAmount.load(); }

    void setBpm (double bpm) noexcept { tempo.store (clampBpm (bpm)); }
    void setPlaying (bool shouldPlay) noexcept
    {
        if (shouldPlay)
            resetRequested.store (true);
        running.store (shouldPlay);
    }

    bool isPlaying() const noexcept { return running.load(); }

    // Beats since Play, for the UI playhead.
    double getBeatPosition() const noexcept { return beatPosition.load(); }

    // Which step of the pattern is playing at a beat position (a swung step
    // starts when it sounds, not on the straight grid).
    int stepAt (double beats) const noexcept
    {
        const auto n = static_cast<int64_t> (length.load());
        auto k = static_cast<int64_t> (std::floor (beats / kStepBeats));
        if (beats < swungStepBeat (k, swingAmount.load()))
            --k;
        return static_cast<int> (((k % n) + n) % n);
    }

    // --- Audio thread ------------------------------------------------------

    // Finds the note starts and ends inside the next numFrames frames, writes
    // up to maxEvents of them (in time order) into events, and advances the
    // clock. Returns the number of events written.
    //
    // An event at beat b fires in the block where blockStart <= b < blockEnd,
    // so an event on a block boundary fires exactly once.
    int advance (double sampleRate, int numFrames, NoteEvent* events, int maxEvents) noexcept
    {
        if (resetRequested.exchange (false))
        {
            anchorBeat = 0.0;
            framesSinceAnchor = 0;
            anchorBeatsPerFrame = 0.0;
            gateHeld = false;
        }

        if (! running.load() || numFrames <= 0 || sampleRate <= 0.0)
            return 0;

        // Beat positions are computed from an integer frame count since the
        // last tempo change, so rounding never accumulates block by block.
        const double beatsPerFrame = tempo.load() / 60.0 / sampleRate;
        if (std::abs (beatsPerFrame - anchorBeatsPerFrame) > 1.0e-15)
        {
            anchorBeat = beatAt (framesSinceAnchor);
            framesSinceAnchor = 0;
            anchorBeatsPerFrame = beatsPerFrame;
        }

        const double blockStart = beatAt (framesSinceAnchor);
        const double blockEnd = beatAt (framesSinceAnchor + numFrames);
        const auto numSteps = static_cast<int64_t> (length.load());
        const int shift = transpose.load();
        const double swing = swingAmount.load();
        int count = 0;

        auto frameFor = [&] (double at)
        {
            // The small epsilon absorbs rounding in the accumulated beat
            // position, so an event due at frame 6000 lands on 6000, not 5999.
            int offset = static_cast<int> (std::floor ((at - blockStart) / beatsPerFrame + 1.0e-6));
            return offset < 0 ? 0 : (offset >= numFrames ? numFrames - 1 : offset);
        };
        auto emit = [&] (const NoteEvent& e)
        {
            if (count < maxEvents)
                events[count++] = e;
        };

        // Swing only ever delays a step, by at most half a step, and the gate
        // ends before the next step starts, so everything about step k happens
        // in [k, k + 1.5) steps. Start one step early to catch the end of a note
        // from before the block. Events come out in time order: the start of
        // step k, its end, then step k + 1.
        auto k = static_cast<int64_t> (std::floor (blockStart / kStepBeats)) - 1;
        if (k < 0) k = 0;

        for (; static_cast<double> (k) * kStepBeats < blockEnd; ++k)
        {
            const int index = static_cast<int> (k % numSteps);
            const auto step = unpackStep (steps[static_cast<std::size_t> (index)].load());
            const auto next = unpackStep (steps[static_cast<std::size_t> ((k + 1) % numSteps)].load());
            const double start = swungStepBeat (k, swing);
            // The gate is a fraction of the step as it is actually heard: with
            // swing the first step of a pair is longer and the second shorter,
            // and the notes follow, which is what makes the long-short swing feel.
            const double end = start + kGateFraction * (swungStepBeat (k + 1, swing) - start);

            if (start >= blockStart && start < blockEnd)
            {
                NoteEvent automation;
                automation.offset = frameFor (start);
                automation.type = NoteEvent::Type::cutoff;
                automation.step = index;
                automation.value = lane[static_cast<std::size_t> (index)].load();
                // Smooth stretches the glide over part of the step as heard.
                const double stepFrames = (swungStepBeat (k + 1, swing) - start) / beatsPerFrame;
                automation.rampFrames = static_cast<int> (stepFrames * laneSmooth.load() / kMaxLaneSmooth);
                emit (automation);

                if (step.tie)
                {
                    // Carries on whatever is held; after a rest it stays silent.
                }
                else if (step.gate)
                {
                    // A note held by the previous step's slide glides into this one.
                    emit ({ frameFor (start), NoteEvent::Type::noteOn, midiNoteFor (step, shift), step.accent, gateHeld, index });
                    gateHeld = true;
                }
                else if (gateHeld)
                {
                    emit ({ frameFor (start), NoteEvent::Type::noteOff, 0, false, false, index });
                    gateHeld = false;
                }
            }

            // The note is held past the gate time by a slide, or by a tie on the next step.
            const bool holds = (step.isActive() && step.slide) || next.tie;
            if (end >= blockStart && end < blockEnd && gateHeld && ! holds)
            {
                emit ({ frameFor (end), NoteEvent::Type::noteOff, 0, false, false, index });
                gateHeld = false;
            }
        }

        framesSinceAnchor += numFrames;
        beatPosition.store (blockEnd);
        return count;
    }

private:
    double beatAt (int64_t frames) const noexcept
    {
        return anchorBeat + static_cast<double> (frames) * anchorBeatsPerFrame;
    }

    std::array<std::atomic<uint32_t>, kMaxSteps> steps;
    std::array<std::atomic<int>, kMaxSteps> lane; // the cutoff value in force on each step
    std::atomic<int> length { kDefaultSteps };
    std::atomic<int> transpose { 0 };
    std::atomic<int> laneSmooth { 0 };
    std::atomic<double> swingAmount { kStraightSwing };
    std::atomic<double> tempo { static_cast<double> (kDefaultBpm) };
    std::atomic<bool> running { false }, resetRequested { false };
    std::atomic<double> beatPosition { 0.0 };
    // Audio thread only.
    double anchorBeat = 0.0;
    double anchorBeatsPerFrame = 0.0;
    int64_t framesSinceAnchor = 0;
    bool gateHeld = false;
};

} // namespace basssynth
