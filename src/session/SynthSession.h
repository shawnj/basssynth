#pragma once

#include "MidiMap.h"
#include "Sequencer.h"
#include "engine/PatternExporter.h"
#include "engine/SynthEngine.h"
#include "project/Project.h"

#include <array>
#include <atomic>
#include <cstdint>

// Everything one BassSynth instance is playing: the engine, the sequencer, and
// the state neither of them keeps in full (the patterns as they were drawn,
// the project file and the MIDI settings).
//
// It has no UI, so a session can play, save and load without a window. The
// window shows a session and edits it through these setters, which pass each
// change on to the engine and the sequencer.
//
// Threads: any thread but the audio thread may call anything here; a host may
// save or restore a plugin from any of its threads. The audio thread uses
// engine, sequencer, and the functions marked real-time safe.
class SynthSession
{
public:
    struct Options
    {
        bool starterLine = true;    // a new project has a line in pattern 1; off: every pattern is empty
        bool keysTakeOver = false;  // see SynthEngine::setKeysTakeOver
    };

    SynthSession() : SynthSession (Options()) {}
    explicit SynthSession (Options options);

    SynthEngine engine;
    basssynth::Sequencer sequencer;

    double getBpm() const { return bpm.load(); }
    void setBpm (double newBpm); // real-time safe

    // The app's Play and Stop. Stopping also ends the note.
    void setPlaying (bool shouldPlay);

    using Patterns = std::array<basssynth::Pattern, basssynth::kNumPatterns>;
    Patterns getPatterns() const;
    basssynth::Pattern getPattern (int index) const;
    void setPattern (int index, const basssynth::Pattern& pattern);

    // --- Projects ------------------------------------------------------------

    // True if anything differs from a new project.
    bool hasContent() const;

    // Stops and starts a new project.
    void reset();

    ProjectState capture() const;

    // Stops and replaces everything with state.
    void apply (const ProjectState& state);

    // Goes up each time reset() or apply() replaces everything, so a window can
    // tell that it has to show the session again.
    int getGeneration() const { return generation.load(); }

    // A snapshot of the current pattern for the exporter.
    exporter::Pattern capturePattern() const;

    // The project file this was opened from or saved to; invalid = none.
    juce::File getProjectFile() const;
    void setProjectFile (const juce::File& file);

    // --- MIDI ----------------------------------------------------------------

    basssynth::MidiMap getMidiMap() const; // real-time safe
    void setMidiMap (const basssynth::MidiMap& map);

    // A control on a MIDI controller moved: turns the knobs that follow it.
    // Returns the parameters it moved, one bit each. Real-time safe.
    uint32_t handleController (int cc, int value);

    // MIDI learn: the next control that moves goes to this knob
    // (0..MidiMap::kNumKnobCcs - 1), or -1 to stop waiting.
    void startMidiLearn (int slot);
    // The knob that learned its control since the last call, or -1.
    int takeLearnedSlot() { return learnedSlot.exchange (-1); }

private:
    ProjectState freshState() const;

    const Options options;
    juce::CriticalSection lock; // guards patterns and projectFile
    Patterns patterns;
    juce::File projectFile;

    std::atomic<double> bpm { (double) basssynth::kDefaultBpm };
    std::atomic<int> generation { 0 };
    std::atomic<int> midiChannel { 0 };
    std::atomic<int> accentVelocity { basssynth::MidiMap::kDefaultAccentVelocity };
    std::array<std::atomic<int>, basssynth::MidiMap::kNumKnobCcs> knobCc {};
    std::atomic<int> learnSlot { -1 };   // knob waiting for MIDI learn, or -1
    std::atomic<int> learnedSlot { -1 }; // knob that just learned a CC, for the window

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SynthSession)
};
