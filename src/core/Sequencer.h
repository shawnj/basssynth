#pragma once

#include "Pattern.h"
#include "Timing.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>

namespace basssynth
{

// A note starting or ending inside an audio block, or the cutoff lane
// setting the filter cutoff at the start of a step. The sequencer makes the
// first three; a plugin adds the keys its host plays, at their exact frames.
struct NoteEvent
{
    enum class Type
    {
        noteOn,
        noteOff,
        cutoff,     // value: the lane's value 0..127, or kNoLaneValue to hand back to the knob
        keyOn,      // a key played live (note and accent)
        keyOff,     // a key let go (note)
        allOff      // lets go of every key and ends the note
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

// Where a host (a DAW) is in its song at the start of an audio block.
// Beats are quarter notes from the start of the song.
struct HostPosition
{
    double beat = 0.0;
    double bpm = static_cast<double> (kDefaultBpm);
    bool playing = false;
    bool looping = false;              // the host repeats loopStart..loopEnd
    double loopStart = 0.0, loopEnd = 0.0;
};

// The patterns plus the musical clock. The UI writes the patterns through the
// setters (atomics, safe from any thread); the audio thread calls advance()
// once per block. It holds every pattern slot, so the one that plays can be
// switched from any thread too, the audio thread included.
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
//
// Instead of its own clock it can follow a host's: call advanceWithHost()
// rather than advance(), and setBpm() and setPlaying() are not used.
class Sequencer
{
public:
    static constexpr double kGateFraction = 0.5; // how much of a step a note sounds without slide

    Sequencer()
    {
        for (auto& slot : slots)
        {
            for (auto& s : slot.steps)
                s.store (packStep ({}));
            for (auto& v : slot.lane)
                v.store (kNoLaneValue);
        }
    }

    // --- Any thread ------------------------------------------------------

    // Changes the pattern in a slot, or in the slot that plays.
    void setPattern (int index, const Pattern& pattern) noexcept
    {
        const auto p = clampPattern (pattern);
        auto& slot = slots[static_cast<std::size_t> (clampPatternIndex (index))];
        for (std::size_t i = 0; i < slot.steps.size(); ++i)
            slot.steps[i].store (packStep (p.steps[i]));
        // Store each step's value in force, so the audio thread need not search.
        for (int i = 0; i < kMaxSteps; ++i)
            slot.lane[static_cast<std::size_t> (i)].store (cutoffLaneValueAt (p, i));
        slot.length.store (p.length);
        slot.transpose.store (p.transpose);
        slot.laneSmooth.store (p.cutoffSmooth);
    }
    void setPattern (const Pattern& pattern) noexcept { setPattern (getCurrentPattern(), pattern); }

    // Which slot plays. A change is heard from the next step.
    void setCurrentPattern (int index) noexcept { currentSlot.store (clampPatternIndex (index)); }
    int getCurrentPattern() const noexcept { return currentSlot.load(); }

    // Off: the clock keeps running but the pattern does not play (for playing
    // from MIDI only).
    void setPatternOn (bool on) noexcept { patternOn.store (on); }
    bool isPatternOn() const noexcept { return patternOn.load(); }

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
        const auto n = static_cast<int64_t> (slots[static_cast<std::size_t> (currentSlot.load())].length.load());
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
            laneHeld = false;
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
        const int count = collect ({ blockStart, blockEnd, blockStart, beatsPerFrame, 0, numFrames }, events, 0, maxEvents);

        framesSinceAnchor += numFrames;
        beatPosition.store (blockEnd);
        return count;
    }

    // Same, but at a host's song position. The pattern lines up with beat 0 of
    // the song, so a step always falls at the same place in the song, wherever
    // playback started. Nothing plays before beat 0 (a count-in).
    //
    // When the host stops, the note that is playing ends and the cutoff goes
    // back to the knob. When it jumps or loops, a sliding note carries on only
    // if the jump goes from the start of one step to the start of another, so
    // a looped pattern slides over its seam and anything else ends cleanly.
    int advanceWithHost (const HostPosition& host, double sampleRate, int numFrames, NoteEvent* events, int maxEvents) noexcept
    {
        running.store (host.playing);

        if (! host.playing || numFrames <= 0 || sampleRate <= 0.0 || ! (host.bpm > 0.0))
        {
            hostContinues = false;
            return release (0, events, 0, maxEvents);
        }

        const double beatsPerFrame = host.bpm / 60.0 / sampleRate;

        // Look half a frame early, so a position that is a rounding error past
        // a step still plays it, and one just short of a loop end does not.
        const double early = 0.5 * beatsPerFrame;
        double from = host.beat - early;
        int count = 0;

        // Blocks that follow on from each other share an edge exactly, so
        // rounding or a tempo ramp never drops a step or plays it twice.
        if (hostContinues && host.beat > nextHostBeat - hostOverlap - kHostTolerance && host.beat < nextHostBeat + kHostTolerance)
            from = hostPlayedTo;
        else if (hostContinues)
            count = jump (hostPlayedTo, from, beatsPerFrame, 0, events, count, maxEvents);

        const double beatEnd = host.beat + numFrames * beatsPerFrame;
        const bool wraps = host.looping && host.loopEnd - host.loopStart > numFrames * beatsPerFrame
                        && host.beat < host.loopEnd && beatEnd > host.loopEnd;

        if (wraps)
        {
            // The loop ends inside this block: play up to it, then from its start.
            const int seam = std::min (numFrames - 1, static_cast<int> (std::ceil ((host.loopEnd - host.beat) / beatsPerFrame - 1.0e-6)));
            hostOverlap = beatEnd - host.loopEnd;
            nextHostBeat = host.loopStart + hostOverlap;
            hostPlayedTo = nextHostBeat - early;
            const double seamBeat = host.loopStart + (host.beat + seam * beatsPerFrame - host.loopEnd);
            count = collect ({ from, host.loopEnd - early, host.beat, beatsPerFrame, 0, numFrames }, events, count, maxEvents);
            count = jump (host.loopEnd - early, host.loopStart - early, beatsPerFrame, seam, events, count, maxEvents);
            count = collect ({ host.loopStart - early, hostPlayedTo, seamBeat, beatsPerFrame, seam, numFrames },
                             events, count, maxEvents);
        }
        else
        {
            hostOverlap = 0.0;
            nextHostBeat = beatEnd;
            hostPlayedTo = std::max (beatEnd - early, from);
            count = collect ({ from, hostPlayedTo, host.beat, beatsPerFrame, 0, numFrames }, events, count, maxEvents);
        }

        hostContinues = true;
        beatPosition.store (nextHostBeat);
        return count;
    }

private:
    // A stretch of beats to play inside a block.
    struct Span
    {
        double from, to;        // what falls at from <= beat < to happens here
        double frameBeat;       // the beat at firstFrame
        double beatsPerFrame;
        int firstFrame;
        int numFrames;          // of the whole block
    };

    struct Slot
    {
        std::array<std::atomic<uint32_t>, kMaxSteps> steps;
        std::array<std::atomic<int>, kMaxSteps> lane; // the cutoff value in force on each step
        std::atomic<int> length { kDefaultSteps };
        std::atomic<int> transpose { 0 };
        std::atomic<int> laneSmooth { 0 };
    };

    // Writes everything the pattern does inside span, in time order.
    int collect (const Span& span, NoteEvent* events, int count, int maxEvents) noexcept
    {
        if (! patternOn.load())
            return release (span.firstFrame, events, count, maxEvents);

        const auto& slot = slots[static_cast<std::size_t> (currentSlot.load())];
        const auto numSteps = static_cast<int64_t> (slot.length.load());
        const int shift = slot.transpose.load();
        const double swing = swingAmount.load();

        auto frameFor = [&] (double at)
        {
            // The small epsilon absorbs rounding in the accumulated beat
            // position, so an event due at frame 6000 lands on 6000, not 5999.
            const int offset = span.firstFrame + static_cast<int> (std::floor ((at - span.frameBeat) / span.beatsPerFrame + 1.0e-6));
            return std::clamp (offset, span.firstFrame, span.numFrames - 1);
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
        auto k = static_cast<int64_t> (std::floor (span.from / kStepBeats)) - 1;
        if (k < 0) k = 0;

        for (; static_cast<double> (k) * kStepBeats < span.to; ++k)
        {
            const int index = static_cast<int> (k % numSteps);
            const auto step = unpackStep (slot.steps[static_cast<std::size_t> (index)].load());
            const auto next = unpackStep (slot.steps[static_cast<std::size_t> ((k + 1) % numSteps)].load());
            const double start = swungStepBeat (k, swing);
            // The gate is a fraction of the step as it is actually heard: with
            // swing the first step of a pair is longer and the second shorter,
            // and the notes follow, which is what makes the long-short swing feel.
            const double end = start + kGateFraction * (swungStepBeat (k + 1, swing) - start);

            if (start >= span.from && start < span.to)
            {
                NoteEvent automation;
                automation.offset = frameFor (start);
                automation.type = NoteEvent::Type::cutoff;
                automation.step = index;
                automation.value = slot.lane[static_cast<std::size_t> (index)].load();
                // Smooth stretches the glide over part of the step as heard.
                const double stepFrames = (swungStepBeat (k + 1, swing) - start) / span.beatsPerFrame;
                automation.rampFrames = static_cast<int> (stepFrames * slot.laneSmooth.load() / kMaxLaneSmooth);
                laneHeld = automation.value != kNoLaneValue;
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
            if (end >= span.from && end < span.to && gateHeld && ! holds)
            {
                emit ({ frameFor (end), NoteEvent::Type::noteOff, 0, false, false, index });
                gateHeld = false;
            }
        }
        return count;
    }

    // Ends the pattern's note and hands the cutoff back to the knob.
    int release (int offset, NoteEvent* events, int count, int maxEvents) noexcept
    {
        if (gateHeld && count < maxEvents)
            events[count++] = { offset, NoteEvent::Type::noteOff };
        if (laneHeld && count < maxEvents)
            events[count++] = { offset, NoteEvent::Type::cutoff };
        gateHeld = laneHeld = false;
        return count;
    }

    // The host went from one beat straight to another.
    int jump (double from, double to, double beatsPerFrame, int offset, NoteEvent* events, int count, int maxEvents) noexcept
    {
        if (gateHeld && ! (isStepStart (from, beatsPerFrame) && isStepStart (to, beatsPerFrame)))
        {
            if (count < maxEvents)
                events[count++] = { offset, NoteEvent::Type::noteOff };
            gateHeld = false;
        }
        return count;
    }

    // True if a step starts within two frames of beat.
    bool isStepStart (double beat, double beatsPerFrame) const noexcept
    {
        const double swing = swingAmount.load();
        const auto nearest = static_cast<int64_t> (std::floor (beat / kStepBeats + 0.5));
        for (auto k = nearest - 1; k <= nearest; ++k)
            if (std::abs (swungStepBeat (k, swing) - beat) <= 2.0 * beatsPerFrame)
                return true;
        return false;
    }

    double beatAt (int64_t frames) const noexcept
    {
        return anchorBeat + static_cast<double> (frames) * anchorBeatsPerFrame;
    }

    std::array<Slot, kNumPatterns> slots;
    std::atomic<int> currentSlot { 0 };
    std::atomic<double> swingAmount { kStraightSwing };
    std::atomic<double> tempo { static_cast<double> (kDefaultBpm) };
    std::atomic<bool> running { false }, resetRequested { false }, patternOn { true };
    std::atomic<double> beatPosition { 0.0 };
    // Audio thread only.
    double anchorBeat = 0.0;
    double anchorBeatsPerFrame = 0.0;
    int64_t framesSinceAnchor = 0;
    bool gateHeld = false; // the pattern is holding a note
    bool laneHeld = false; // the cutoff lane is in charge

    // Following a host (audio thread only). A block carries on from the last
    // one if it starts within the tolerance of where that one ended; anything
    // else is a jump. After a loop wrapped inside a block, a host may still
    // report the loop start next, up to hostOverlap beats back.
    static constexpr double kHostTolerance = 0.01; // beats
    bool hostContinues = false;
    double nextHostBeat = 0.0, hostPlayedTo = 0.0, hostOverlap = 0.0;
};

} // namespace basssynth
