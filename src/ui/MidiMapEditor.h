#pragma once

#include "session/SynthSession.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <array>
#include <functional>

// The MIDI settings of a session: the channel the synth listens on, the
// velocity at which a key plays accented, and the MIDI CC that turns each
// filter knob (picked from a list, or learned by moving a control on the MIDI
// controller).
class MidiMapEditor final : public juce::Component,
                            private juce::Timer
{
public:
    explicit MidiMapEditor (SynthSession& session);
    ~MidiMapEditor() override;

    void resized() override;

    // The settings changed. They are already in the session.
    std::function<void (const basssynth::MidiMap&)> onChange;

    static constexpr int rowHeight = 26, rowGap = 6, sectionGap = 12;
    static constexpr int preferredHeight = (rowHeight + rowGap) * 8 + sectionGap;

private:
    void timerCallback() override;
    void edited();
    void learnClicked (int slot);
    void showLearning (int slot);

    struct CcRow
    {
        juce::Label label;
        juce::ComboBox box;
        juce::TextButton learn { "Learn" };
    };

    SynthSession& session;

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

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MidiMapEditor)
};
