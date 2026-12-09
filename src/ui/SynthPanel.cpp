#include "SynthPanel.h"

namespace
{
const juce::Colour oscColour { 0xffffa64d };
const juce::Colour filterColour { 0xff5ac8fa };
const juce::Colour accentColour { 0xffff6b81 };
const juce::Colour slideColour { 0xffc58cff };
const juce::Colour outColour { 0xff7ad67a };
const juce::Colour laneColour { 0xffe6d45a }; // the pattern editor's cutoff lane

juce::String formatHz (double hz)
{
    return hz >= 1000.0 ? juce::String (hz / 1000.0, 2) + " kHz" : juce::String (juce::roundToInt (hz)) + " Hz";
}

juce::String formatValue (const basssynth::ParamSpec& spec, double value)
{
    using U = basssynth::ParamUnit;
    switch (spec.unit)
    {
        case U::hz: return formatHz (value);
        case U::seconds:
            return value < 1.0 ? juce::String (juce::roundToInt (value * 1000.0)) + " ms" : juce::String (value, 2) + " s";
        case U::milliseconds: return juce::String (juce::roundToInt (value)) + " ms";
        case U::semitones:
        {
            const auto rounded = std::round (value * 10.0) / 10.0;
            return (rounded > 0.0 ? "+" : "") + juce::String (rounded, std::abs (rounded - std::round (rounded)) < 0.05 ? 0 : 1) + " st";
        }
        case U::percent: return juce::String (juce::roundToInt (value * 100.0)) + "%";
    }
    return juce::String (value, 2);
}

// Knob range for a parameter: even travel per octave for log parameters.
juce::NormalisableRange<double> rangeFor (const basssynth::ParamSpec& spec)
{
    const auto lo = (double) spec.min, hi = (double) spec.max;

    if (spec.logScale)
        return { lo, hi,
                 [] (double from, double to, double p) { return from * std::pow (to / from, p); },
                 [] (double from, double to, double v) { return std::log (v / from) / std::log (to / from); },
                 [] (double from, double to, double v) { return juce::jlimit (from, to, v); } };

    return { lo, hi };
}

juce::Colour colourFor (int param)
{
    switch (param)
    {
        case basssynth::tune: return oscColour;
        case basssynth::accent: return accentColour;
        case basssynth::slideTime: return slideColour;
        case basssynth::drive: return outColour;
        default: return filterColour;
    }
}
} // namespace

SynthPanel::SynthPanel (SynthEngine& e) : engine (e)
{
    titleLabel.setFont (juce::FontOptions (15.0f, juce::Font::bold));
    addAndMakeVisible (titleLabel);

    for (auto* b : { &sawButton, &squareButton })
    {
        b->setClickingTogglesState (true);
        b->setRadioGroupId (3001);
        b->setColour (juce::TextButton::buttonOnColourId, oscColour.darker (0.3f));
        addAndMakeVisible (b);
    }
    sawButton.setTooltip ("Sawtooth: bright and buzzy");
    squareButton.setTooltip ("Square: hollow and woody");
    sawButton.onClick = [this] { engine.setWaveform (basssynth::Waveform::saw); };
    squareButton.onClick = [this] { engine.setWaveform (basssynth::Waveform::square); };

    previewButton.setTooltip ("Hold to hear the root note of the pattern");
    previewButton.onStateChange = [this]
    {
        const bool down = previewButton.isDown();
        if (down != previewHeld)
        {
            previewHeld = down;
            if (onPreview)
                onPreview (down);
        }
    };
    addAndMakeVisible (previewButton);

    resetButton.setTooltip ("Set every knob back to its default");
    resetButton.onClick = [this] { resetSound(); };
    addAndMakeVisible (resetButton);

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

    auto setUpKnob = [this] (juce::Slider& knob, juce::Colour colour)
    {
        knob.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        knob.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
        knob.setColour (juce::Slider::rotarySliderFillColourId, colour);
        knob.setLookAndFeel (&knobLook);
        // The caption shows the value while the mouse is over the knob or dragging it.
        knob.onDragEnd = [this] { updateKnobCaptions(); };
        knob.addMouseListener (this, false);
        addAndMakeVisible (knob);
    };

    for (int i = 0; i < basssynth::kNumParams; ++i)
    {
        const auto& spec = basssynth::paramSpecs()[(size_t) i];
        auto& knob = knobs[(size_t) i];
        knob.setNormalisableRange (rangeFor (spec));
        knob.textFromValueFunction = [spec] (double v) { return formatValue (spec, v); };
        knob.setDoubleClickReturnValue (true, spec.def);
        knob.setTooltip (juce::String (spec.tooltip) + " (double-click for " + formatValue (spec, spec.def) + ")");
        setUpKnob (knob, colourFor (i));
        knob.onValueChange = [this, i] { engine.setParam (i, (float) knobs[(size_t) i].getValue()); updateKnobCaptions(); };
        styleCaption (captions[(size_t) i]);
    }

    volumeKnob.setRange (basssynth::kMinVolumeDb, basssynth::kMaxVolumeDb, 0.1);
    volumeKnob.setSkewFactorFromMidPoint (-12.0);
    volumeKnob.textFromValueFunction = [] (double db)
    {
        return db <= basssynth::kMinVolumeDb ? juce::String ("Off") : juce::String (db, 1) + " dB";
    };
    volumeKnob.setDoubleClickReturnValue (true, basssynth::kDefaultVolumeDb);
    volumeKnob.setTooltip ("Output volume (double-click for 0 dB)");
    setUpKnob (volumeKnob, juce::Colours::white.withAlpha (0.8f));
    volumeKnob.onValueChange = [this] { engine.setVolumeDb ((float) volumeKnob.getValue()); updateKnobCaptions(); };
    styleCaption (volumeCaption);

    soundChanged();
}

void SynthPanel::soundChanged()
{
    const auto sound = engine.getSound();
    (sound.waveform == basssynth::Waveform::square ? squareButton : sawButton).setToggleState (true, juce::dontSendNotification);

    for (int i = 0; i < basssynth::kNumParams; ++i)
        if (i != basssynth::cutoff || laneHz <= 0.0f)
            knobs[(size_t) i].setValue (sound.params[(size_t) i], juce::dontSendNotification);
    volumeKnob.setValue (engine.getVolumeDb(), juce::dontSendNotification);

    updateKnobCaptions();
}

void SynthPanel::paramsChanged()
{
    for (int i = 0; i < basssynth::kNumParams; ++i)
    {
        auto& knob = knobs[(size_t) i];
        const bool laneHasIt = i == basssynth::cutoff && laneHz > 0.0f;
        if (! knob.isMouseButtonDown() && ! laneHasIt)
            knob.setValue (engine.getParam (i), juce::dontSendNotification);
    }
    updateKnobCaptions();
}

void SynthPanel::setLaneCutoff (float hz)
{
    hz = hz > 0.0f ? hz : -1.0f;
    auto& knob = knobs[(size_t) basssynth::cutoff];
    const bool wasDriving = laneHz > 0.0f;
    if ((hz > 0.0f) != wasDriving)
        knob.setColour (juce::Slider::rotarySliderFillColourId, hz > 0.0f ? laneColour : colourFor (basssynth::cutoff));

    // Called every UI tick: also puts the knob back on the lane after a drag.
    const bool changed = std::abs (hz - laneHz) > 1.0e-3f;
    laneHz = hz;
    if (! knob.isMouseButtonDown() && (changed || hz > 0.0f))
    {
        const auto shown = hz > 0.0f ? (double) hz : (double) engine.getParam (basssynth::cutoff);
        if (std::abs (knob.getValue() - shown) > 1.0e-6)
        {
            knob.setValue (shown, juce::dontSendNotification);
            updateKnobCaptions();
        }
    }
}

void SynthPanel::resetSound()
{
    const basssynth::SynthSound fresh;
    engine.setSound ({ engine.getWaveform(), fresh.params });
    soundChanged();
}

void SynthPanel::updateKnobCaptions (const juce::Component* leaving)
{
    auto caption = [leaving] (juce::Slider& knob, juce::Label& label, const juce::String& name)
    {
        const bool showValue = knob.isMouseButtonDown() || (&knob != leaving && knob.isMouseOver());
        const auto text = showValue ? knob.getTextFromValue (knob.getValue()) : name;
        if (label.getText() != text)
            label.setText (text, juce::dontSendNotification);
    };

    for (int i = 0; i < basssynth::kNumParams; ++i)
        caption (knobs[(size_t) i], captions[(size_t) i], basssynth::paramSpecs()[(size_t) i].name);
    caption (volumeKnob, volumeCaption, "Volume");
}

void SynthPanel::mouseEnter (const juce::MouseEvent&) { updateKnobCaptions(); }
void SynthPanel::mouseExit (const juce::MouseEvent& e) { updateKnobCaptions (e.eventComponent); }
void SynthPanel::mouseUp (const juce::MouseEvent&) { updateKnobCaptions(); }

void SynthPanel::paint (juce::Graphics& g)
{
    g.setColour (findColour (juce::ResizableWindow::backgroundColourId).brighter (0.06f));
    g.fillRoundedRectangle (getLocalBounds().toFloat(), 6.0f);
}

void SynthPanel::resized()
{
    auto area = getLocalBounds().reduced (10, 8);

    auto top = area.removeFromTop (26);
    titleLabel.setBounds (top.removeFromLeft (60));
    sawButton.setBounds (top.removeFromLeft (64));
    top.removeFromLeft (4);
    squareButton.setBounds (top.removeFromLeft (64));
    resetButton.setBounds (top.removeFromRight (64));
    top.removeFromRight (6);
    previewButton.setBounds (top.removeFromRight (80));

    area.removeFromTop (8);

    // Knobs share the width, with a gap before Volume.
    constexpr int numSlots = basssynth::kNumParams + 1;
    const int gap = 16;
    const int slot = (area.getWidth() - gap) / numSlots;
    const int knobSize = juce::jmin (slot - 12, area.getHeight() - 18);

    auto place = [&] (juce::Slider& knob, juce::Label& label, juce::Rectangle<int> r)
    {
        label.setBounds (r.removeFromBottom (16));
        knob.setBounds (r.withSizeKeepingCentre (knobSize, knobSize));
    };

    for (int i = 0; i < basssynth::kNumParams; ++i)
        place (knobs[(size_t) i], captions[(size_t) i], area.removeFromLeft (slot));
    area.removeFromLeft (gap);
    place (volumeKnob, volumeCaption, area.removeFromLeft (slot));
}
