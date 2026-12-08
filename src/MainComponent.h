#pragma once

#include "AppSettings.h"
#include "MidiMap.h"
#include "engine/PatternExporter.h"
#include "engine/SynthEngine.h"
#include "project/Project.h"
#include "ui/EffectsPanel.h"
#include "ui/PatternEditor.h"
#include "ui/SynthPanel.h"
#include "ui/TransportBar.h"

#include <juce_audio_utils/juce_audio_utils.h>

#include <atomic>
#include <memory>

// The main window's content: transport bar, the synth panel, the effects and
// the pattern editor. It also owns the audio device and MIDI input.
//
// The audio callback advances the sequencer, renders the synth with the notes
// at exact frames, and meters the output.
class MainComponent final : public juce::Component,
                            public juce::FileDragAndDropTarget,
                            private juce::AudioIODeviceCallback,
                            private juce::MidiInputCallback,
                            private juce::ChangeListener,
                            private juce::Timer
{
public:
    MainComponent();
    ~MainComponent() override;

    void paint (juce::Graphics& g) override;
    void resized() override;

    // A dropped .basssynth file opens that project.
    bool isInterestedInFileDrag (const juce::StringArray& files) override;
    void filesDropped (const juce::StringArray& files, int x, int y) override;

    // Opens the first .basssynth project among files (command line / Finder "Open With").
    void openFiles (const juce::StringArray& files);

    bool keyPressed (const juce::KeyPress& key) override;
    void parentHierarchyChanged() override;

private:
    // Audio thread
    void audioDeviceIOCallbackWithContext (const float* const* inputChannelData, int numInputChannels,
                                           float* const* outputChannelData, int numOutputChannels,
                                           int numSamples, const juce::AudioIODeviceCallbackContext& context) override;
    void audioDeviceAboutToStart (juce::AudioIODevice* device) override;
    void audioDeviceStopped() override;

    // MIDI thread
    void handleIncomingMidiMessage (juce::MidiInput* source, const juce::MidiMessage& message) override;
    void handleController (int cc, int value);

    // Message thread
    void changeListenerCallback (juce::ChangeBroadcaster* source) override;
    void timerCallback() override;

    void openSettings();
    void updateMidiMap (const basssynth::MidiMap& map);
    void startMidiLearn (int slot);
    void finishMidiLearn (int slot);
    void pushPattern();
    void audition (int note, bool accent);
    void endAudition();
    // Export
    void openExport();
    exporter::Pattern capturePattern() const;
    void chooseExportFile (const exporter::Options& options);
    void runExport (const exporter::Options& options, const juce::File& file);
    // Projects
    void showProjectMenu (juce::Component& button);
    void newProject();
    void openProject();
    void openProjectFile (const juce::File& file);
    void saveProject (bool chooseLocation);
    juce::String applyProject (const juce::File& file);
    void applyState (const ProjectState& state);
    ProjectState captureProject() const;
    void resetProject();
    void updateWindowTitle();
    bool hasContent() const;

    AppSettings settings;
    juce::AudioDeviceManager deviceManager;
    SynthEngine engine;
    basssynth::Sequencer sequencer;

    TransportBar transport;
    SynthPanel synthPanel { engine };
    EffectsPanel effectsPanel;
    PatternEditor patternEditor;
    int auditionNote = -1;

    juce::File projectFile; // invalid = unsaved project

    juce::Component::SafePointer<juce::DialogWindow> settingsWindow, exportWindow;
    std::unique_ptr<juce::FileChooser> fileChooser;

    // Shared between threads.
    std::atomic<double> sampleRate { 44100.0 };
    std::atomic<float> outputPeak { 0.0f };
    std::atomic<int> midiChannel { 0 };
    std::atomic<int> accentVelocity { basssynth::MidiMap::kDefaultAccentVelocity };
    std::array<std::atomic<int>, basssynth::MidiMap::kNumKnobCcs> knobCc {};
    std::atomic<int> learnSlot { -1 };    // knob waiting for MIDI learn, or -1
    std::atomic<int> learnedSlot { -1 };  // knob that just learned a CC, for the message thread
    std::atomic<bool> knobsMovedByMidi { false };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MainComponent)
};
