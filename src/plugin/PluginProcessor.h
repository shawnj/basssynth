#pragma once

#include "AppSettings.h"
#include "SynthParameter.h"
#include "session/SynthSession.h"

#include <juce_audio_processors/juce_audio_processors.h>

#include <array>
#include <atomic>
#include <limits>
#include <vector>

// The synth as a plugin instrument. The host supplies the transport, tempo and
// MIDI, and stores the whole session in its project.
//
// The pattern follows the host's song position. Keys the host plays take the
// voice over while they are held, and the pattern comes back after them.
// A new instance starts with empty patterns, so it makes no sound of its own
// next to a MIDI clip until a line is drawn.
class BassSynthProcessor final : public juce::AudioProcessor
{
public:
    BassSynthProcessor();

    SynthSession session { SynthSession::Options { false, true } };
    AppSettings settings { "BassSynth Plugin" }; // export choices, shared by all instances

    // Tells the host what was edited in the window, so it can record the
    // automation and knows that its project has changed. The window calls this
    // from its timer, and once more when it closes.
    void tellHostAboutEdits (bool closing = false);

    // Size of the window, kept with the project.
    std::atomic<int> editorWidth { 0 };

    void prepareToPlay (double sampleRate, int maximumBlockSize) override;
    void releaseResources() override {}
    void reset() override { session.engine.allNotesOff(); }
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "BassSynth"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    // The pattern plays without any input, so the host must never put the
    // plugin to sleep because nothing is coming in.
    double getTailLengthSeconds() const override { return std::numeric_limits<double>::infinity(); }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destination) override;
    void setStateInformation (const void* data, int size) override;

private:
    static constexpr int maxKeyEvents = 256, maxPatternEvents = 256;
    using KeyEvents = std::array<basssynth::NoteEvent, maxKeyEvents>;

    void addParameters();
    basssynth::HostPosition readHostPosition();
    int readMidi (const juce::MidiBuffer& midi, KeyEvents& events, int numFrames);
    juce::var stateToVar (const ProjectState& state) const;
    juce::String describeUnautomatedState() const;

    std::vector<SynthParameter*> parameters; // owned by the AudioProcessor; the knobs come first, in Param order
    std::atomic<bool> restoring { false };   // a state is being restored
    std::atomic<bool> restored { false };    // one was, since the last check for edits

    // Message thread only.
    juce::String knownState;
    int ticksSinceStateCheck = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (BassSynthProcessor)
};
