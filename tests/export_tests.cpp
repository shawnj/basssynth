// Tests for the offline pattern exporter and the synth engine (needs JUCE for
// the file writers).

#include "engine/PatternExporter.h"

#include <cmath>
#include <cstdio>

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

constexpr double rate = 48000.0; // at 120 BPM a sixteenth is exactly 6000 frames
constexpr int sixteenth = 6000;

static bool silent (const juce::AudioBuffer<float>& b, int start, int end)
{
    for (int ch = 0; ch < b.getNumChannels(); ++ch)
        for (int i = start; i < end; ++i)
            if (std::abs (b.getSample (ch, i)) > 1.0e-6f)
                return false;
    return true;
}

static float peakOf (const juce::AudioBuffer<float>& b, int start, int end)
{
    float p = 0.0f;
    for (int ch = 0; ch < b.getNumChannels(); ++ch)
        for (int i = start; i < end; ++i)
            p = std::max (p, std::abs (b.getSample (ch, i)));
    return p;
}

static exporter::Pattern onePattern()
{
    exporter::Pattern p;
    p.bpm = 120.0;
    p.pattern.length = 4;
    p.pattern.steps[1] = { 0, 0, true };
    return p;
}

static void testLengths()
{
    auto p = onePattern();
    exporter::Options o;
    o.sampleRate = rate;
    CHECK (exporter::lengthInSixteenths (p, o) == 4);
    CHECK (exporter::lengthInFrames (p, o) == 4 * sixteenth);
    o.bars = 2;
    CHECK (exporter::lengthInSixteenths (p, o) == 32);
    CHECK (exporter::lengthInFrames (p, o) == 32 * sixteenth);
}

static void testNotesLandOnTheGrid()
{
    const auto p = onePattern();
    const auto out = exporter::renderToBuffer (p, rate, 4 * sixteenth);
    CHECK (out.getNumSamples() == 4 * sixteenth);

    // Silent until step 1, then a note that is gone by the next step but one.
    CHECK (silent (out, 0, sixteenth));
    CHECK (! silent (out, sixteenth, sixteenth + 200));
    CHECK (peakOf (out, 3 * sixteenth, 4 * sixteenth) < 1.0e-3f);
    // Both channels carry the same mono voice.
    bool same = true;
    for (int i = 0; i < out.getNumSamples(); ++i)
        same = same && juce::exactlyEqual (out.getSample (0, i), out.getSample (1, i));
    CHECK (same);
}

static void testEmptyAndVolume()
{
    exporter::Pattern empty;
    empty.pattern = {};
    CHECK (! empty.sounds());
    const auto silence = exporter::renderToBuffer (empty, rate, 16 * sixteenth);
    CHECK (silent (silence, 0, silence.getNumSamples()));

    auto loud = onePattern();
    auto quiet = onePattern();
    quiet.volumeDb = -20.0f;
    const auto a = exporter::renderToBuffer (loud, rate, 4 * sixteenth);
    const auto b = exporter::renderToBuffer (quiet, rate, 4 * sixteenth);
    const auto pa = peakOf (a, 0, a.getNumSamples()), pb = peakOf (b, 0, b.getNumSamples());
    CHECK (pa > 0.0f && std::abs (pb / pa - 0.1f) < 0.01f);

    auto off = onePattern();
    off.volumeDb = basssynth::kMinVolumeDb;
    const auto c = exporter::renderToBuffer (off, rate, 4 * sixteenth);
    CHECK (silent (c, 0, c.getNumSamples()));
}

static void testRingOut()
{
    // A slide on the last step holds the note to the very end, so ring-out
    // has a tail to render; without ring-out the length is exact.
    auto p = onePattern();
    p.pattern.steps[3] = { 0, 0, true, false, true };
    const auto exact = exporter::renderToBuffer (p, rate, 4 * sixteenth, false);
    const auto ringing = exporter::renderToBuffer (p, rate, 4 * sixteenth, true);
    CHECK (exact.getNumSamples() == 4 * sixteenth);
    CHECK (ringing.getNumSamples() > 4 * sixteenth);
    CHECK (ringing.getNumSamples() < 4 * sixteenth + (int) (0.5 * rate));
}

static void testStarterIsReasonable()
{
    exporter::Pattern p;
    p.pattern = basssynth::starterPattern();
    p.bpm = 125.0;
    const auto out = exporter::renderToBuffer (p, rate, basssynth::sixteenthsToFrames (16, p.bpm, rate));
    const auto peak = peakOf (out, 0, out.getNumSamples());
    CHECK (peak > 0.1f && peak < 1.0f);
}

static void testWriteFiles()
{
    const auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory)
                         .getChildFile ("basssynth-export-test-" + juce::String (juce::Random::getSystemRandom().nextInt64()));

    const auto p = onePattern();
    for (auto format : { exporter::Format::wav, exporter::Format::aiff })
        for (int bits : exporter::bitDepthsFor (format))
        {
            exporter::Options o;
            o.format = format;
            o.bitDepth = bits;
            o.sampleRate = rate;

            exporter::Result result;
            const auto error = exporter::exportPattern (p, o, dir.getChildFile ("Line"), result);
            CHECK (error.isEmpty());
            CHECK (result.file.existsAsFile());
            CHECK (result.file.getFileExtension() == exporter::extension (format));

            juce::AudioFormatManager formats;
            formats.registerBasicFormats();
            std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (result.file));
            CHECK (reader != nullptr);
            if (reader != nullptr)
            {
                CHECK (reader->lengthInSamples == 4 * sixteenth);
                CHECK (reader->numChannels == 2);
                CHECK ((int) reader->bitsPerSample == bits);
            }
        }

    CHECK (! exporter::bitDepthsFor (exporter::Format::aiff).contains (32));

    // Cancelling removes the file.
    exporter::Options o;
    o.bars = 8;
    exporter::Result result;
    const auto error = exporter::exportPattern (p, o, dir.getChildFile ("Cancelled.wav"), result, [] (double) { return false; });
    CHECK (error.isEmpty());
    CHECK (result.cancelled);
    CHECK (! dir.getChildFile ("Cancelled.wav").exists());

    CHECK (exporter::fileFor (juce::File ("/tmp/x.aiff"), exporter::Format::aiff).getFileName() == "x.aiff");
    CHECK (exporter::fileFor (juce::File ("/tmp/x.aiff"), exporter::Format::wav).getFileName() == "x.wav");

    dir.deleteRecursively();
}

static void testLiveNotes()
{
    // MIDI keys: holding one key and pressing another glides to it; letting
    // go of the newer key glides back; letting go of both ends the note.
    SynthEngine engine;
    engine.prepare (rate);
    juce::AudioBuffer<float> block (2, 512);
    auto run = [&]
    {
        block.clear();
        engine.render (block.getArrayOfWritePointers(), 2, 512);
    };

    engine.liveNoteOn (36, false);
    run();
    CHECK (engine.isSounding() && engine.getSoundingNote() == 36);
    engine.liveNoteOn (43, true);
    run();
    CHECK (engine.getSoundingNote() == 43);
    engine.liveNoteOff (43);
    run();
    CHECK (engine.getSoundingNote() == 36);
    engine.liveNoteOff (36);
    for (int i = 0; i < 20; ++i)
        run();
    CHECK (! engine.isSounding());

    // All notes off clears held keys.
    engine.liveNoteOn (40, false);
    engine.liveNoteOn (41, false);
    run();
    engine.allNotesOff();
    for (int i = 0; i < 20; ++i)
        run();
    CHECK (! engine.isSounding());
}

static void testEffectsInExport()
{
    // One short note on step 0 of a 4-step pattern, gone well before step 1.
    exporter::Pattern dry;
    dry.bpm = 120.0;
    dry.pattern.length = 4;
    dry.pattern.steps[0] = { 0, 0, true };
    dry.sound.params[basssynth::decay] = basssynth::paramSpecs()[basssynth::decay].min;
    const int len = 4 * sixteenth;
    const auto plain = exporter::renderToBuffer (dry, rate, len);

    // Effects off (the default): exactly the plain render.
    auto off = dry;
    off.effects.delayFeedback = 0.9f;
    off.effects.reverbSize = 1.0f;
    const auto same = exporter::renderToBuffer (off, rate, len);
    bool identical = true;
    for (int ch = 0; ch < 2; ++ch)
        for (int i = 0; i < len; ++i)
            identical = identical && juce::exactlyEqual (plain.getSample (ch, i), same.getSample (ch, i));
    CHECK (identical);

    // Delay at 1/8: an echo two steps later, where the dry render is quiet.
    auto echoed = dry;
    echoed.effects.delayTime = basssynth::DelaySync::d8;
    echoed.effects.delayMix = 1.0f;
    const auto withDelay = exporter::renderToBuffer (echoed, rate, len);
    const float dryAtEcho = peakOf (plain, 2 * sixteenth, 2 * sixteenth + 1000);
    const float wetAtEcho = peakOf (withDelay, 2 * sixteenth, 2 * sixteenth + 1000);
    CHECK (wetAtEcho > 0.05f && wetAtEcho > dryAtEcho * 10.0f);
    // Nothing before the echo but the dry note.
    CHECK (std::abs (peakOf (withDelay, sixteenth, 2 * sixteenth - 10) - peakOf (plain, sixteenth, 2 * sixteenth - 10)) < 1.0e-4f);

    // Reverb: ring-out keeps going while the tail sounds, and stops when it ends.
    auto wet = dry;
    wet.effects.reverbMix = 0.8f;
    wet.effects.reverbType = basssynth::ReverbType::hall;
    wet.effects.reverbSize = 0.8f;
    const auto plainRing = exporter::renderToBuffer (dry, rate, len, true);
    const auto wetRing = exporter::renderToBuffer (wet, rate, len, true);
    CHECK (wetRing.getNumSamples() > plainRing.getNumSamples() + (int) (0.5 * rate));
    CHECK (wetRing.getNumSamples() < len + (int) (exporter::kMaxRingOutSeconds * rate));
    CHECK (peakOf (wetRing, wetRing.getNumSamples() - 512, wetRing.getNumSamples()) < 1.0e-3f);
}

int main()
{
    testLengths();
    testNotesLandOnTheGrid();
    testEmptyAndVolume();
    testRingOut();
    testStarterIsReasonable();
    testWriteFiles();
    testLiveNotes();
    testEffectsInExport();

    if (failures == 0)
        std::printf ("All export tests passed.\n");
    return failures == 0 ? 0 : 1;
}
