#include "MainComponent.h"

#include "Timing.h"
#include "ui/ExportComponent.h"
#include "ui/SettingsComponent.h"

#include <array>

namespace
{
juce::File projectsFolder()
{
    return juce::File::getSpecialLocation (juce::File::userMusicDirectory).getChildFile ("BassSynth").getChildFile ("Projects");
}
} // namespace

MainComponent::MainComponent()
{
    updateMidiMap (settings.getMidiMap());

    // Transport
    transport.onSettings = [this] { openSettings(); };
    transport.onExport = [this] { openExport(); };
    transport.onProject = [this] (juce::Component& button) { showProjectMenu (button); };
    transport.onPlayStateChanged = [this] (bool shouldPlay)
    {
        endAudition();
        sequencer.setPlaying (shouldPlay);
        if (! shouldPlay)
        {
            engine.allNotesOff();
            engine.releaseLaneCutoff(); // the Cutoff knob is in charge again
        }
    };
    transport.onBpmChanged = [this] (double bpm)
    {
        sequencer.setBpm (bpm);
        engine.setBpm (bpm); // the delay follows the tempo
    };
    sequencer.setBpm (transport.getBpm());
    engine.setBpm (transport.getBpm());
    addAndMakeVisible (transport);

    // Synth
    synthPanel.onPreview = [this] (bool down)
    {
        if (down)
            audition (basssynth::midiNoteFor ({ 0, 0, true }, patternEditor.getPattern().transpose), false);
        else
            endAudition();
    };
    addAndMakeVisible (synthPanel);

    // Effects
    effectsPanel.setSettings (engine.getEffects());
    effectsPanel.onChange = [this] (const basssynth::EffectsSettings& fx) { engine.setEffects (fx); };
    addAndMakeVisible (effectsPanel);

    // Pattern
    patternEditor.onPatternChanged = [this] { pushPattern(); };
    patternEditor.onSwingChanged = [this] (double swing) { sequencer.setSwing (swing); };
    patternEditor.onAudition = [this] (int note, bool accent)
    {
        // While the pattern plays, the sequencer is already using the voice.
        if (! sequencer.isPlaying())
            audition (note, accent);
    };
    patternEditor.onAuditionEnd = [this] { endAudition(); };
    addAndMakeVisible (patternEditor);
    pushPattern();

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
    setSize (1100, 800);
    startTimerHz (30);

    // Reopen the project from last time, if it still exists.
    if (const auto last = settings.getLastProject(); last.existsAsFile())
        if (applyProject (last).isNotEmpty())
            resetProject();
}

MainComponent::~MainComponent()
{
    stopTimer();
    deviceManager.removeChangeListener (this);
    deviceManager.removeMidiInputDeviceCallback ({}, this);
    deviceManager.removeAudioCallback (this);

    if (settingsWindow != nullptr)
        delete settingsWindow.getComponent();
    if (exportWindow != nullptr)
        delete exportWindow.getComponent();
}

// ---------------------------------------------------------------------------
// Audio thread

void MainComponent::audioDeviceAboutToStart (juce::AudioIODevice* device)
{
    sampleRate.store (device->getCurrentSampleRate());
    engine.prepare (device->getCurrentSampleRate());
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
    const int numEvents = sequencer.advance (sampleRate.load(), numSamples, events.data(), (int) events.size());
    engine.render (outputChannelData, numOutputChannels, numSamples, events.data(), numEvents);

    float peak = 0.0f;
    for (int ch = 0; ch < numOutputChannels; ++ch)
        if (outputChannelData[ch] != nullptr)
            peak = juce::jmax (peak, juce::FloatVectorOperations::findMaximum (outputChannelData[ch], numSamples),
                               -juce::FloatVectorOperations::findMinimum (outputChannelData[ch], numSamples));

    // Keep the highest peak until the UI reads it.
    auto previous = outputPeak.load();
    while (peak > previous && ! outputPeak.compare_exchange_weak (previous, peak)) {}
}

void MainComponent::pushPattern()
{
    sequencer.setPattern (patternEditor.getPattern());
    sequencer.setSwing (patternEditor.getSwing());
}

// ---------------------------------------------------------------------------
// MIDI thread

void MainComponent::handleIncomingMidiMessage (juce::MidiInput*, const juce::MidiMessage& message)
{
    basssynth::MidiMap map;
    map.channel = midiChannel.load();
    map.accentVelocity = accentVelocity.load();

    if (! map.accepts (message.getChannel()))
        return;

    if (message.isNoteOn())
        engine.liveNoteOn (message.getNoteNumber(), map.isAccent (message.getVelocity()));
    else if (message.isNoteOff())
        engine.liveNoteOff (message.getNoteNumber());
    else if (message.isAllNotesOff() || message.isAllSoundOff())
        engine.allNotesOff();
    else if (message.isController())
        handleController (message.getControllerNumber(), message.getControllerValue());
}

void MainComponent::handleController (int cc, int value)
{
    if (cc > basssynth::MidiMap::kMaxKnobCc)
        return; // a channel mode message

    // MIDI learn: the first control moved goes to the knob waiting for one.
    int slot = learnSlot.load();
    if (slot >= 0 && learnSlot.compare_exchange_strong (slot, -1))
    {
        knobCc[(size_t) slot].store (cc);
        learnedSlot.store (slot);
    }

    for (size_t i = 0; i < knobCc.size(); ++i)
    {
        if (knobCc[i].load() != cc)
            continue;
        const int param = basssynth::MidiMap::kKnobCcParams[i];
        engine.setParam (param, basssynth::ccToParamValue (param, value));
        knobsMovedByMidi.store (true);
    }
}

void MainComponent::updateMidiMap (const basssynth::MidiMap& map)
{
    midiChannel.store (map.channel);
    accentVelocity.store (map.accentVelocity);
    for (size_t i = 0; i < knobCc.size(); ++i)
        knobCc[i].store (basssynth::clampCcNumber (map.knobCc[i]));
}

void MainComponent::startMidiLearn (int slot)
{
    learnSlot.store (slot >= 0 && slot < basssynth::MidiMap::kNumKnobCcs ? slot : -1);
}

void MainComponent::finishMidiLearn (int slot)
{
    const int cc = knobCc[(size_t) slot].load();

    // The Settings window shows the new CC and saves it; if it has closed, save here.
    if (settingsWindow != nullptr)
        if (auto* content = dynamic_cast<SettingsComponent*> (settingsWindow->getContentComponent()))
        {
            content->ccLearned (slot, cc);
            return;
        }

    auto map = settings.getMidiMap();
    map.knobCc[(size_t) slot] = cc;
    settings.setMidiMap (map);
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
    transport.setOutputLevel (outputPeak.exchange (0.0f));
    patternEditor.setPlayheadStep (sequencer.isPlaying() ? sequencer.stepAt (sequencer.getBeatPosition()) : -1);

    // MIDI CCs turn knobs on the MIDI thread; move the knobs on screen to match.
    if (knobsMovedByMidi.exchange (false))
        synthPanel.paramsChanged();

    // While the pattern plays, its cutoff lane turns the Cutoff knob on screen.
    synthPanel.setLaneCutoff (engine.getLaneCutoff());

    if (const int slot = learnedSlot.exchange (-1); slot >= 0)
        finishMidiLearn (slot);

    // Learning only lasts while the Settings window is open.
    if (settingsWindow == nullptr)
        learnSlot.store (-1);
}

void MainComponent::audition (int note, bool accent)
{
    if (auditionNote >= 0)
        engine.previewNoteOff (auditionNote);
    auditionNote = note;
    engine.previewNoteOn (note, accent);
}

void MainComponent::endAudition()
{
    if (auditionNote >= 0)
        engine.previewNoteOff (auditionNote);
    auditionNote = -1;
}

void MainComponent::openSettings()
{
    if (settingsWindow != nullptr)
    {
        settingsWindow->toFront (true);
        return;
    }

    auto content = std::make_unique<SettingsComponent> (deviceManager, settings);
    content->onMidiMapChanged = [this] (const basssynth::MidiMap& map) { updateMidiMap (map); };
    content->onLearn = [this] (int slot) { startMidiLearn (slot); };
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

// ---------------------------------------------------------------------------
// Projects

bool MainComponent::hasContent() const
{
    // Anything that differs from a new project.
    const auto current = captureProject();
    const ProjectState fresh;
    return ! (current.patterns == fresh.patterns) || ! (current.sound == fresh.sound)
        || ! (current.effects == fresh.effects)
        || ! juce::approximatelyEqual (current.volumeDb, fresh.volumeDb)
        || ! juce::approximatelyEqual (current.swing, fresh.swing);
}

void MainComponent::showProjectMenu (juce::Component& button)
{
    juce::PopupMenu menu;
    menu.addItem ("New Project", [this] { newProject(); });
    menu.addItem ("Open Project...", [this] { openProject(); });
    menu.addSeparator();
    menu.addItem ("Save Project", [this] { saveProject (false); });
    menu.addItem ("Save Project As...", [this] { saveProject (true); });
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&button));
}

bool MainComponent::keyPressed (const juce::KeyPress& key)
{
    const auto cmd = juce::ModifierKeys::commandModifier;

    if (key == juce::KeyPress ('s', cmd | juce::ModifierKeys::shiftModifier, 0)) { saveProject (true); return true; }
    if (key == juce::KeyPress ('s', cmd, 0)) { saveProject (false); return true; }
    if (key == juce::KeyPress ('o', cmd, 0)) { openProject(); return true; }
    if (key == juce::KeyPress ('n', cmd, 0)) { newProject(); return true; }
    if (key == juce::KeyPress::spaceKey)
    {
        transport.togglePlay();
        return true;
    }
    return false;
}

void MainComponent::parentHierarchyChanged()
{
    updateWindowTitle();
}

void MainComponent::updateWindowTitle()
{
    if (auto* window = findParentComponentOfClass<juce::DocumentWindow>())
        window->setName (projectFile == juce::File()
                             ? juce::String ("BassSynth")
                             : projectFile.getFileNameWithoutExtension() + " - BassSynth");
}

void MainComponent::applyState (const ProjectState& state)
{
    transport.setPlaying (false);
    sequencer.setPlaying (false);
    endAudition();
    engine.allNotesOff();
    engine.releaseLaneCutoff();

    engine.setSound (state.sound);
    engine.setVolumeDb (state.volumeDb);
    synthPanel.soundChanged();
    engine.setEffects (state.effects);
    effectsPanel.setSettings (state.effects);

    patternEditor.setPatterns (state.patterns, state.currentPattern);
    patternEditor.setSwing (state.swing);
    pushPattern();

    transport.setBpm (state.bpm);
    sequencer.setBpm (state.bpm);
    engine.setBpm (state.bpm);
}

void MainComponent::resetProject()
{
    applyState (ProjectState());
    projectFile = juce::File();
    updateWindowTitle();
}

void MainComponent::newProject()
{
    if (! hasContent())
    {
        resetProject();
        settings.setLastProject ({});
        return;
    }

    const auto options = juce::MessageBoxOptions()
                             .withIconType (juce::MessageBoxIconType::QuestionIcon)
                             .withTitle ("New project")
                             .withMessage ("Start again from the default sound and the starter pattern? Anything not saved will be lost.")
                             .withButton ("Clear", 1)
                             .withButton ("Cancel", 0)
                             .withAssociatedComponent (this);

    juce::AlertWindow::showAsync (options, [safe = juce::Component::SafePointer<MainComponent> (this)] (int result)
    {
        if (result == 1 && safe != nullptr)
        {
            safe->resetProject();
            safe->settings.setLastProject ({});
        }
    });
}

ProjectState MainComponent::captureProject() const
{
    ProjectState state;
    state.bpm = transport.getBpm();
    state.swing = patternEditor.getSwing();
    state.sound = engine.getSound();
    state.volumeDb = engine.getVolumeDb();
    state.effects = engine.getEffects();
    state.patterns = patternEditor.getPatterns();
    state.currentPattern = patternEditor.getCurrentIndex();
    return state;
}

juce::String MainComponent::applyProject (const juce::File& file)
{
    ProjectState state;
    if (const auto error = project::load (file, state); error.isNotEmpty())
        return error;

    applyState (state);
    projectFile = file;
    settings.setLastProject (file);
    updateWindowTitle();
    return {};
}

void MainComponent::openProjectFile (const juce::File& file)
{
    if (const auto error = applyProject (file); error.isNotEmpty())
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Could not open project", error, {}, this);
}

void MainComponent::openProject()
{
    projectsFolder().createDirectory();
    fileChooser = std::make_unique<juce::FileChooser> ("Open a BassSynth project", projectsFolder(), "*.basssynth");
    fileChooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                              [this] (const juce::FileChooser& chooser)
                              {
                                  const auto file = chooser.getResult();
                                  if (file != juce::File())
                                      openProjectFile (file);
                              });
}

void MainComponent::saveProject (bool chooseLocation)
{
    auto writeTo = [this] (const juce::File& file)
    {
        if (const auto error = project::save (captureProject(), file); error.isNotEmpty())
        {
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Could not save project",
                                                    error, {}, this);
            return;
        }

        projectFile = file;
        settings.setLastProject (file);
        updateWindowTitle();
    };

    if (! chooseLocation && projectFile != juce::File())
    {
        writeTo (projectFile);
        return;
    }

    const auto suggested = projectFile != juce::File() ? projectFile : projectsFolder().getChildFile ("Untitled.basssynth");
    projectsFolder().createDirectory();

    fileChooser = std::make_unique<juce::FileChooser> ("Save BassSynth project", suggested, "*.basssynth");
    fileChooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::warnAboutOverwriting,
                              [writeTo] (const juce::FileChooser& chooser)
                              {
                                  const auto chosen = chooser.getResult();
                                  if (chosen != juce::File())
                                      writeTo (project::withExtension (chosen));
                              });
}

void MainComponent::openFiles (const juce::StringArray& files)
{
    for (const auto& f : files)
    {
        const juce::File file (juce::File::getCurrentWorkingDirectory().getChildFile (f.unquoted()));
        if (file.existsAsFile() && file.hasFileExtension (project::extension))
        {
            openProjectFile (file);
            return;
        }
    }
}

bool MainComponent::isInterestedInFileDrag (const juce::StringArray& files)
{
    for (const auto& f : files)
        if (juce::File (f).hasFileExtension (project::extension))
            return true;
    return false;
}

void MainComponent::filesDropped (const juce::StringArray& files, int, int)
{
    openFiles (files);
}

// ---------------------------------------------------------------------------
// Layout

void MainComponent::paint (juce::Graphics& g)
{
    g.fillAll (getLookAndFeel().findColour (juce::ResizableWindow::backgroundColourId));
}

void MainComponent::resized()
{
    auto area = getLocalBounds().reduced (12);

    transport.setBounds (area.removeFromTop (48));
    area.removeFromTop (12);
    synthPanel.setBounds (area.removeFromTop (SynthPanel::preferredHeight));
    area.removeFromTop (12);
    effectsPanel.setBounds (area.removeFromTop (EffectsPanel::preferredHeight));
    area.removeFromTop (12);
    patternEditor.setBounds (area);
}

// ---------------------------------------------------------------------------
// Export

namespace
{
// Renders on a worker thread behind a progress window with a Cancel button.
class ExportJob final : public juce::ThreadWithProgressWindow
{
public:
    ExportJob (exporter::Pattern p, exporter::Options o, juce::File f, juce::Component* owner)
        : juce::ThreadWithProgressWindow ("Exporting...", true, true, 10000, {}, owner),
          pattern (std::move (p)), options (o), file (std::move (f))
    {
        setStatusMessage ("Rendering " + exporter::fileFor (file, options.format).getFileName());
    }

    void run() override
    {
        error = exporter::exportPattern (pattern, options, file, result, [this] (double fraction)
        {
            setProgress (fraction);
            return ! threadShouldExit();
        });
    }

    void threadComplete (bool userPressedCancel) override
    {
        if (userPressedCancel || result.cancelled)
        {
            // exportPattern removed the partial file.
        }
        else if (error.isNotEmpty())
        {
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Export failed", error);
        }
        else if (result.file != juce::File())
        {
            const auto saved = result.file;
            juce::String text = "Saved " + saved.getFileName() + " to " + saved.getParentDirectory().getFullPathName() + ".";

            if (result.clipped (options))
                text << "\n\nIt peaks at +" << juce::String (juce::Decibels::gainToDecibels (result.peak), 1)
                     << " dB, so it clips. Turn the volume down, or export as 32-bit float WAV.";

            const auto box = juce::MessageBoxOptions()
                                 .withIconType (result.clipped (options) ? juce::MessageBoxIconType::WarningIcon
                                                                         : juce::MessageBoxIconType::InfoIcon)
                                 .withTitle ("Export finished")
                                 .withMessage (text)
                                 .withButton ("Show in Finder", 1)
                                 .withButton ("OK", 0);

            juce::AlertWindow::showAsync (box, [saved] (int choice)
            {
                if (choice == 1)
                    saved.revealToUser();
            });
        }

        delete this;
    }

private:
    exporter::Pattern pattern;
    exporter::Options options;
    juce::File file;
    exporter::Result result;
    juce::String error;
};
} // namespace

exporter::Pattern MainComponent::capturePattern() const
{
    exporter::Pattern p;
    p.bpm = transport.getBpm();
    p.swing = patternEditor.getSwing();
    p.sound = engine.getSound();
    p.volumeDb = engine.getVolumeDb();
    p.effects = engine.getEffects();
    p.pattern = patternEditor.getPattern();
    return p;
}

void MainComponent::openExport()
{
    if (exportWindow != nullptr)
    {
        exportWindow->toFront (true);
        return;
    }

    auto content = std::make_unique<ExportComponent> (settings.getExportOptions(), [this] { return capturePattern(); });
    content->onExport = [this] (const exporter::Options& options)
    {
        settings.setExportOptions (options);
        if (exportWindow != nullptr)
            exportWindow->exitModalState (0);
        chooseExportFile (options);
    };
    content->onCancel = [this]
    {
        if (exportWindow != nullptr)
            exportWindow->exitModalState (0);
    };
    content->setSize (ExportComponent::preferredWidth, ExportComponent::preferredHeight);

    juce::DialogWindow::LaunchOptions options;
    options.content.setOwned (content.release());
    options.dialogTitle = "Export Pattern";
    options.dialogBackgroundColour = getLookAndFeel().findColour (juce::ResizableWindow::backgroundColourId);
    options.escapeKeyTriggersCloseButton = true;
    options.useNativeTitleBar = true;
    options.resizable = false;
    options.componentToCentreAround = this;

    exportWindow = options.launchAsync();
}

void MainComponent::chooseExportFile (const exporter::Options& options)
{
    const auto folder = settings.getExportFolder();
    folder.createDirectory();

    const auto base = projectFile != juce::File() ? projectFile.getFileNameWithoutExtension() : juce::String ("Bassline");
    const auto name = base + " - Pattern " + juce::String (patternEditor.getCurrentIndex() + 1);
    const auto ext = juce::String (exporter::extension (options.format));
    const auto suggested = folder.getChildFile (name + ext);

    fileChooser = std::make_unique<juce::FileChooser> ("Export pattern as " + ext.substring (1).toUpperCase(), suggested,
                                                       options.format == exporter::Format::aiff ? "*.aif;*.aiff" : "*.wav");
    fileChooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::warnAboutOverwriting,
                              [this, options] (const juce::FileChooser& chooser)
                              {
                                  const auto chosen = chooser.getResult();
                                  if (chosen == juce::File())
                                      return;

                                  settings.setExportFolder (chosen.getParentDirectory());
                                  runExport (options, chosen);
                              });
}

void MainComponent::runExport (const exporter::Options& options, const juce::File& file)
{
    // The job deletes itself when it finishes.
    (new ExportJob (capturePattern(), options, file, this))->launchThread();
}
