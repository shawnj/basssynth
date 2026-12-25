#pragma once

#include "engine/SynthEngine.h"
#include "ui/KnobLook.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <array>
#include <functional>

// The synth's controls: waveform (saw or square), the knobs (Tune, Cutoff,
// Res, Env Mod, Decay, Accent, Slide, Drive) and the output volume, plus
// Preview and Reset. Hover over a knob to see its value; double-click it for
// its default.
class SynthPanel final : public juce::Component
{
public:
    explicit SynthPanel (SynthEngine& engine);

    // Re-read every control from the engine (after a project loads).
    void soundChanged();
    // Re-read every control that something else may have moved: MIDI CCs, or
    // a plugin's host. Called every UI tick. A knob being dragged keeps
    // following the mouse.
    void refresh();
    // The cutoff the pattern's cutoff lane is playing, in Hz, or a negative
    // number when the knob is in charge. While the lane plays, the Cutoff knob
    // follows it on screen in the lane's colour; dragging it still sets the
    // knob's own value, which is heard again when the lane lets go.
    void setLaneCutoff (float hz);

    void paint (juce::Graphics& g) override;
    void resized() override;
    void mouseEnter (const juce::MouseEvent& e) override;
    void mouseExit (const juce::MouseEvent& e) override;
    void mouseUp (const juce::MouseEvent& e) override;

    // Preview is held down (true) or let go (false).
    std::function<void (bool down)> onPreview;

    static constexpr int preferredHeight = 132;

private:
    void updateKnobCaptions (const juce::Component* leaving = nullptr);
    void resetSound();

    SynthEngine& engine;

    juce::Label titleLabel { {}, "Synth" };
    juce::TextButton sawButton { "Saw" }, squareButton { "Square" };
    juce::TextButton previewButton { "Preview" };
    bool previewHeld = false;
    float laneHz = -1.0f;
    juce::TextButton resetButton { "Reset" };

    KnobLook knobLook; // declared before the knobs so it outlives them
    std::array<juce::Slider, basssynth::kNumParams> knobs;
    std::array<juce::Label, basssynth::kNumParams> captions;
    juce::Slider volumeKnob;
    juce::Label volumeCaption;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SynthPanel)
};
