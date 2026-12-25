#pragma once

#include "AppSettings.h"
#include "session/SynthSession.h"
#include "ui/MidiMapEditor.h"

#include <juce_audio_utils/juce_audio_utils.h>

// Contents of the app's Settings window: audio output device, sample rate and
// buffer size (via JUCE's device selector), MIDI inputs, and how MIDI plays
// the synth. MIDI changes go to the session and are remembered in settings.
class SettingsComponent final : public juce::Component
{
public:
    SettingsComponent (juce::AudioDeviceManager& deviceManager, AppSettings& settings, SynthSession& session);

    void resized() override;
    void paint (juce::Graphics& g) override;

    static constexpr int preferredWidth = 620;
    static constexpr int preferredHeight = 728;

private:
    juce::AudioDeviceSelectorComponent deviceSelector;
    MidiMapEditor midiMap;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SettingsComponent)
};
