#pragma once

#include "AppSettings.h"

#include <juce_audio_utils/juce_audio_utils.h>

#include <functional>

// Contents of the Settings window: audio output device, sample rate and buffer
// size (via JUCE's device selector), MIDI inputs, the MIDI channel the synth
// listens on, and the velocity at which a key plays accented.
class SettingsComponent final : public juce::Component
{
public:
    SettingsComponent (juce::AudioDeviceManager& deviceManager, AppSettings& settings);

    void resized() override;
    void paint (juce::Graphics& g) override;

    // Called after the MIDI settings change, so the app can pick them up.
    std::function<void (const basssynth::MidiMap&)> onMidiMapChanged;

    static constexpr int preferredWidth = 620;
    static constexpr int preferredHeight = 600;

private:
    void midiMapEdited();

    AppSettings& settings;

    juce::AudioDeviceSelectorComponent deviceSelector;

    juce::Label midiHeader { {}, "MIDI input" };
    juce::Label channelLabel { {}, "Channel" };
    juce::ComboBox channelBox;
    juce::Label accentLabel { {}, "Accent at velocity" };
    juce::Slider accentSlider { juce::Slider::LinearHorizontal, juce::Slider::TextBoxLeft };
    juce::Label midiHelp;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SettingsComponent)
};
