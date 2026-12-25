#include "EffectsPanel.h"

#include <utility>

namespace
{
const juce::Colour delayColour { 0xffc58cff };
const juce::Colour reverbColour { 0xff7ad67a };

const char* const knobNames[] { "Feedback", "Tone", "Mix", "Size", "Tone", "Mix" };

juce::String percent (double v) { return juce::String (juce::roundToInt (v * 100.0)) + "%"; }
} // namespace

EffectsPanel::EffectsPanel()
{
    const basssynth::EffectsSettings defaults;
    const float defaultValues[] { defaults.delayFeedback, defaults.delayTone, defaults.delayMix,
                                  defaults.reverbSize, defaults.reverbTone, defaults.reverbMix };
    const char* const tooltips[] {
        "Delay feedback: how many echoes",
        "Delay tone: each echo gets darker the lower this is",
        "Delay mix: how loud the echoes are (0 is off)",
        "Reverb size: how long the reverb rings (for Gated, how long the gate stays open)",
        "Reverb tone: dark to bright",
        "Reverb mix: how loud the reverb is (0 is off)"
    };

    for (int i = 0; i < numKnobs; ++i)
    {
        auto& knob = knobs[(size_t) i];
        knob.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        knob.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
        knob.setColour (juce::Slider::rotarySliderFillColourId, i < reverbSize ? delayColour : reverbColour);
        knob.setLookAndFeel (&knobLook);
        knob.setRange (0.0, i == delayFeedback ? (double) basssynth::kMaxDelayFeedback : 1.0, 0.01);
        knob.textFromValueFunction = [] (double v) { return percent (v); };
        knob.setDoubleClickReturnValue (true, defaultValues[i]);
        knob.setValue (defaultValues[i], juce::dontSendNotification);
        knob.setTooltip (juce::String (tooltips[i]) + " (double-click for " + percent (defaultValues[i]) + ")");
        knob.onValueChange = [this] { changed(); updateKnobCaptions(); };
        knob.onDragEnd = [this] { updateKnobCaptions(); };
        knob.addMouseListener (this, false);
        addAndMakeVisible (knob);
    }

    for (int i = 0; i < basssynth::kNumDelaySyncs; ++i)
        delayTimeBox.addItem (basssynth::delaySyncSpec ((basssynth::DelaySync) i).name, i + 1);
    delayTimeBox.setSelectedId (1 + (int) defaults.delayTime, juce::dontSendNotification);
    delayTimeBox.setTooltip ("Delay time, as a note length: it follows the tempo");
    delayTimeBox.onChange = [this] { changed(); };
    addAndMakeVisible (delayTimeBox);

    pingPongButton.setTooltip ("Echoes bounce between left and right");
    pingPongButton.setToggleState (defaults.delayPingPong, juce::dontSendNotification);
    pingPongButton.onClick = [this] { changed(); };
    addAndMakeVisible (pingPongButton);

    for (int i = 0; i < basssynth::kNumReverbTypes; ++i)
        reverbTypeBox.addItem (basssynth::reverbTypeSpec ((basssynth::ReverbType) i).name, i + 1);
    reverbTypeBox.setSelectedId (1 + (int) defaults.reverbType, juce::dontSendNotification);
    reverbTypeBox.onChange = [this] { changed(); updateTypeTooltip(); };
    addAndMakeVisible (reverbTypeBox);
    updateTypeTooltip();

    auto styleCaption = [this] (juce::Label& label)
    {
        label.setFont (juce::FontOptions (11.0f));
        label.setJustificationType (juce::Justification::centred);
        label.setBorderSize ({});
        label.setColour (juce::Label::textColourId, juce::Colours::white.withAlpha (0.65f));
        label.setInterceptsMouseClicks (false, false);
        label.setMinimumHorizontalScale (0.7f);
        addAndMakeVisible (label);
    };

    for (auto& label : captions)
        styleCaption (label);
    styleCaption (delayTimeCaption);
    styleCaption (reverbTypeCaption);

    for (auto [title, colour] : { std::pair { &delayTitle, delayColour }, std::pair { &reverbTitle, reverbColour } })
    {
        title->setFont (juce::FontOptions (15.0f, juce::Font::bold));
        title->setJustificationType (juce::Justification::centredLeft);
        title->setColour (juce::Label::textColourId, colour);
        addAndMakeVisible (*title);
    }
    delayTitle.setTooltip ("Echoes in time with the tempo. Turn up Mix to hear them");
    reverbTitle.setTooltip ("Space around the sound, after the delay. Turn up Mix to hear it");

    updateKnobCaptions();
    shown = getSettings();
}

basssynth::EffectsSettings EffectsPanel::getSettings() const
{
    basssynth::EffectsSettings s;
    s.delayTime = basssynth::toDelaySync (delayTimeBox.getSelectedId() - 1);
    s.delayFeedback = (float) knobs[delayFeedback].getValue();
    s.delayTone = (float) knobs[delayTone].getValue();
    s.delayMix = (float) knobs[delayMix].getValue();
    s.delayPingPong = pingPongButton.getToggleState();
    s.reverbType = basssynth::toReverbType (reverbTypeBox.getSelectedId() - 1);
    s.reverbSize = (float) knobs[reverbSize].getValue();
    s.reverbTone = (float) knobs[reverbTone].getValue();
    s.reverbMix = (float) knobs[reverbMix].getValue();
    return s;
}

void EffectsPanel::setSettings (const basssynth::EffectsSettings& settings) { show (settings, false); }
void EffectsPanel::refresh (const basssynth::EffectsSettings& settings) { show (settings, true); }

void EffectsPanel::show (const basssynth::EffectsSettings& settings, bool skipHeldKnobs)
{
    auto setKnob = [&] (KnobId id, float value)
    {
        if (! (skipHeldKnobs && knobs[id].isMouseButtonDown()))
            knobs[id].setValue (value, juce::dontSendNotification);
    };

    const auto s = basssynth::clampEffects (settings);
    delayTimeBox.setSelectedId (1 + (int) s.delayTime, juce::dontSendNotification);
    setKnob (delayFeedback, s.delayFeedback);
    setKnob (delayTone, s.delayTone);
    setKnob (delayMix, s.delayMix);
    pingPongButton.setToggleState (s.delayPingPong, juce::dontSendNotification);
    reverbTypeBox.setSelectedId (1 + (int) s.reverbType, juce::dontSendNotification);
    updateTypeTooltip();
    setKnob (reverbSize, s.reverbSize);
    setKnob (reverbTone, s.reverbTone);
    setKnob (reverbMix, s.reverbMix);
    updateKnobCaptions();
    shown = getSettings();
}

void EffectsPanel::updateTypeTooltip()
{
    const auto& spec = basssynth::reverbTypeSpec (basssynth::toReverbType (reverbTypeBox.getSelectedId() - 1));
    reverbTypeBox.setTooltip (juce::String ("Reverb type. ") + spec.name + ": " + spec.tooltip);
}

void EffectsPanel::changed()
{
    const auto from = std::exchange (shown, getSettings());
    if (onChange)
        onChange (from, shown);
}

void EffectsPanel::updateKnobCaptions (const juce::Component* leaving)
{
    for (int i = 0; i < numKnobs; ++i)
    {
        auto& knob = knobs[(size_t) i];
        const bool showValue = knob.isMouseButtonDown() || (&knob != leaving && knob.isMouseOver());
        const auto text = showValue ? knob.getTextFromValue (knob.getValue()) : juce::String (knobNames[i]);
        if (captions[(size_t) i].getText() != text)
            captions[(size_t) i].setText (text, juce::dontSendNotification);
    }
}

void EffectsPanel::mouseEnter (const juce::MouseEvent&) { updateKnobCaptions(); }
void EffectsPanel::mouseExit (const juce::MouseEvent& e) { updateKnobCaptions (e.eventComponent); }
void EffectsPanel::mouseUp (const juce::MouseEvent&) { updateKnobCaptions(); }

void EffectsPanel::paint (juce::Graphics& g)
{
    g.setColour (findColour (juce::ResizableWindow::backgroundColourId).brighter (0.06f));
    g.fillRoundedRectangle (getLocalBounds().toFloat(), 6.0f);

    // A divider between the delay and the reverb.
    g.setColour (juce::Colours::white.withAlpha (0.08f));
    const auto x = (float) reverbTitle.getX() - 16.0f;
    g.drawLine (x, 10.0f, x, (float) getHeight() - 10.0f);
}

void EffectsPanel::resized()
{
    auto area = getLocalBounds().reduced (10, 6);

    auto knobColumn = [&area, this] (int index)
    {
        auto column = area.removeFromLeft (60);
        captions[(size_t) index].setBounds (column.removeFromBottom (14));
        knobs[(size_t) index].setBounds (column.withSizeKeepingCentre (38, column.getHeight()));
    };

    auto boxColumn = [&area] (juce::ComboBox& box, juce::Label& caption, int width)
    {
        auto column = area.removeFromLeft (width);
        caption.setBounds (column.removeFromBottom (14));
        box.setBounds (column.withSizeKeepingCentre (width - 8, 24));
    };

    delayTitle.setBounds (area.removeFromLeft (60));
    boxColumn (delayTimeBox, delayTimeCaption, 124);
    area.removeFromLeft (6);
    for (int i : { delayFeedback, delayTone, delayMix })
        knobColumn (i);
    pingPongButton.setBounds (area.removeFromLeft (100).withSizeKeepingCentre (96, 24));

    area.removeFromLeft (32);
    reverbTitle.setBounds (area.removeFromLeft (64));
    boxColumn (reverbTypeBox, reverbTypeCaption, 104);
    area.removeFromLeft (6);
    for (int i : { reverbSize, reverbTone, reverbMix })
        knobColumn (i);
}
