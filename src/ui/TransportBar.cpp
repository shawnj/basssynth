#include "TransportBar.h"

#include "Timing.h"

#include <juce_audio_basics/juce_audio_basics.h>

TransportBar::TransportBar (bool hosted) : isHosted (hosted)
{
    settingsButton.onClick = [this] { if (onSettings) onSettings(); };
    exportButton.onClick = [this] { if (onExport) onExport(); };
    exportButton.setTooltip ("Render the pattern to a WAV or AIFF file");
    projectButton.onClick = [this] { if (onProject) onProject (projectButton); };
    projectButton.setTooltip ("New, open and save projects");

    playButton.setClickingTogglesState (true);
    playButton.setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xff2e9e5b));
    playButton.onClick = [this]
    {
        const bool playing = playButton.getToggleState();
        playButton.setButtonText (playing ? "Stop" : "Play");
        if (onPlayStateChanged)
            onPlayStateChanged (playing);
    };

    bpmLabel.setJustificationType (juce::Justification::centredRight);
    bpmSlider.setRange (basssynth::kMinBpm, basssynth::kMaxBpm, 1.0);
    bpmSlider.setValue (basssynth::kDefaultBpm, juce::dontSendNotification);
    bpmSlider.setTextBoxStyle (juce::Slider::TextBoxLeft, false, 52, 24);
    bpmSlider.onValueChange = [this] { if (onBpmChanged) onBpmChanged (bpmSlider.getValue()); };

    patternButton.setClickingTogglesState (true);
    patternButton.setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xff2e9e5b));
    patternButton.setTooltip ("On: the pattern plays along with your DAW. Off: only MIDI notes play.");
    patternButton.onClick = [this]
    {
        setPatternOn (patternButton.getToggleState());
        if (onPatternChanged)
            onPatternChanged (patternButton.getToggleState());
    };
    setPatternOn (true);

    hostTempoLabel.setJustificationType (juce::Justification::centredRight);
    hostTempoLabel.setColour (juce::Label::textColourId, juce::Colours::white.withAlpha (0.6f));
    hostTempoLabel.setTooltip ("The tempo comes from your DAW");

    for (auto* c : std::initializer_list<juce::Component*> { &settingsButton, &projectButton, &exportButton })
        addAndMakeVisible (c);

    if (isHosted)
        for (auto* c : std::initializer_list<juce::Component*> { &patternButton, &hostTempoLabel })
            addAndMakeVisible (c);
    else
        for (auto* c : std::initializer_list<juce::Component*> { &playButton, &bpmLabel, &bpmSlider, &meter })
            addAndMakeVisible (c);
}

void TransportBar::setBpm (double bpm)
{
    bpmSlider.setValue (basssynth::clampBpm (bpm), juce::dontSendNotification);
}

void TransportBar::setPlaying (bool shouldPlay)
{
    playButton.setToggleState (shouldPlay, juce::dontSendNotification);
    playButton.setButtonText (shouldPlay ? "Stop" : "Play");
}

void TransportBar::setPatternOn (bool on)
{
    patternButton.setToggleState (on, juce::dontSendNotification);
    patternButton.setButtonText (on ? "Pattern on" : "Pattern off");
}

void TransportBar::setHostTempo (double bpm)
{
    hostTempoLabel.setText (juce::String (juce::roundToInt (bpm * 100.0) / 100.0) + " BPM", juce::dontSendNotification);
}

void TransportBar::togglePlay()
{
    playButton.triggerClick();
}

void TransportBar::setOutputLevel (float level)
{
    meter.setLevel (level);
}

void TransportBar::paint (juce::Graphics& g)
{
    g.setColour (findColour (juce::ResizableWindow::backgroundColourId).brighter (0.06f));
    g.fillRoundedRectangle (getLocalBounds().toFloat(), 6.0f);
}

void TransportBar::resized()
{
    auto area = getLocalBounds().reduced (8, 6);

    settingsButton.setBounds (area.removeFromLeft (90));
    area.removeFromLeft (6);
    projectButton.setBounds (area.removeFromLeft (80));
    area.removeFromLeft (6);
    exportButton.setBounds (area.removeFromLeft (70));

    if (isHosted)
    {
        patternButton.setBounds (area.removeFromRight (110));
        area.removeFromRight (16);
        hostTempoLabel.setBounds (area.removeFromRight (120));
        return;
    }

    meter.setBounds (area.removeFromRight (120).reduced (0, 6));
    area.removeFromRight (16);
    bpmSlider.setBounds (area.removeFromRight (120));
    bpmLabel.setBounds (area.removeFromRight (44));
    area.removeFromRight (16);
    playButton.setBounds (area.removeFromRight (70));
}

void TransportBar::LevelMeter::setLevel (float newLevel)
{
    // Simple decay so peaks are readable.
    newLevel = juce::jlimit (0.0f, 1.0f, newLevel);
    const auto shown = juce::jmax (newLevel, level * 0.85f);

    if (std::abs (shown - level) > 0.002f)
    {
        level = shown;
        repaint();
    }
}

void TransportBar::LevelMeter::paint (juce::Graphics& g)
{
    auto bounds = getLocalBounds().toFloat();
    g.setColour (juce::Colours::black.withAlpha (0.4f));
    g.fillRoundedRectangle (bounds, 3.0f);

    // Map -60..0 dBFS onto the meter width.
    const auto db = juce::Decibels::gainToDecibels (level, -60.0f);
    const auto proportion = juce::jmap (db, -60.0f, 0.0f, 0.0f, 1.0f);

    const auto colour = db > -3.0f ? juce::Colour (0xffd9534f)
                                   : (db > -12.0f ? juce::Colour (0xfff0ad4e) : juce::Colour (0xff5cb85c));
    g.setColour (colour);
    g.fillRoundedRectangle (bounds.withWidth (bounds.getWidth() * proportion), 3.0f);
}
