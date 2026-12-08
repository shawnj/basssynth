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

    // Knob controllers
    styleHeader (ccHeader);
    addAndMakeVisible (ccHeader);

    for (int i = 0; i < basssynth::MidiMap::kNumKnobCcs; ++i)
    {
        auto& row = ccRows[(size_t) i];
        const auto& spec = basssynth::paramSpecs()[(size_t) basssynth::MidiMap::kKnobCcParams[(size_t) i]];

        row.label.setText (spec.name, juce::dontSendNotification);
        row.box.addItem ("None", 1);
        for (int cc = 0; cc <= basssynth::MidiMap::kMaxKnobCc; ++cc)
            row.box.addItem ("CC " + juce::String (cc), cc + 2);
        row.box.setSelectedId (map.knobCc[(size_t) i] + 2, juce::dontSendNotification);
        row.box.setTooltip (juce::String ("The MIDI controller that turns ") + spec.name);
        row.box.onChange = [this] { midiMapEdited(); };

        row.learn.setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xff5ac8fa).darker (0.4f));
        row.learn.setTooltip ("Press, then move a knob or fader on your MIDI controller to use it for " + juce::String (spec.name));
        row.learn.onClick = [this, i] { learnClicked (i); };

        for (auto* c : std::initializer_list<juce::Component*> { &row.label, &row.box, &row.learn })
            addAndMakeVisible (c);
    }

    ccDefaults.setTooltip ("Cutoff CC 74, Res CC 71, Env Mod CC 12, Decay CC 75");
    ccDefaults.onClick = [this]
    {
        for (size_t i = 0; i < ccRows.size(); ++i)
            ccRows[i].box.setSelectedId (basssynth::MidiMap::kDefaultKnobCcs[i] + 2, juce::dontSendNotification);
        midiMapEdited();
    };
    addAndMakeVisible (ccDefaults);

    ccHelp.setText ("Pick a CC for each knob, or press Learn and move a control on your MIDI controller.",
                    juce::dontSendNotification);
    ccHelp.setColour (juce::Label::textColourId, juce::Colours::white.withAlpha (0.6f));
    addAndMakeVisible (ccHelp);
}

SettingsComponent::~SettingsComponent()
{
    if (learningSlot >= 0 && onLearn)
        onLearn (-1);
}

void SettingsComponent::learnClicked (int slot)
{
    // A second press cancels.
    const int next = learningSlot == slot ? -1 : slot;
    showLearning (next);
    if (onLearn)
        onLearn (next);
}

void SettingsComponent::showLearning (int slot)
{
    learningSlot = slot;
    for (int i = 0; i < (int) ccRows.size(); ++i)
    {
        auto& b = ccRows[(size_t) i].learn;
        const bool on = i == slot;
        b.setButtonText (on ? "Move a control" : "Learn");
        b.setToggleState (on, juce::dontSendNotification);
    }
}

void SettingsComponent::ccLearned (int slot, int cc)
{
    if (slot < 0 || slot >= (int) ccRows.size())
        return;
    ccRows[(size_t) slot].box.setSelectedId (basssynth::clampCcNumber (cc) + 2, juce::dontSendNotification);
    showLearning (-1);
    midiMapEdited();
}

void SettingsComponent::midiMapEdited()
{
    basssynth::MidiMap map;
    map.channel = basssynth::clampMidiChannel (channelBox.getSelectedId() - 1);
    map.accentVelocity = basssynth::clampAccentVelocity ((int) accentSlider.getValue());
    for (size_t i = 0; i < ccRows.size(); ++i)
        map.knobCc[i] = basssynth::clampCcNumber (ccRows[i].box.getSelectedId() - 2);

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
    const int fixedHeight = (rowH + gap) * 8 + 12 + 12;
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

    area.removeFromTop (12);

    // Knob controllers, two to a row: name, CC, Learn.
    {
        auto r = row();
        ccDefaults.setBounds (r.removeFromRight (80));
        ccHeader.setBounds (r);
    }
    for (size_t i = 0; i < ccRows.size(); i += 2)
    {
        auto r = row();
        const int half = r.getWidth() / 2;
        for (size_t j = i; j < juce::jmin (i + 2, ccRows.size()); ++j)
        {
            auto cell = r.removeFromLeft (half).withTrimmedRight (12);
            auto& cc = ccRows[j];
            cc.label.setBounds (cell.removeFromLeft (70));
            cc.learn.setBounds (cell.removeFromRight (112));
            cell.removeFromRight (6);
            cc.box.setBounds (cell);
        }
    }
    ccHelp.setBounds (row());
}
