#include "SettingsComponent.h"

namespace
{
void styleHeader (juce::Label& label)
{
    label.setFont (juce::FontOptions (16.0f, juce::Font::bold));
}
} // namespace

SettingsComponent::SettingsComponent (juce::AudioDeviceManager& dm, AppSettings& s)
    : settings (s),
      deviceSelector (dm,
                      0, 0,  // no audio input
                      2, 2,  // output channels: stereo
                      true,  // show MIDI inputs
                      false, // no MIDI output
                      true,  // show channels as stereo pairs
                      false) // always show sample rate and buffer size
{
    addAndMakeVisible (deviceSelector);

    styleHeader (midiHeader);
    addAndMakeVisible (midiHeader);

    const auto map = settings.getMidiMap();

    channelBox.addItem ("Any", 1);
    for (int ch = 1; ch <= 16; ++ch)
        channelBox.addItem (juce::String (ch), ch + 1);
    channelBox.setSelectedId (map.channel + 1, juce::dontSendNotification);
    channelBox.onChange = [this] { midiMapEdited(); };

    accentSlider.setRange (1.0, 127.0, 1.0);
    accentSlider.setValue (map.accentVelocity, juce::dontSendNotification);
    accentSlider.setTextBoxStyle (juce::Slider::TextBoxLeft, false, 44, 22);
    accentSlider.setTooltip ("Keys played at this velocity or harder sound accented");
    accentSlider.onValueChange = [this] { midiMapEdited(); };

    midiHelp.setText ("Keys play the synth directly. Hold one key and press another to slide to it.",
                      juce::dontSendNotification);
    midiHelp.setColour (juce::Label::textColourId, juce::Colours::white.withAlpha (0.6f));

    for (auto* c : std::initializer_list<juce::Component*> { &channelLabel, &channelBox, &accentLabel, &accentSlider, &midiHelp })
        addAndMakeVisible (c);
}

void SettingsComponent::midiMapEdited()
{
    basssynth::MidiMap map;
    map.channel = basssynth::clampMidiChannel (channelBox.getSelectedId() - 1);
    map.accentVelocity = basssynth::clampAccentVelocity ((int) accentSlider.getValue());

    settings.setMidiMap (map);

    if (onMidiMapChanged)
        onMidiMapChanged (map);
}

void SettingsComponent::paint (juce::Graphics& g)
{
    g.fillAll (getLookAndFeel().findColour (juce::ResizableWindow::backgroundColourId));
}

void SettingsComponent::resized()
{
    auto area = getLocalBounds().reduced (12);

    // The device selector sizes itself to its content; give it what remains
    // after the fixed section below.
    constexpr int rowH = 26, gap = 6;
    const int fixedHeight = (rowH + gap) * 4 + 12;
    deviceSelector.setBounds (area.removeFromTop (juce::jmax (260, area.getHeight() - fixedHeight)));

    area.removeFromTop (12);

    auto row = [&] { auto r = area.removeFromTop (rowH); area.removeFromTop (gap); return r; };
    auto labelled = [&] (juce::Label& label, juce::Component& control, int width)
    {
        auto r = row();
        label.setBounds (r.removeFromLeft (140));
        control.setBounds (r.removeFromLeft (width));
    };

    midiHeader.setBounds (row());
    labelled (channelLabel, channelBox, 220);
    labelled (accentLabel, accentSlider, 300);
    midiHelp.setBounds (row());
}
