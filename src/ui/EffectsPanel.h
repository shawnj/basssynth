#pragma once

#include "Effects.h"
#include "ui/KnobLook.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <array>
#include <functional>

// The output effects: a tempo-synced delay (Time, Feedback, Tone, Mix and
// Ping-pong) and a reverb (Type, Size, Tone, Mix). One strip between the
// synth panel and the pattern editor. Hover over a knob to see its value;
// double-click it for its default.
class EffectsPanel final : public juce::Component
{
public:
    EffectsPanel();

    basssynth::EffectsSettings getSettings() const;
    void setSettings (const basssynth::EffectsSettings& settings); // does not notify

    // The same while the panel is in use: a knob being dragged keeps
    // following the mouse. For changes a plugin's host makes.
    void refresh (const basssynth::EffectsSettings& settings);

    // The user changed a control: the settings before and after.
    std::function<void (const basssynth::EffectsSettings& from, const basssynth::EffectsSettings& to)> onChange;

    void paint (juce::Graphics& g) override;
    void resized() override;
    void mouseEnter (const juce::MouseEvent& e) override;
    void mouseExit (const juce::MouseEvent& e) override;
    void mouseUp (const juce::MouseEvent& e) override;

    static constexpr int preferredHeight = 64;

private:
    enum KnobId { delayFeedback, delayTone, delayMix, reverbSize, reverbTone, reverbMix, numKnobs };

    void show (const basssynth::EffectsSettings& settings, bool skipHeldKnobs);
    void changed();
    void updateTypeTooltip();
    void updateKnobCaptions (const juce::Component* leaving = nullptr);

    basssynth::EffectsSettings shown; // as last read from the controls

    KnobLook knobLook; // declared before the knobs so it outlives them
    std::array<juce::Slider, numKnobs> knobs;
    std::array<juce::Label, numKnobs> captions;
    juce::ComboBox delayTimeBox, reverbTypeBox;
    juce::Label delayTimeCaption { {}, "Time" };
    juce::Label reverbTypeCaption { {}, "Type" };
    juce::ToggleButton pingPongButton { "Ping-pong" };
    juce::Label delayTitle { {}, "Delay" }, reverbTitle { {}, "Reverb" };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (EffectsPanel)
};
