#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>

// Top menu row: Settings, Project and Export on the left, then transport
// controls (Play/Stop, BPM) and an output level meter.
class TransportBar final : public juce::Component
{
public:
    // hosted: in a plugin, where the host has Play and the tempo. Shows a
    // Pattern on/off button and the host's tempo instead of Play, BPM and the
    // meter.
    explicit TransportBar (bool hosted = false);

    void resized() override;
    void paint (juce::Graphics& g) override;

    double getBpm() const { return bpmSlider.getValue(); }
    void setBpm (double bpm);

    bool isPlaying() const { return playButton.getToggleState(); }
    void setPlaying (bool shouldPlay);   // updates the button without notifying
    void togglePlay();                   // like clicking Play/Stop

    // For a plugin. Neither notifies.
    void setPatternOn (bool on);
    void setHostTempo (double bpm);

    // Output level, 0..1 (peak). Called from the UI timer.
    void setOutputLevel (float level);

    std::function<void()> onSettings;
    std::function<void()> onExport;
    std::function<void (juce::Component& button)> onProject;
    std::function<void (bool playing)> onPlayStateChanged;
    std::function<void (double bpm)> onBpmChanged;
    std::function<void (bool on)> onPatternChanged;

private:
    class LevelMeter final : public juce::Component
    {
    public:
        void setLevel (float newLevel);
        void paint (juce::Graphics& g) override;

    private:
        float level = 0.0f;
    };

    const bool isHosted;

    juce::TextButton settingsButton { "Settings" };
    juce::TextButton projectButton { "Project" };
    juce::TextButton exportButton { "Export" };
    juce::TextButton playButton { "Play" };
    juce::Label bpmLabel { {}, "BPM" };
    juce::Slider bpmSlider { juce::Slider::IncDecButtons, juce::Slider::TextBoxLeft };
    juce::TextButton patternButton { "Pattern on" };
    juce::Label hostTempoLabel;
    LevelMeter meter;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (TransportBar)
};
