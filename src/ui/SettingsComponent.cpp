#include "SettingsComponent.h"

SettingsComponent::SettingsComponent (juce::AudioDeviceManager& dm, AppSettings& settings, SynthSession& session)
    : deviceSelector (dm,
                      0, 0,  // no audio input
                      2, 2,  // output channels: stereo
                      true,  // show MIDI inputs
                      false, // no MIDI output
                      true,  // show channels as stereo pairs
                      false), // always show sample rate and buffer size
      midiMap (session)
{
    addAndMakeVisible (deviceSelector);
    midiMap.onChange = [&settings] (const basssynth::MidiMap& map) { settings.setMidiMap (map); };
    addAndMakeVisible (midiMap);
}

void SettingsComponent::paint (juce::Graphics& g)
{
    g.fillAll (getLookAndFeel().findColour (juce::ResizableWindow::backgroundColourId));
}

void SettingsComponent::resized()
{
    auto area = getLocalBounds().reduced (12);

    // The device selector sizes itself to its content; give it what remains
    // above the MIDI settings.
    constexpr int gap = 12;
    deviceSelector.setBounds (area.removeFromTop (juce::jmax (260, area.getHeight() - MidiMapEditor::preferredHeight - gap)));
    area.removeFromTop (gap);
    midiMap.setBounds (area);
}
