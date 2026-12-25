#include "MainComponent.h"

#include "ui/SettingsComponent.h"

#include <array>

MainComponent::MainComponent()
{
    session.setMidiMap (settings.getMidiMap());

    view.onSettings = [this] { openSettings(); };
    view.onProjectChanged = [this] (const juce::File& file) { settings.setLastProject (file); };
    addAndMakeVisible (view);

    // Audio (output only) and MIDI devices. Restore the last setup if there is one.
    const auto savedState = settings.getAudioDeviceState();
    const auto error = deviceManager.initialise (0, 2, savedState.get(), true);
    if (error.isNotEmpty())
    {
        DBG ("Audio device error: " << error);
    }

    if (savedState == nullptr)
        for (const auto& input : juce::MidiInput::getAvailableDevices())
            deviceManager.setMidiInputDeviceEnabled (input.identifier, true);

    deviceManager.addAudioCallback (this);
    deviceManager.addMidiInputDeviceCallback ({}, this); // all enabled MIDI inputs
    deviceManager.addChangeListener (this);

    setWantsKeyboardFocus (true);
    setSize (SynthView::defaultWidth, SynthView::defaultHeight);
    startTimerHz (30);

    // Reopen the project from last time, if it still exists.
    if (const auto last = settings.getLastProject(); last.existsAsFile())
        view.applyProject (last);
}

MainComponent::~MainComponent()
{
    stopTimer();
    deviceManager.removeChangeListener (this);
    deviceManager.removeMidiInputDeviceCallback ({}, this);
    deviceManager.removeAudioCallback (this);

    if (settingsWindow != nullptr)
        delete settingsWindow.getComponent();
}

// ---------------------------------------------------------------------------
// Audio thread

void MainComponent::audioDeviceAboutToStart (juce::AudioIODevice* device)
{
    sampleRate.store (device->getCurrentSampleRate());
    session.engine.prepare (device->getCurrentSampleRate());
}

void MainComponent::audioDeviceStopped() {}

void MainComponent::audioDeviceIOCallbackWithContext (const float* const*, int,
                                                      float* const* outputChannelData, int numOutputChannels,
                                                      int numSamples, const juce::AudioIODeviceCallbackContext&)
{
    for (int ch = 0; ch < numOutputChannels; ++ch)
        if (outputChannelData[ch] != nullptr)
            juce::FloatVectorOperations::clear (outputChannelData[ch], numSamples);

    // Notes that start or end in this block, then render with them at exact frames.
    std::array<basssynth::NoteEvent, 128> events;
    const int numEvents = session.sequencer.advance (sampleRate.load(), numSamples, events.data(), (int) events.size());
    session.engine.render (outputChannelData, numOutputChannels, numSamples, events.data(), numEvents);

    float peak = 0.0f;
    for (int ch = 0; ch < numOutputChannels; ++ch)
        if (outputChannelData[ch] != nullptr)
            peak = juce::jmax (peak, juce::FloatVectorOperations::findMaximum (outputChannelData[ch], numSamples),
                               -juce::FloatVectorOperations::findMinimum (outputChannelData[ch], numSamples));

    // Keep the highest peak until the UI reads it.
    auto previous = outputPeak.load();
    while (peak > previous && ! outputPeak.compare_exchange_weak (previous, peak)) {}
}

// ---------------------------------------------------------------------------
// MIDI thread

void MainComponent::handleIncomingMidiMessage (juce::MidiInput*, const juce::MidiMessage& message)
{
    const auto map = session.getMidiMap();
    if (! map.accepts (message.getChannel()))
        return;

    if (message.isNoteOn())
        session.engine.liveNoteOn (message.getNoteNumber(), map.isAccent (message.getVelocity()));
    else if (message.isNoteOff())
        session.engine.liveNoteOff (message.getNoteNumber());
    else if (message.isAllNotesOff() || message.isAllSoundOff())
        session.engine.allNotesOff();
    else if (message.isController())
        session.handleController (message.getControllerNumber(), message.getControllerValue());
}

// ---------------------------------------------------------------------------
// Message thread

void MainComponent::changeListenerCallback (juce::ChangeBroadcaster*)
{
    // The device setup changed (from Settings, or a device was unplugged).
    const auto state = deviceManager.createStateXml();
    settings.setAudioDeviceState (state.get());
}

void MainComponent::timerCallback()
{
    view.getTransport().setOutputLevel (outputPeak.exchange (0.0f));
}

bool MainComponent::keyPressed (const juce::KeyPress& key)
{
    return view.handleShortcut (key);
}

void MainComponent::resized()
{
    view.setBounds (getLocalBounds());
}

void MainComponent::openSettings()
{
    if (settingsWindow != nullptr)
    {
        settingsWindow->toFront (true);
        return;
    }

    auto content = std::make_unique<SettingsComponent> (deviceManager, settings, session);
    content->setSize (SettingsComponent::preferredWidth, SettingsComponent::preferredHeight);

    juce::DialogWindow::LaunchOptions options;
    options.content.setOwned (content.release());
    options.dialogTitle = "Settings";
    options.dialogBackgroundColour = getLookAndFeel().findColour (juce::ResizableWindow::backgroundColourId);
    options.escapeKeyTriggersCloseButton = true;
    options.useNativeTitleBar = true;
    options.resizable = true;
    options.componentToCentreAround = this;

    settingsWindow = options.launchAsync();
}
