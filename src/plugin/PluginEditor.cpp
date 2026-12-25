#include "PluginEditor.h"

#include "ui/MidiMapEditor.h"

namespace
{
constexpr double minScale = 0.6, maxScale = 2.0;

// Settings that belong to this copy of the plugin, saved with the host's
// project. The host has the rest (audio device, sample rate, MIDI inputs).
class PluginSettings final : public juce::Component
{
public:
    explicit PluginSettings (SynthSession& session) : midiMap (session)
    {
        addAndMakeVisible (midiMap);
        setSize (620, MidiMapEditor::preferredHeight + 24);
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (getLookAndFeel().findColour (juce::ResizableWindow::backgroundColourId));
    }

    void resized() override { midiMap.setBounds (getLocalBounds().reduced (12)); }

private:
    MidiMapEditor midiMap;
};
} // namespace

BassSynthEditor::BassSynthEditor (BassSynthProcessor& p)
    : AudioProcessorEditor (p), synth (p), view (p.session, p.settings, SynthView::Mode::plugin)
{
    view.onSettings = [this] { openSettings(); };
    addAndMakeVisible (view);

    const int saved = synth.editorWidth.load(); // read first: every resize below stores it
    constexpr int w = SynthView::defaultWidth, h = SynthView::defaultHeight;
    setResizable (true, true);
    getConstrainer()->setFixedAspectRatio ((double) w / h);
    setResizeLimits (juce::roundToInt (w * minScale), juce::roundToInt (h * minScale),
                     juce::roundToInt (w * maxScale), juce::roundToInt (h * maxScale));

    const int width = saved > 0 ? juce::jlimit (juce::roundToInt (w * minScale), juce::roundToInt (w * maxScale), saved) : w;
    setSize (width, juce::roundToInt ((double) width * h / w));
    startTimerHz (30);
}

BassSynthEditor::~BassSynthEditor()
{
    stopTimer();
    if (settingsWindow != nullptr)
        delete settingsWindow.getComponent();

    // Whatever was edited since the last tick, and any gesture still open.
    synth.tellHostAboutEdits (true);
}

void BassSynthEditor::paint (juce::Graphics& g)
{
    g.fillAll (getLookAndFeel().findColour (juce::ResizableWindow::backgroundColourId));
}

void BassSynthEditor::resized()
{
    // The view keeps its own size and is scaled, so everything stays in proportion.
    view.setTransform (juce::AffineTransform::scale ((float) getWidth() / (float) SynthView::defaultWidth));
    synth.editorWidth = getWidth();
}

void BassSynthEditor::openSettings()
{
    if (settingsWindow != nullptr)
    {
        settingsWindow->toFront (true);
        return;
    }

    juce::DialogWindow::LaunchOptions options;
    options.content.setOwned (new PluginSettings (synth.session));
    options.dialogTitle = "BassSynth Settings";
    options.dialogBackgroundColour = getLookAndFeel().findColour (juce::ResizableWindow::backgroundColourId);
    options.escapeKeyTriggersCloseButton = true;
    options.useNativeTitleBar = true;
    options.resizable = false;
    options.componentToCentreAround = this;
    settingsWindow = options.launchAsync();
}
