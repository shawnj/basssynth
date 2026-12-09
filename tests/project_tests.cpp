// Save/load round trip for project files.

#include "project/Project.h"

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

static juce::File scratchFolder (const char* prefix)
{
    auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory)
                   .getChildFile (juce::String (prefix) + juce::String (juce::Random::getSystemRandom().nextInt64()));
    dir.createDirectory();
    return dir;
}

static void testStepText()
{
    using basssynth::Step;
    CHECK (project::stepToText ({ 0, 0, true }) == "C");
    CHECK (project::stepToText ({ 1, 1, true, true, false }) == "C#+ A");
    CHECK (project::stepToText ({ 12, -1, true, true, true }) == "C'- AS");
    CHECK (project::stepToText ({ 0, 0, false }) == "-");
    CHECK (project::stepToText ({ 3, 1, false }) == "- D#+");
    CHECK (project::stepToText ({ 0, 0, false, false, false, true }) == "~ -");
    CHECK (project::stepToText ({ 7, 0, true, true, true, true }) == "~ G AS");
    CHECK (project::stepFromText ("~") == (Step { 0, 0, false, false, false, true }));

    // Every step a rest can hold, and every gated step, comes back exactly.
    for (int note = 0; note <= basssynth::kMaxNote; ++note)
        for (int octave = -1; octave <= 1; ++octave)
            for (int flags = 0; flags < 4; ++flags)
            {
                const Step played { note, octave, true, (flags & 1) != 0, (flags & 2) != 0 };
                CHECK (project::stepFromText (project::stepToText (played)) == played);
                const Step rest { note, octave, false };
                CHECK (project::stepFromText (project::stepToText (rest)) == rest);
                auto tied = played;
                tied.tie = true;
                CHECK (project::stepFromText (project::stepToText (tied)) == tied);
                auto tiedRest = rest;
                tiedRest.tie = true;
                CHECK (project::stepFromText (project::stepToText (tiedRest)) == tiedRest);
            }

    // Rubbish reads as an empty rest.
    CHECK (project::stepFromText ("H#") == Step {});
    CHECK (project::stepFromText ("") == Step {});
    CHECK (project::stepFromText ("  g  as ") == (Step { 7, 0, true, true, true }));
}

static void testRoundTrip()
{
    const auto scratch = scratchFolder ("basssynth-project-test-");

    ProjectState state;
    state.bpm = 133.5;
    state.swing = 62.0;
    state.volumeDb = -4.5f;
    state.sound.waveform = basssynth::Waveform::square;
    state.sound.params[basssynth::cutoff] = 900.0f;
    state.sound.params[basssynth::resonance] = 0.95f;
    state.sound.params[basssynth::drive] = 0.4f;
    state.patterns[2] = basssynth::randomPattern (42u, 24, -3);
    state.patterns[7].length = 7;
    state.patterns[7].steps[20] = { 5, 1, false }; // past the length: kept anyway
    state.patterns[2].cutoffLane[0] = 0;
    state.patterns[2].cutoffLane[3] = 127;
    state.patterns[2].cutoffLane[23] = 64;
    state.patterns[7].cutoffLane[30] = 12; // past the length: kept anyway
    state.currentPattern = 2;
    state.effects.delayTime = basssynth::DelaySync::d16d;
    state.effects.delayFeedback = 0.6f;
    state.effects.delayTone = 0.3f;
    state.effects.delayMix = 0.45f;
    state.effects.delayPingPong = true;
    state.effects.reverbType = basssynth::ReverbType::plate;
    state.effects.reverbSize = 0.9f;
    state.effects.reverbTone = 0.2f;
    state.effects.reverbMix = 0.35f;

    const auto file = scratch.getChildFile ("Song.basssynth");
    CHECK (project::save (state, file).isEmpty());
    CHECK (file.existsAsFile());

    ProjectState loaded;
    loaded.bpm = 1.0;
    CHECK (project::load (file, loaded).isEmpty());
    CHECK (std::abs (loaded.bpm - 133.5) < 1e-9);
    CHECK (std::abs (loaded.swing - 62.0) < 1e-9);
    CHECK (std::abs (loaded.volumeDb + 4.5f) < 1e-6f);
    CHECK (loaded.sound == state.sound);
    CHECK (loaded.patterns == state.patterns);
    CHECK (loaded.currentPattern == 2);
    CHECK (loaded.effects == state.effects);

    scratch.deleteRecursively();
}

static void testDefaultsAndErrors()
{
    const auto scratch = scratchFolder ("basssynth-project-test-");

    // A minimal file loads with defaults for everything missing.
    const auto minimal = scratch.getChildFile ("Min.basssynth");
    minimal.replaceWithText (R"({"app": "BassSynth", "version": 1})");
    ProjectState state;
    CHECK (project::load (minimal, state).isEmpty());
    CHECK (state.patterns[0] == basssynth::starterPattern());
    CHECK (state.sound == basssynth::SynthSound {});
    // A project from before there were effects has them off.
    CHECK (state.effects == basssynth::EffectsSettings {});

    // Out of range values are clamped.
    const auto wild = scratch.getChildFile ("Wild.basssynth");
    wild.replaceWithText (R"({"app": "BassSynth", "version": 1, "bpm": 9000, "swing": 3, "volumeDb": 50,
                              "currentPattern": 99, "sound": {"cutoff": 1e9, "resonance": -2, "waveform": "triangle"},
                              "effects": {"delay": {"time": "1/7", "feedback": 3, "mix": "loud"},
                                          "reverb": {"type": "cave", "size": 5, "mix": -1}},
                              "patterns": [{"length": 500, "transpose": -99, "steps": ["C", "Q", "G+ AS"]}]})");
    CHECK (project::load (wild, state).isEmpty());
    CHECK (juce::exactlyEqual (state.bpm, (double) basssynth::kMaxBpm));
    CHECK (juce::exactlyEqual (state.swing, basssynth::kStraightSwing));
    CHECK (juce::exactlyEqual (state.volumeDb, basssynth::kMaxVolumeDb));
    CHECK (state.currentPattern == basssynth::kNumPatterns - 1);
    CHECK (juce::exactlyEqual (state.sound.params[basssynth::cutoff], basssynth::paramSpecs()[basssynth::cutoff].max));
    CHECK (juce::exactlyEqual (state.sound.params[basssynth::resonance], 0.0f));
    CHECK (state.effects.delayTime == basssynth::EffectsSettings {}.delayTime);
    CHECK (juce::exactlyEqual (state.effects.delayFeedback, basssynth::kMaxDelayFeedback));
    CHECK (juce::exactlyEqual (state.effects.delayMix, 0.0f));
    CHECK (state.effects.reverbType == basssynth::EffectsSettings {}.reverbType);
    CHECK (juce::exactlyEqual (state.effects.reverbSize, 1.0f));
    CHECK (juce::exactlyEqual (state.effects.reverbMix, 0.0f));
    CHECK (state.sound.waveform == basssynth::Waveform::saw);
    CHECK (state.patterns[0].length == basssynth::kMaxSteps);
    CHECK (state.patterns[0].transpose == basssynth::kMinTranspose);
    CHECK (state.patterns[0].steps[0] == (basssynth::Step { 0, 0, true }));
    CHECK (state.patterns[0].steps[1] == basssynth::Step {});
    CHECK (state.patterns[0].steps[2] == (basssynth::Step { 7, 1, true, true, true }));
    CHECK (state.patterns[1].isEmpty()); // listed patterns replace the starter set

    // Not a project, a newer project, junk, and a missing file all fail without touching state.
    const ProjectState before = state;
    const auto other = scratch.getChildFile ("Other.basssynth");
    other.replaceWithText (R"({"app": "DrumSynth", "version": 1})");
    CHECK (project::load (other, state).isNotEmpty());
    const auto newer = scratch.getChildFile ("Newer.basssynth");
    newer.replaceWithText (R"({"app": "BassSynth", "version": 99})");
    CHECK (project::load (newer, state).isNotEmpty());
    const auto junk = scratch.getChildFile ("Junk.basssynth");
    junk.replaceWithText ("{ not json");
    CHECK (project::load (junk, state).isNotEmpty());
    CHECK (project::load (scratch.getChildFile ("Missing.basssynth"), state).isNotEmpty());
    CHECK (state.patterns == before.patterns && juce::exactlyEqual (state.bpm, before.bpm));

    // Saving onto a folder fails cleanly.
    CHECK (project::save (state, scratch).isNotEmpty());

    CHECK (project::withExtension (juce::File ("/tmp/a")).getFileName() == "a.basssynth");
    CHECK (project::withExtension (juce::File ("/tmp/b.basssynth")).getFileName() == "b.basssynth");

    scratch.deleteRecursively();
}

static void testCutoffLaneFile()
{
    const auto scratch = scratchFolder ("basssynth-lane-test-");
    const auto file = scratch.getChildFile ("Lane.basssynth");

    ProjectState state;
    state.patterns[0].cutoffLane[1] = 90;
    state.patterns[0].cutoffLane[4] = 30;
    state.patterns[0].cutoffSmooth = 60;
    CHECK (project::save (state, file).isEmpty());

    // Saved as numbers with null for held steps, trailing empty steps left off;
    // a pattern with no lane saves none.
    const auto json = juce::JSON::parse (file.loadFileAsString());
    const auto lane = json["patterns"][0]["cutoffLane"];
    CHECK (lane.isArray() && lane.size() == 5);
    if (lane.size() == 5)
        CHECK (lane[0].isVoid() && (int) lane[1] == 90 && lane[3].isVoid() && (int) lane[4] == 30);
    CHECK (! json["patterns"][1].hasProperty ("cutoffLane"));
    CHECK ((int) json["patterns"][0]["cutoffSmooth"] == 60 && ! json["patterns"][1].hasProperty ("cutoffSmooth"));

    ProjectState loaded;
    CHECK (project::load (file, loaded).isEmpty());
    CHECK (loaded.patterns == state.patterns);

    // Projects from before the lane load with it empty; bad values are cleaned up.
    file.replaceWithText (R"({"app":"BassSynth","version":1,"patterns":[{"length":4,"steps":["C"]},)"
                          R"({"length":4,"steps":["C"],"cutoffLane":[300,"x",-4,null,12.6]}]})");
    CHECK (project::load (file, loaded).isEmpty());
    CHECK (loaded.patterns[0].cutoffLane == basssynth::emptyLane());
    const auto& l = loaded.patterns[1].cutoffLane;
    CHECK (l[0] == 127 && l[1] == basssynth::kNoLaneValue && l[2] == basssynth::kNoLaneValue
           && l[3] == basssynth::kNoLaneValue && l[4] == 13 && l[5] == basssynth::kNoLaneValue);

    scratch.deleteRecursively();
}

int main()
{
    testStepText();
    testCutoffLaneFile();
    testRoundTrip();
    testDefaultsAndErrors();

    if (failures == 0)
        std::printf ("All project tests passed.\n");
    return failures == 0 ? 0 : 1;
}
