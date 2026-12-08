#pragma once

#include "AppSettings.h"

#include <juce_audio_utils/juce_audio_utils.h>

#include <array>
#include <functional>

// Contents of the Settings window: audio output device, sample rate and buffer
// size (via JUCE's device selector), MIDI inputs, the MIDI channel the synth
// listens on, the velocity at which a key plays accented, and the MIDI CC
// that turns each filter knob (picked from a list, or learned by moving a
// control on the MIDI controller).
class SettingsComponent final : public juce::Component
{
public:
    SettingsComponent (juce::AudioDeviceManager& deviceManager, AppSettings& settings);
    ~SettingsComponent() override;

    void resized() override;
    void paint (juce::Graphics& g) override;

    // Called after the MIDI settings change, so the app can pick them up.
    std::function<void (const basssynth::MidiMap&)> onMidiMapChanged;

    // Learn was pressed for a knob (0..MidiMap::kNumKnobCcs - 1), or -1 when
    // learning is cancelled. The app answers with ccLearned once a control moves.
    std::function<void (int slot)> onLearn;
    void ccLearned (int slot, int cc);

    static constexpr int preferredWidth = 620;
    static constexpr int preferredHeight = 728;

private:
    void midiMapEdited();
    void learnClicked (int slot);
    void showLearning (int slot);

    struct CcRow
    {
        juce::Label label;
        juce::ComboBox box;
        juce::TextButton learn { "Learn" };
    };

    AppSettings& settings;

    juce::AudioDeviceSelectorComponent deviceSelector;

    juce::Label midiHeader { {}, "MIDI input" };
    juce::Label channelLabel { {}, "Channel" };
    juce::ComboBox channelBox;
    juce::Label accentLabel { {}, "Accent at velocity" };
    juce::Slider accentSlider { juce::Slider::LinearHorizontal, juce::Slider::TextBoxLeft };
    juce::Label midiHelp;

    juce::Label ccHeader { {}, "Knob controllers (MIDI CC)" };
    std::array<CcRow, basssynth::MidiMap::kNumKnobCcs> ccRows;
    juce::TextButton ccDefaults { "Defaults" };
    juce::Label ccHelp;
    int learningSlot = -1;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SettingsComponent)
};
