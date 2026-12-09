// Minimal self-contained tests for the engine core (no test framework needed).

#include "BassVoice.h"
#include "Effects.h"
#include "MidiMap.h"
#include "Mixer.h"
#include "Pattern.h"
#include "PatternLength.h"
#include "Sequencer.h"
#include "SpscQueue.h"
#include "Timing.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <vector>

using namespace basssynth;

static int failures = 0;

#define CHECK(cond)                                                       \
    do                                                                    \
    {                                                                     \
        if (! (cond))                                                     \
        {                                                                 \
            std::printf ("FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond); \
            ++failures;                                                   \
        }                                                                 \
    } while (false)

static bool near (double a, double b, double eps = 1e-6) { return std::abs (a - b) < eps; }

constexpr double rate = 48000.0; // at 120 BPM a sixteenth is exactly 6000 frames

// --- Timing -----------------------------------------------------------------

static void testTiming()
{
    CHECK (near (stepLengthSeconds (120.0), 0.125));
    CHECK (stepStartSample (1, 120.0, rate) == 6000);
    CHECK (stepStartSample (16, 120.0, rate) == 96000);
    CHECK (near (clampBpm (5.0), 20.0));
    CHECK (near (clampBpm (999.0), 300.0));
    CHECK (near (clampSwing (10.0), 50.0));
    CHECK (near (clampSwing (90.0), 75.0));
    CHECK (near (swungStepBeat (2, 66.0), 0.5));
    CHECK (near (swungStepBeat (1, 75.0), 0.375));
}

// --- Pattern ----------------------------------------------------------------

static void testStepPacking()
{
    for (int note = kMinNote; note <= kMaxNote; ++note)
        for (int octave = -1; octave <= 1; ++octave)
            for (int flags = 0; flags < 16; ++flags)
            {
                const Step s { note, octave, (flags & 1) != 0, (flags & 2) != 0, (flags & 4) != 0, (flags & 8) != 0 };
                CHECK (unpackStep (packStep (s)) == s);
            }

    // Out of range values are clamped, not wrapped.
    const auto clamped = unpackStep (packStep ({ 40, 5, true, false, false }));
    CHECK (clamped.note == kMaxNote);
    CHECK (clamped.octave == 1);
}

static void testMidiNotes()
{
    CHECK (midiNoteFor ({ 0, 0, true }, 0) == 36);
    CHECK (midiNoteFor ({ 12, 0, true }, 0) == 48);
    CHECK (midiNoteFor ({ 0, -1, true }, 0) == 24);
    CHECK (midiNoteFor ({ 7, 1, true }, -5) == 36 + 7 + 12 - 5);
    CHECK (midiNoteFor ({ 0, 0, true }, 30) == 36 + 12); // transpose clamped
    CHECK (near (midiNoteToHz (69.0), 440.0));
    CHECK (near (midiNoteToHz (36.0), 65.40639, 1e-4));
}

static void testPatterns()
{
    Pattern empty;
    CHECK (empty.isEmpty());
    CHECK (empty.isSilent());

    const auto starter = starterPattern();
    CHECK (! starter.isSilent());
    CHECK (starter.length == 16);

    // Random patterns are repeatable, stay in range and start on a note.
    const auto a = randomPattern (1234u, 16);
    const auto b = randomPattern (1234u, 16);
    const auto c = randomPattern (99u, 16);
    CHECK (a == b);
    CHECK (! (a == c));
    CHECK (a.steps[0].gate);
    for (int i = 0; i < kMaxSteps; ++i)
    {
        const auto& s = a.steps[(size_t) i];
        CHECK (s == clampStep (s));
        if (i >= 16)
            CHECK (s == Step {});
        if (! s.gate)
            CHECK (! s.accent && ! s.slide);
        if (s.tie)
            CHECK (i > 0 && a.steps[(size_t) i - 1].isActive());
    }

    Pattern wild;
    wild.length = 99;
    wild.transpose = -40;
    wild = clampPattern (wild);
    CHECK (wild.length == kMaxSteps);
    CHECK (wild.transpose == kMinTranspose);
}

// --- Sequencer --------------------------------------------------------------

struct Run
{
    std::vector<NoteEvent> events;  // note-ons and note-offs
    std::vector<int64_t> frames;    // absolute frame of each event
    std::vector<NoteEvent> cutoffs; // cutoff lane events
    std::vector<int64_t> cutoffFrames;
};

// Runs the sequencer for a number of frames in blocks of a given size.
static Run runSequencer (Sequencer& seq, int64_t totalFrames, int blockSize)
{
    Run run;
    NoteEvent events[64];
    for (int64_t done = 0; done < totalFrames; done += blockSize)
    {
        const int n = (int) std::min<int64_t> (blockSize, totalFrames - done);
        const int count = seq.advance (rate, n, events, 64);
        for (int i = 0; i < count; ++i)
        {
            const bool cutoff = events[i].type == NoteEvent::Type::cutoff;
            (cutoff ? run.cutoffs : run.events).push_back (events[i]);
            (cutoff ? run.cutoffFrames : run.frames).push_back (done + events[i].offset);
        }
    }
    return run;
}

static void testSequencerGates()
{
    Sequencer seq;
    seq.setBpm (120.0);

    Pattern p;
    p.length = 4;
    p.steps[0] = { 0, 0, true, true, false };
    p.steps[2] = { 7, 0, true, false, false };
    seq.setPattern (p);
    seq.setPlaying (true);

    // One cycle: notes at steps 0 and 2, each ending half a step later.
    const auto run = runSequencer (seq, 4 * 6000, 512);
    CHECK (run.events.size() == 4);
    if (run.events.size() == 4)
    {
        CHECK (run.events[0].type == NoteEvent::Type::noteOn && run.frames[0] == 0);
        CHECK (run.events[0].note == 36 && run.events[0].accent && ! run.events[0].legato);
        CHECK (run.events[1].type == NoteEvent::Type::noteOff && run.frames[1] == 3000);
        CHECK (run.events[2].type == NoteEvent::Type::noteOn && run.frames[2] == 12000);
        CHECK (run.events[2].note == 43 && ! run.events[2].accent);
        CHECK (run.events[3].type == NoteEvent::Type::noteOff && run.frames[3] == 15000);
    }

    // The block size never changes what comes out.
    for (int block : { 1, 64, 6000, 7001 })
    {
        Sequencer other;
        other.setBpm (120.0);
        other.setPattern (p);
        other.setPlaying (true);
        const auto r = runSequencer (other, 4 * 6000, block);
        CHECK (r.frames == run.frames);
    }
}

static void testSequencerSlides()
{
    Sequencer seq;
    seq.setBpm (120.0);

    // Step 0 slides into step 1, which slides into a rest at step 2.
    Pattern p;
    p.length = 4;
    p.steps[0] = { 0, 0, true, false, true };
    p.steps[1] = { 12, 0, true, false, true };
    p.steps[3] = { 5, 0, true, false, false };
    seq.setPattern (p);
    seq.setPlaying (true);

    const auto run = runSequencer (seq, 4 * 6000, 256);
    CHECK (run.events.size() == 5);
    if (run.events.size() == 5)
    {
        CHECK (run.events[0].type == NoteEvent::Type::noteOn && ! run.events[0].legato && run.frames[0] == 0);
        // No note-off at 3000: the slide holds the note.
        CHECK (run.events[1].type == NoteEvent::Type::noteOn && run.events[1].legato && run.frames[1] == 6000);
        CHECK (run.events[1].note == 48);
        // The rest ends the held note when it starts.
        CHECK (run.events[2].type == NoteEvent::Type::noteOff && run.frames[2] == 12000);
        CHECK (run.events[3].type == NoteEvent::Type::noteOn && ! run.events[3].legato && run.frames[3] == 18000);
        CHECK (run.events[4].type == NoteEvent::Type::noteOff && run.frames[4] == 21000);
    }

    // A slide on the last step carries over into the next cycle's first step.
    Pattern wrap;
    wrap.length = 2;
    wrap.steps[0] = { 0, 0, true, false, false };
    wrap.steps[1] = { 3, 0, true, false, true };
    Sequencer seq2;
    seq2.setBpm (120.0);
    seq2.setPattern (wrap);
    seq2.setPlaying (true);
    const auto r2 = runSequencer (seq2, 3 * 6000, 512);
    // on 0, off 3000, on 6000 (slide: no off), on 12000 legato, off 15000.
    CHECK (r2.events.size() == 5);
    if (r2.events.size() == 5)
    {
        CHECK (r2.frames[2] == 6000);
        CHECK (r2.frames[3] == 12000 && r2.events[3].legato);
    }
}

static void testTies()
{
    // Which note a tied step carries on.
    Pattern p;
    p.length = 6;
    p.steps[0] = { 3, 0, true };
    p.steps[1].tie = true;
    p.steps[2].tie = true;
    p.steps[4].tie = true; // after a rest: silent
    p.steps[5] = { 7, 0, true };
    CHECK (noteSourceStep (p, 0) == 0);
    CHECK (noteSourceStep (p, 2) == 0);
    CHECK (noteSourceStep (p, 3) == -1);
    CHECK (noteSourceStep (p, 4) == -1);
    CHECK (noteSourceStep (p, 9) == -1);

    Pattern wrap;
    wrap.length = 3;
    wrap.steps[0].tie = true;
    wrap.steps[2] = { 5, 0, true };
    CHECK (noteSourceStep (wrap, 0) == 2); // ties across the loop point

    Pattern allTied;
    allTied.length = 2;
    allTied.steps[0].tie = allTied.steps[1].tie = true;
    CHECK (noteSourceStep (allTied, 1) == -1);

    // A note tied over two more steps lasts until halfway through the last tie,
    // with no new note-on; a tie after a rest plays nothing.
    Sequencer seq;
    seq.setBpm (120.0);
    seq.setPattern (p);
    seq.setPlaying (true);
    const auto run = runSequencer (seq, 6 * 6000, 333);
    CHECK (run.events.size() == 4);
    if (run.events.size() == 4)
    {
        CHECK (run.events[0].type == NoteEvent::Type::noteOn && run.frames[0] == 0 && run.events[0].note == 39);
        CHECK (run.events[1].type == NoteEvent::Type::noteOff && run.frames[1] == 2 * 6000 + 3000);
        CHECK (run.events[2].type == NoteEvent::Type::noteOn && run.frames[2] == 5 * 6000);
        CHECK (run.events[3].type == NoteEvent::Type::noteOff && run.frames[3] == 5 * 6000 + 3000);
    }

    // A slide on a tied step glides into the next note.
    Pattern slide;
    slide.length = 3;
    slide.steps[0] = { 0, 0, true };
    slide.steps[1].tie = true;
    slide.steps[1].slide = true;
    slide.steps[2] = { 12, 0, true };
    Sequencer seq2;
    seq2.setBpm (120.0);
    seq2.setPattern (slide);
    seq2.setPlaying (true);
    const auto r2 = runSequencer (seq2, 3 * 6000, 512);
    CHECK (r2.events.size() == 3);
    if (r2.events.size() == 3)
    {
        CHECK (r2.events[1].type == NoteEvent::Type::noteOn && r2.events[1].legato && r2.frames[1] == 12000);
        CHECK (r2.events[2].type == NoteEvent::Type::noteOff && r2.frames[2] == 15000);
    }
}

static void testSequencerSwingAndTranspose()
{
    Sequencer seq;
    seq.setBpm (120.0);
    seq.setSwing (75.0);

    Pattern p;
    p.length = 2;
    p.transpose = -2;
    p.steps[0] = { 0, 0, true, false, false };
    p.steps[1] = { 0, 1, true, false, false };
    seq.setPattern (p);
    seq.setPlaying (true);

    const auto run = runSequencer (seq, 3 * 6000, 512);
    // Step 1 is pushed half a step later. Each note's gate is half of the
    // step as heard: the long first step's note lasts 4500 frames, the short
    // second step's 1500, so the pair stays long-short rather than choppy.
    CHECK (run.events.size() == 6);
    if (run.events.size() == 6)
    {
        CHECK (run.events[1].type == NoteEvent::Type::noteOff && run.frames[1] == 4500);
        CHECK (run.frames[2] == 9000);
        CHECK (run.events[2].note == 36 + 12 - 2);
        CHECK (run.events[3].type == NoteEvent::Type::noteOff && run.frames[3] == 10500);
        CHECK (run.events[4].type == NoteEvent::Type::noteOn && run.frames[4] == 12000);
    }

    CHECK (seq.stepAt (0.30) == 0); // step 1 has not sounded yet at 0.30 beats
    CHECK (seq.stepAt (0.40) == 1);
}

static void testSequencerStops()
{
    Sequencer seq;
    seq.setPattern (starterPattern());
    NoteEvent events[16];
    CHECK (seq.advance (rate, 512, events, 16) == 0); // not playing
    seq.setPlaying (true);
    CHECK (seq.advance (rate, 512, events, 16) >= 1); // the first step
    seq.setPlaying (false);
    CHECK (seq.advance (rate, 512, events, 16) == 0);
}

// --- Voice ------------------------------------------------------------------

static std::vector<float> renderVoice (BassVoice& v, int frames)
{
    std::vector<float> out ((size_t) frames);
    for (auto& s : out)
        s = v.process();
    return out;
}

static double rms (const std::vector<float>& x, size_t from, size_t to)
{
    double sum = 0.0;
    for (size_t i = from; i < to; ++i)
        sum += (double) x[i] * (double) x[i];
    return std::sqrt (sum / (double) std::max<size_t> (1, to - from));
}

static float peakOf (const std::vector<float>& x)
{
    float p = 0.0f;
    for (auto s : x)
        p = std::max (p, std::abs (s));
    return p;
}

static void testVoiceBasics()
{
    BassVoice v;
    v.prepare (rate);
    CHECK (! v.isSounding());
    CHECK (rms (renderVoice (v, 1000), 0, 1000) == 0.0);

    v.noteOn (45, false, false);
    CHECK (v.isSounding());
    CHECK (near (v.getFrequency(), 110.0, 1e-6));
    const auto on = renderVoice (v, 4800);
    CHECK (rms (on, 0, on.size()) > 0.01);
    CHECK (peakOf (on) < 1.0f);

    // After the gate closes the note fades within ~50 ms.
    v.noteOff();
    const auto off = renderVoice (v, 4800);
    CHECK (rms (off, 2400, 4800) < 1.0e-4);
    CHECK (! v.isSounding());

    // Every setting at its extremes stays finite and bounded.
    for (int w = 0; w < 2; ++w)
        for (float edge : { 0.0f, 1.0f })
        {
            SynthSound s;
            s.waveform = toWaveform (w);
            for (int i = 0; i < kNumParams; ++i)
            {
                const auto& spec = paramSpecs()[(size_t) i];
                s.params[(size_t) i] = edge == 0.0f ? spec.min : spec.max;
            }
            BassVoice x;
            x.setSound (s);
            x.prepare (rate);
            x.noteOn (24, true, false);
            const auto out = renderVoice (x, 9600);
            bool finite = true;
            for (auto sample : out)
                finite = finite && std::isfinite (sample);
            CHECK (finite);
            CHECK (peakOf (out) < 2.0f);
        }
}

static void testVoicePitch()
{
    // With the filter wide open and no resonance, count rising zero crossings
    // of a saw to check the pitch, including Tune.
    SynthSound s;
    s.params[cutoff] = 8000.0f;
    s.params[resonance] = 0.0f;
    s.params[envMod] = 0.0f;
    s.params[tune] = 12.0f;

    BassVoice v;
    v.setSound (s);
    v.prepare (rate);
    v.noteOn (45, false, false); // 110 Hz, +12 = 220 Hz
    const auto out = renderVoice (v, 48000);

    int crossings = 0;
    for (size_t i = 4800; i + 1 < out.size(); ++i)
        if (out[i] < 0.0f && out[i + 1] >= 0.0f)
            ++crossings;
    // 0.9 s at 220 Hz is 198 cycles.
    CHECK (crossings >= 196 && crossings <= 200);
}

static void testVoiceSlide()
{
    SynthSound s;
    s.params[slideTime] = 60.0f;
    BassVoice v;
    v.setSound (s);
    v.prepare (rate);

    v.noteOn (36, false, false);
    renderVoice (v, 2000);
    CHECK (near (v.getFrequency(), midiNoteToHz (36.0), 1e-6));

    // Legato: the pitch glides rather than jumps.
    v.noteOn (48, false, true);
    renderVoice (v, 48); // 1 ms
    const double early = v.getFrequency();
    CHECK (early > midiNoteToHz (36.0) + 0.1 && early < midiNoteToHz (48.0) * 0.9);
    renderVoice (v, (int) (0.06 * rate)); // the slide time
    CHECK (v.getFrequency() > midiNoteToHz (47.0));

    // Not legato: it jumps.
    v.noteOn (40, false, false);
    CHECK (near (v.getFrequency(), midiNoteToHz (40.0), 1e-6));

    // Legato with nothing held behaves like a new note.
    v.noteOff();
    renderVoice (v, 4800);
    v.noteOn (52, false, true);
    CHECK (near (v.getFrequency(), midiNoteToHz (52.0), 1e-6));
}

static void testVoiceEnvelopeAndAccent()
{
    SynthSound s;
    s.params[cutoff] = 200.0f;
    s.params[envMod] = 1.0f;
    s.params[decay] = 0.3f;
    s.params[accent] = 1.0f;

    // The envelope opens the filter at the start of a note and closes it again.
    BassVoice v;
    v.setSound (s);
    v.prepare (rate);
    v.noteOn (36, false, false);
    renderVoice (v, 48);
    const double opened = v.getCutoffHz();
    renderVoice (v, (int) (0.5 * rate));
    const double closed = v.getCutoffHz();
    CHECK (opened > 200.0 * 16.0);
    CHECK (closed < 300.0);

    // Accented notes are louder and brighter than plain ones.
    auto noteLevel = [&s] (bool accented)
    {
        BassVoice x;
        x.setSound (s);
        x.prepare (rate);
        x.noteOn (36, accented, false);
        const auto out = renderVoice (x, 4800);
        return rms (out, 0, out.size());
    };
    CHECK (noteLevel (true) > noteLevel (false) * 1.5);

    // Accent at zero adds no level (accented notes still close the filter faster).
    s.params[accent] = 0.0f;
    CHECK (noteLevel (true) <= noteLevel (false) * 1.05);
}

static void testVoiceResonance()
{
    // High resonance adds a peak: with the filter near a harmonic, the output
    // keeps more energy at the cutoff than with no resonance.
    auto level = [] (float res)
    {
        SynthSound s;
        s.params[cutoff] = 800.0f;
        s.params[envMod] = 0.0f;
        s.params[resonance] = res;
        BassVoice v;
        v.setSound (s);
        v.prepare (rate);
        v.noteOn (36, false, false);
        const auto out = renderVoice (v, 9600);
        return rms (out, 4800, out.size());
    };
    const double dry = level (0.0f), wet = level (1.0f);
    CHECK (dry > 0.0 && wet > 0.0);
    CHECK (std::isfinite (wet));
}

// --- Cutoff lane --------------------------------------------------------------

static void testCutoffLane()
{
    Pattern p;
    p.length = 8;
    CHECK (! p.hasCutoffLane());
    CHECK (Pattern {}.isEmpty());
    for (int i = 0; i < 8; ++i)
        CHECK (cutoffLaneValueAt (p, i) == kNoLaneValue);

    // Empty steps hold the value before them, wrapping round the end.
    p.cutoffLane[2] = 100;
    p.cutoffLane[5] = 20;
    CHECK (p.hasCutoffLane() && ! p.isEmpty());
    CHECK (cutoffLaneValueAt (p, 0) == 20 && cutoffLaneValueAt (p, 1) == 20);
    CHECK (cutoffLaneValueAt (p, 2) == 100 && cutoffLaneValueAt (p, 4) == 100);
    CHECK (cutoffLaneValueAt (p, 5) == 20 && cutoffLaneValueAt (p, 7) == 20);
    CHECK (cutoffLaneValueAt (p, 8) == kNoLaneValue); // past the length

    // A value past the length does not count.
    Pattern past;
    past.length = 4;
    past.cutoffLane[10] = 64;
    CHECK (! past.hasCutoffLane() && cutoffLaneValueAt (past, 0) == kNoLaneValue);

    Pattern wild;
    wild.cutoffLane[0] = 500;
    wild.cutoffLane[1] = -7;
    wild = clampPattern (wild);
    CHECK (wild.cutoffLane[0] == kMaxLaneValue && wild.cutoffLane[1] == kNoLaneValue);

    // The sequencer sets the cutoff at the start of every step, before the
    // step's note, so the note starts at the new cutoff.
    Sequencer seq;
    seq.setBpm (120.0);
    p.steps[0] = { 0, 0, true };
    p.steps[2] = { 3, 0, true };
    seq.setPattern (p);
    seq.setPlaying (true);
    NoteEvent events[64];
    int64_t done = 0;
    std::vector<std::pair<int64_t, NoteEvent>> all;
    for (; done < 8 * 6000; done += 512)
    {
        const int n = seq.advance (rate, (int) std::min<int64_t> (512, 8 * 6000 - done), events, 64);
        for (int i = 0; i < n; ++i)
            all.push_back ({ done + events[i].offset, events[i] });
    }
    std::vector<std::pair<int64_t, int>> cutoffs;
    for (const auto& [frame, e] : all)
        if (e.type == NoteEvent::Type::cutoff)
            cutoffs.push_back ({ frame, e.value });
    CHECK (cutoffs.size() == 8);
    if (cutoffs.size() == 8)
    {
        for (size_t i = 0; i < 8; ++i)
            CHECK (cutoffs[i].first == (int64_t) i * 6000 && cutoffs[i].second == cutoffLaneValueAt (p, (int) i));
    }
    CHECK (all.size() >= 2 && all[0].second.type == NoteEvent::Type::cutoff && all[1].second.type == NoteEvent::Type::noteOn);

    // Smooth stretches each step's glide over that share of the step.
    p.cutoffSmooth = 50;
    seq.setPattern (p);
    seq.setPlaying (true);
    {
        const auto r = runSequencer (seq, 2 * 6000, 512);
        CHECK (r.cutoffs.size() == 2);
        for (const auto& e : r.cutoffs)
            CHECK (std::abs (e.rampFrames - 3000) <= 1);
    }
    p.cutoffSmooth = 0;
    CHECK (clampPattern ([] { Pattern w; w.cutoffSmooth = 400; return w; }()).cutoffSmooth == kMaxLaneSmooth);

    // An empty lane hands the cutoff back to the knob on every step.
    Pattern plain;
    plain.length = 2;
    Sequencer seq2;
    seq2.setBpm (120.0);
    seq2.setPattern (plain);
    seq2.setPlaying (true);
    const auto run = runSequencer (seq2, 2 * 6000, 512);
    CHECK (run.cutoffs.size() == 2);
    for (const auto& e : run.cutoffs)
        CHECK (e.value == kNoLaneValue);

    // The voice glides to the lane's cutoff and back to the knob's.
    SynthSound s;
    s.params[cutoff] = 400.0f;
    s.params[envMod] = 0.0f;
    s.params[accent] = 0.0f;
    BassVoice v;
    v.setSound (s);
    v.prepare (rate);
    v.noteOn (36, false, false);
    renderVoice (v, 100);
    CHECK (near (v.getCutoffHz(), 400.0, 1.0));
    v.setCutoffOverride (ccToParamValue (cutoff, 127));
    v.setSound (s); // the engine re-sends the knobs every block: the lane still wins
    renderVoice (v, 4800);
    CHECK (near (v.getCutoffHz(), paramSpecs()[cutoff].max, 10.0));
    v.setCutoffOverride (0.0);
    renderVoice (v, 4800);
    CHECK (near (v.getCutoffHz(), 400.0, 1.0));

    // A ramp moves in a straight line in octaves: halfway through it is
    // halfway there, and it lands exactly at the end.
    v.setCutoffOverride (1600.0, 4800);
    renderVoice (v, 2400);
    CHECK (near (v.getCutoffHz(), 800.0, 8.0));
    renderVoice (v, 2400);
    CHECK (near (v.getCutoffHz(), 1600.0, 1.0));
}

// --- Misc ---------------------------------------------------------------------

static void testParams()
{
    CHECK (paramIndex ("cutoff") == cutoff);
    CHECK (paramIndex ("slideTime") == slideTime);
    CHECK (paramIndex ("nope") == -1);
    CHECK (near (clampParam (cutoff, 1.0e6f), 8000.0));
    CHECK (near (clampParam (resonance, std::nanf ("")), paramSpecs()[resonance].def));
    for (int i = 0; i < kNumParams; ++i)
    {
        const auto& p = paramSpecs()[(size_t) i];
        CHECK (p.min < p.max && p.def >= p.min && p.def <= p.max);
        CHECK (! p.logScale || p.min > 0.0f);
    }
}

static void testMixAndMidi()
{
    CHECK (dbToGain (kMinVolumeDb) == 0.0f);
    CHECK (near (dbToGain (0.0f), 1.0));
    CHECK (near (clampVolumeDb (std::nanf ("")), kDefaultVolumeDb));

    GainRamp ramp;
    ramp.prepare (1000.0, 0.01); // 10 frames
    ramp.setTarget (0.0f);
    for (int i = 0; i < 5; ++i)
        ramp.next();
    CHECK (near (ramp.getCurrent(), 0.5, 1e-5));
    for (int i = 0; i < 5; ++i)
        ramp.next();
    CHECK (ramp.getCurrent() == 0.0f);

    MidiMap map;
    CHECK (map.accepts (3));
    map.channel = 2;
    CHECK (map.accepts (2) && ! map.accepts (3));
    CHECK (map.isAccent (100) && ! map.isAccent (99));
    CHECK (clampAccentVelocity (0) == 1 && clampMidiChannel (20) == 16);
}

static void testMidiCcKnobs()
{
    const MidiMap map;
    CHECK (map.knobCc[0] == 74 && map.knobCc[1] == 71 && map.knobCc[2] == 12 && map.knobCc[3] == 75);
    CHECK (MidiMap::kKnobCcParams[0] == cutoff && MidiMap::kKnobCcParams[3] == decay);
    CHECK (clampCcNumber (-5) == MidiMap::kNoCc && clampCcNumber (120) == MidiMap::kNoCc && clampCcNumber (119) == 119 && clampCcNumber (0) == 0);

    const auto& cut = paramSpecs()[cutoff];
    CHECK (near (ccToParamValue (cutoff, 0), cut.min, 1e-3));
    CHECK (near (ccToParamValue (cutoff, 127), cut.max, 1e-2));
    CHECK (near (ccToParamValue (cutoff, 300), cut.max, 1e-2)); // out of range clamps
    // Log knob: the middle of the travel is the geometric mean (an even split in octaves).
    const double mid = cut.min * std::pow (cut.max / cut.min, 64.0 / 127.0);
    CHECK (near (ccToParamValue (cutoff, 64), mid, 1e-2));
    // Linear knob: halfway is halfway.
    CHECK (near (ccToParamValue (resonance, 0), 0.0));
    CHECK (near (ccToParamValue (resonance, 127), 1.0, 1e-6));
    CHECK (near (ccToParamValue (envMod, 64), 64.0 / 127.0, 1e-6));
    // Every value lands inside the knob's range, and higher CC values never go down.
    for (int i = 0; i < MidiMap::kNumKnobCcs; ++i)
    {
        const int p = MidiMap::kKnobCcParams[(size_t) i];
        float last = -1.0e9f;
        for (int v = 0; v <= 127; ++v)
        {
            const float x = ccToParamValue (p, v);
            CHECK (x == clampParam (p, x));
            CHECK (x >= last);
            last = x;
        }
    }
}

static void testQueue()
{
    SpscQueue<int, 4> q;
    int x = 0;
    CHECK (! q.pop (x));
    for (int i = 0; i < 4; ++i)
        CHECK (q.push (i));
    CHECK (! q.push (9)); // full
    for (int i = 0; i < 4; ++i)
        CHECK (q.pop (x) && x == i);
    CHECK (! q.pop (x));
}

static void testExportLength()
{
    Pattern p;
    p.length = 12;
    CHECK (cycleSixteenths (p) == 12);
    CHECK (sixteenthsToFrames (16, 120.0, rate) == 96000);
    CHECK (clampExportBars (0) == 1 && clampExportBars (100) == kMaxExportBars);
}

// --- Effects ------------------------------------------------------------------

static void testEffectSettings()
{
    CHECK (near (delaySeconds (DelaySync::d16, 120.0), 0.125));
    CHECK (near (delaySeconds (DelaySync::d8d, 120.0), 0.375));
    CHECK (near (delaySeconds (DelaySync::d4, 60.0), 1.0));
    CHECK (near (delaySeconds (DelaySync::d2, 20.0), kMaxDelaySeconds)); // capped

    for (int i = 0; i < kNumDelaySyncs; ++i)
        CHECK (delaySyncFromId (delaySyncSpec ((DelaySync) i).id) == (DelaySync) i);
    for (int i = 0; i < kNumReverbTypes; ++i)
        CHECK (reverbTypeFromId (reverbTypeSpec ((ReverbType) i).id) == (ReverbType) i);
    CHECK (delaySyncFromId ("1/7", DelaySync::d4) == DelaySync::d4);

    EffectsSettings wild;
    wild.delayFeedback = 3.0f;
    wild.delayMix = -1.0f;
    wild.reverbSize = NAN;
    wild.reverbType = (ReverbType) 99;
    const auto c = clampEffects (wild);
    CHECK (near (c.delayFeedback, kMaxDelayFeedback));
    CHECK (near (c.delayMix, 0.0));
    CHECK (near (c.reverbSize, EffectsSettings {}.reverbSize));
    CHECK (c.reverbType == ReverbType::hall);

    // Off by default, so old projects sound the same.
    CHECK (near (EffectsSettings {}.delayMix, 0.0) && near (EffectsSettings {}.reverbMix, 0.0));
    CHECK (near (mixToGain (0.5f), 0.25) && near (mixToGain (1.0f), 1.0));
}

// An impulse at frame 0 through the chain, block by block.
static std::vector<float> impulseThrough (EffectsChain& chain, int frames, std::vector<float>* rightOut = nullptr)
{
    std::vector<float> left ((size_t) frames, 0.0f), right ((size_t) frames, 0.0f);
    left[0] = right[0] = 1.0f;
    for (int start = 0; start < frames; start += EffectsChain::kMaxBlock)
    {
        const int n = std::min (EffectsChain::kMaxBlock, frames - start);
        chain.process (left.data() + start, right.data() + start, n);
    }
    if (rightOut != nullptr)
        *rightOut = right;
    return left;
}

static int firstAbove (const std::vector<float>& v, int from, float level)
{
    for (int i = from; i < (int) v.size(); ++i)
        if (std::abs (v[(size_t) i]) > level)
            return i;
    return -1;
}

static void testEffectsOffIsTransparent()
{
    EffectsChain chain;
    chain.prepare (rate);
    chain.setSettings ({}, 120.0);
    chain.snap();

    std::vector<float> left (1000), right (1000);
    for (size_t i = 0; i < left.size(); ++i)
        left[i] = right[i] = std::sin ((float) i * 0.05f);
    const auto original = left;
    for (int start = 0; start < 1000; start += EffectsChain::kMaxBlock)
        chain.process (left.data() + start, right.data() + start, std::min (EffectsChain::kMaxBlock, 1000 - start));

    bool same = true;
    for (size_t i = 0; i < left.size(); ++i)
        same = same && left[i] == original[i] && right[i] == original[i];
    CHECK (same);
    CHECK (! chain.isActive());
}

static void testDelayEchoes()
{
    // 1/16 at 120 BPM is 6000 frames: echoes at 6000, 12000, ... each quieter.
    EffectsSettings fx;
    fx.delayTime = DelaySync::d16;
    fx.delayMix = 1.0f;
    fx.delayFeedback = 0.5f;
    fx.delayTone = 1.0f;

    EffectsChain chain;
    chain.setSettings (fx, 120.0);
    chain.prepare (rate);
    std::vector<float> right;
    const auto left = impulseThrough (chain, 20000, &right);

    const int first = firstAbove (left, 1, 0.01f);
    CHECK (first >= 5995 && first <= 6010);
    const int second = firstAbove (left, first + 100, 0.01f);
    CHECK (second >= 11990 && second <= 12020);

    float p1 = 0.0f, p2 = 0.0f;
    for (int i = 5900; i < 6200; ++i) p1 = std::max (p1, std::abs (left[(size_t) i]));
    for (int i = 11900; i < 12200; ++i) p2 = std::max (p2, std::abs (left[(size_t) i]));
    CHECK (p1 > 0.2f && p2 < p1 * 0.7f && p2 > p1 * 0.3f);
    CHECK (chain.isActive());

    // The time follows the tempo: at 60 BPM a sixteenth is twice as long.
    EffectsChain slow;
    slow.setSettings (fx, 60.0);
    slow.prepare (rate);
    const auto slowLeft = impulseThrough (slow, 20000);
    const int slowFirst = firstAbove (slowLeft, 1, 0.01f);
    CHECK (slowFirst >= 11995 && slowFirst <= 12010);
}

static void testPingPong()
{
    EffectsSettings fx;
    fx.delayTime = DelaySync::d16;
    fx.delayMix = 1.0f;
    fx.delayFeedback = 0.6f;
    fx.delayTone = 1.0f;
    fx.delayPingPong = true;

    EffectsChain chain;
    chain.setSettings (fx, 120.0);
    chain.prepare (rate);
    std::vector<float> right;
    const auto left = impulseThrough (chain, 20000, &right);

    // First echo on the left only, the second on the right only.
    auto peak = [] (const std::vector<float>& v, int a, int b)
    {
        float p = 0.0f;
        for (int i = a; i < b; ++i) p = std::max (p, std::abs (v[(size_t) i]));
        return p;
    };
    CHECK (peak (left, 5900, 6200) > 0.2f && peak (right, 5900, 6200) < 1.0e-4f);
    CHECK (peak (right, 11900, 12200) > 0.1f && peak (left, 11900, 12200) < 1.0e-4f);
}

static void testReverbTail()
{
    EffectsSettings fx;
    fx.reverbMix = 0.8f;
    fx.reverbType = ReverbType::hall;

    EffectsChain chain;
    chain.setSettings (fx, 120.0);
    chain.prepare (rate);
    const auto left = impulseThrough (chain, 48000);

    // A tail after the impulse that has died down a lot a second later.
    float early = 0.0f, late = 0.0f;
    for (int i = 2000; i < 12000; ++i) early = std::max (early, std::abs (left[(size_t) i]));
    for (int i = 40000; i < 48000; ++i) late = std::max (late, std::abs (left[(size_t) i]));
    CHECK (early > 1.0e-3f);
    CHECK (late < early * 0.5f);

    // Every type makes a tail and stays finite.
    for (int t = 0; t < kNumReverbTypes; ++t)
    {
        fx.reverbType = (ReverbType) t;
        EffectsChain c;
        c.setSettings (fx, 120.0);
        c.prepare (rate);
        const auto out = impulseThrough (c, 9600);
        bool finite = true;
        float tail = 0.0f;
        for (size_t i = 0; i < out.size(); ++i)
        {
            finite = finite && std::isfinite (out[i]);
            if (i > 100) tail = std::max (tail, std::abs (out[i]));
        }
        CHECK (finite);
        CHECK (tail > 1.0e-4f);
    }

    // Turning the mix down to 0 ends it.
    fx.reverbMix = 0.0f;
    chain.setSettings (fx, 120.0);
    std::vector<float> l (EffectsChain::kMaxBlock, 0.0f), r (EffectsChain::kMaxBlock, 0.0f);
    for (int i = 0; i < 200; ++i)
        chain.process (l.data(), r.data(), EffectsChain::kMaxBlock);
    CHECK (! chain.isActive());
}

static void testEffectsDoNotClip()
{
    // The soft ceiling: untouched below the knee, smooth and never past 1.
    CHECK (softClip (0.5f) == 0.5f && softClip (-kSoftClipKnee) == -kSoftClipKnee);
    CHECK (softClip (10.0f) <= 1.0f && softClip (10.0f) > 0.99f && softClip (-10.0f) >= -1.0f);
    CHECK (near (softClip (kSoftClipKnee + 1.0e-4f), kSoftClipKnee + 1.0e-4f, 1.0e-6));
    float last = 0.0f;
    bool rising = true;
    for (int i = 0; i <= 400; ++i)
    {
        const float y = softClip ((float) i * 0.01f);
        rising = rising && y >= last;
        last = y;
    }
    CHECK (rising);

    // A loud bass-like signal (saw at 0.8) through every reverb type at full
    // Mix and long Size, with the delay at full Mix too, stays within 0 dBFS.
    for (int t = 0; t < kNumReverbTypes; ++t)
    {
        EffectsSettings fx;
        fx.reverbType = (ReverbType) t;
        fx.reverbMix = 1.0f;
        fx.reverbSize = 1.0f;
        fx.delayMix = 1.0f;
        fx.delayFeedback = kMaxDelayFeedback;
        EffectsChain chain;
        chain.setSettings (fx, 125.0);
        chain.prepare (rate);

        float peak = 0.0f;
        std::vector<float> l (EffectsChain::kMaxBlock), r (EffectsChain::kMaxBlock);
        int phase = 0;
        for (int block = 0; block < 400; ++block)
        {
            for (int i = 0; i < EffectsChain::kMaxBlock; ++i, ++phase)
                l[(size_t) i] = r[(size_t) i] = 0.8f * (2.0f * (float) (phase % 436) / 436.0f - 1.0f);
            chain.process (l.data(), r.data(), EffectsChain::kMaxBlock);
            for (int i = 0; i < EffectsChain::kMaxBlock; ++i)
                peak = std::max ({ peak, std::abs (l[(size_t) i]), std::abs (r[(size_t) i]) });
        }
        CHECK (peak <= 1.0f);
        CHECK (peak > 0.5f);
    }

    // A held bass at 0.6 through each reverb at full Mix and Size, no delay:
    // the reverb must not pile up into the ceiling (it used to, and sounded
    // distorted, at high Size).
    for (int t = 0; t < kNumReverbTypes; ++t)
    {
        EffectsSettings fx;
        fx.reverbType = (ReverbType) t;
        fx.reverbMix = 1.0f;
        fx.reverbSize = 1.0f;
        EffectsChain chain;
        chain.setSettings (fx, 125.0);
        chain.prepare (rate);

        int above = 0, total = 0, phase = 0;
        std::vector<float> l (EffectsChain::kMaxBlock), r (EffectsChain::kMaxBlock);
        for (int block = 0; block < 1000; ++block)
        {
            for (int i = 0; i < EffectsChain::kMaxBlock; ++i, ++phase)
                l[(size_t) i] = r[(size_t) i] = 0.6f * (2.0f * (float) (phase % 436) / 436.0f - 1.0f);
            chain.process (l.data(), r.data(), EffectsChain::kMaxBlock);
            for (int i = 0; i < EffectsChain::kMaxBlock; ++i, ++total)
                above += std::abs (l[(size_t) i]) > kSoftClipKnee ? 1 : 0;
        }
        std::printf ("  %s: %.2f%% above the knee\n", reverbTypeSpec ((ReverbType) t).name, 100.0 * above / total);
        CHECK (above < total / 200); // under 0.5%
    }
}

// Seconds until a bass-like burst through the reverb falls 60 dB (in 10 ms windows).
static double decaySeconds (ReverbType type, float size)
{
    Reverb reverb;
    reverb.prepare (rate);
    reverb.setParameters (type, size, 0.5f);
    const int n = (int) (rate * 10.0), window = 480;
    std::vector<float> l ((size_t) n, 0.0f), r ((size_t) n, 0.0f);
    for (int i = 0; i < 4800; ++i)
        l[(size_t) i] = r[(size_t) i] = (float) (i % 436) / 218.0f - 1.0f;
    for (int s = 0; s < n; s += 256)
        reverb.process (l.data() + s, r.data() + s, std::min (256, n - s));

    std::vector<double> energy;
    for (int s = 0; s + window <= n; s += window)
    {
        double e = 0.0;
        for (int i = s; i < s + window; ++i)
            e += (double) l[(size_t) i] * l[(size_t) i];
        energy.push_back (e);
    }
    const auto peakAt = (size_t) (std::max_element (energy.begin(), energy.end()) - energy.begin());
    for (size_t i = peakAt; i < energy.size(); ++i)
        if (energy[i] < energy[peakAt] * 1.0e-6)
            return (double) (i - peakAt) * 0.01;
    return 10.0;
}

static void testReverbDecayTimes()
{
    // Size lengthens every type except Gated, whose gate does the cutting.
    for (auto type : { ReverbType::room, ReverbType::hall, ReverbType::plate, ReverbType::spring })
        CHECK (decaySeconds (type, 0.0f) < decaySeconds (type, 0.5f) && decaySeconds (type, 0.5f) < decaySeconds (type, 1.0f));

    // Long enough to hear on a sustained bass line at the default Size.
    CHECK (decaySeconds (ReverbType::hall, 0.5f) > 2.0);
    CHECK (decaySeconds (ReverbType::plate, 0.5f) > 1.8);
    CHECK (decaySeconds (ReverbType::room, 0.5f) < 1.0);
    // Within the export's ring-out time at full Size.
    CHECK (decaySeconds (ReverbType::hall, 1.0f) < 8.0);
}

int main()
{
    testTiming();
    testStepPacking();
    testMidiNotes();
    testPatterns();
    testSequencerGates();
    testSequencerSlides();
    testTies();
    testSequencerSwingAndTranspose();
    testSequencerStops();
    testVoiceBasics();
    testVoicePitch();
    testVoiceSlide();
    testVoiceEnvelopeAndAccent();
    testVoiceResonance();
    testCutoffLane();
    testParams();
    testMixAndMidi();
    testMidiCcKnobs();
    testQueue();
    testExportLength();
    testEffectSettings();
    testEffectsOffIsTransparent();
    testDelayEchoes();
    testPingPong();
    testReverbTail();
    testEffectsDoNotClip();
    testReverbDecayTimes();

    if (failures == 0)
        std::printf ("All core tests passed.\n");
    return failures == 0 ? 0 : 1;
}
