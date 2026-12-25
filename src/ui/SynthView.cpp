#include "SynthView.h"

#include "ui/ExportComponent.h"

namespace
{
juce::File projectsFolder()
{
    return juce::File::getSpecialLocation (juce::File::userMusicDirectory).getChildFile ("BassSynth").getChildFile ("Projects");
}
} // namespace

SynthView::SynthView (SynthSession& s, AppSettings& a, Mode m)
    : session (s), settings (a), mode (m), transport (m == Mode::plugin), synthPanel (s.engine)
{
    // Transport
    transport.onSettings = [this] { if (onSettings) onSettings(); };
    transport.onExport = [this] { openExport(); };
    transport.onProject = [this] (juce::Component& button) { showProjectMenu (button); };
    transport.onPlayStateChanged = [this] (bool shouldPlay)
    {
        endAudition();
        session.setPlaying (shouldPlay);
    };
    transport.onPatternChanged = [this] (bool on) { session.sequencer.setPatternOn (on); };
    transport.onBpmChanged = [this] (double bpm) { session.setBpm (bpm); };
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
    effectsPanel.onChange = [this] (const basssynth::EffectsSettings& from, const basssynth::EffectsSettings& to)
    {
        session.engine.changeEffects (from, to);
    };
    addAndMakeVisible (effectsPanel);

    // Pattern
    patternEditor.onPatternChanged = [this] { session.setPattern (patternEditor.getCurrentIndex(), patternEditor.getPattern()); };
    patternEditor.onPatternSelected = [this] (int index) { session.sequencer.setCurrentPattern (index); };
    patternEditor.onSwingChanged = [this] (double swing) { session.sequencer.setSwing (swing); };
    patternEditor.onAudition = [this] (int note, bool accent)
    {
        // While the pattern plays, the sequencer is already using the voice.
        if (! isPatternPlaying())
            audition (note, accent);
    };
    patternEditor.onAuditionEnd = [this] { endAudition(); };
    addAndMakeVisible (patternEditor);

    showSession();
    setSize (defaultWidth, defaultHeight);
    startTimerHz (30);
}

SynthView::~SynthView()
{
    stopTimer();
    endAudition();

    if (exportWindow != nullptr)
        delete exportWindow.getComponent();
}

bool SynthView::isPatternPlaying() const
{
    return session.sequencer.isPlaying() && session.sequencer.isPatternOn();
}

void SynthView::timerCallback()
{
    // Something other than this window replaced the session, such as a host
    // restoring a plugin.
    if (session.getGeneration() != shownGeneration)
        showSession();

    if (mode == Mode::plugin)
    {
        transport.setHostTempo (session.getBpm());
        transport.setPatternOn (session.sequencer.isPatternOn());
        effectsPanel.refresh (session.engine.getEffects());
        patternEditor.refresh (session.sequencer.getCurrentPattern(), session.sequencer.getSwing());
    }

    // MIDI CCs (and a host) turn knobs on other threads; move the knobs on
    // screen to match. While the pattern plays, its cutoff lane turns Cutoff.
    synthPanel.refresh();
    synthPanel.setLaneCutoff (session.engine.getLaneCutoff());

    patternEditor.setPlayheadStep (isPatternPlaying() ? session.sequencer.stepAt (session.sequencer.getBeatPosition()) : -1);
}

// Updates every control from the session, after it changed as a whole.
void SynthView::showSession()
{
    shownGeneration = session.getGeneration();
    const auto state = session.capture();
    endAudition();
    synthPanel.soundChanged();
    effectsPanel.setSettings (state.effects);
    patternEditor.setPatterns (state.patterns, state.currentPattern);
    patternEditor.setSwing (state.swing);
    transport.setBpm (state.bpm);
    transport.setPlaying (session.sequencer.isPlaying());
    updateWindowTitle();
}

void SynthView::audition (int note, bool accent)
{
    if (auditionNote >= 0)
        session.engine.previewNoteOff (auditionNote);
    auditionNote = note;
    session.engine.previewNoteOn (note, accent);
}

void SynthView::endAudition()
{
    if (auditionNote >= 0)
        session.engine.previewNoteOff (auditionNote);
    auditionNote = -1;
}

// ---------------------------------------------------------------------------
// Projects

void SynthView::showProjectMenu (juce::Component& button)
{
    juce::PopupMenu menu;
    menu.addItem ("New Project", [this] { newProject(); });
    menu.addItem ("Open Project...", [this] { openProject(); });
    menu.addSeparator();
    menu.addItem ("Save Project", [this] { saveProject (false); });
    menu.addItem ("Save Project As...", [this] { saveProject (true); });
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&button).withDeletionCheck (*this));
}

bool SynthView::handleShortcut (const juce::KeyPress& key)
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

void SynthView::parentHierarchyChanged()
{
    updateWindowTitle();
}

void SynthView::updateWindowTitle()
{
    if (mode == Mode::plugin)
        return; // the window belongs to the host

    const auto projectFile = session.getProjectFile();
    if (auto* window = findParentComponentOfClass<juce::DocumentWindow>())
        window->setName (projectFile == juce::File()
                             ? juce::String ("BassSynth")
                             : projectFile.getFileNameWithoutExtension() + " - BassSynth");
}

// Remembered by whoever owns this view.
void SynthView::projectChanged()
{
    updateWindowTitle();
    if (onProjectChanged)
        onProjectChanged (session.getProjectFile());
}

void SynthView::resetProject()
{
    session.reset();
    showSession();
    projectChanged();
}

void SynthView::newProject()
{
    if (! session.hasContent())
    {
        resetProject();
        return;
    }

    const auto options = juce::MessageBoxOptions()
                             .withIconType (juce::MessageBoxIconType::QuestionIcon)
                             .withTitle ("New project")
                             .withMessage ("Start again from the default sound and patterns? Anything not saved will be lost.")
                             .withButton ("Clear", 1)
                             .withButton ("Cancel", 0)
                             .withAssociatedComponent (this);

    juce::AlertWindow::showAsync (options, [safe = juce::Component::SafePointer<SynthView> (this)] (int result)
    {
        if (result == 1 && safe != nullptr)
            safe->resetProject();
    });
}

juce::String SynthView::applyProject (const juce::File& file)
{
    ProjectState state;
    if (const auto error = project::load (file, state); error.isNotEmpty())
        return error;

    session.apply (state);
    session.setProjectFile (file);
    showSession();
    projectChanged();
    return {};
}

void SynthView::openProjectFile (const juce::File& file)
{
    if (const auto error = applyProject (file); error.isNotEmpty())
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Could not open project", error, {}, this);
}

void SynthView::openProject()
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

void SynthView::saveProject (bool chooseLocation)
{
    auto writeTo = [this] (const juce::File& file)
    {
        if (const auto error = project::save (session.capture(), file); error.isNotEmpty())
        {
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Could not save project",
                                                    error, {}, this);
            return;
        }

        session.setProjectFile (file);
        projectChanged();
    };

    const auto projectFile = session.getProjectFile();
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

void SynthView::openFiles (const juce::StringArray& files)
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

bool SynthView::isInterestedInFileDrag (const juce::StringArray& files)
{
    for (const auto& f : files)
        if (juce::File (f).hasFileExtension (project::extension))
            return true;
    return false;
}

void SynthView::filesDropped (const juce::StringArray& files, int, int)
{
    openFiles (files);
}

// ---------------------------------------------------------------------------
// Layout

void SynthView::paint (juce::Graphics& g)
{
    g.fillAll (getLookAndFeel().findColour (juce::ResizableWindow::backgroundColourId));
}

void SynthView::resized()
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

        if (onFinished)
            onFinished(); // deletes this
    }

    std::function<void()> onFinished;

private:
    exporter::Pattern pattern;
    exporter::Options options;
    juce::File file;
    exporter::Result result;
    juce::String error;
};
} // namespace

void SynthView::openExport()
{
    if (exportWindow != nullptr)
    {
        exportWindow->toFront (true);
        return;
    }

    auto content = std::make_unique<ExportComponent> (settings.getExportOptions(), [this] { return session.capturePattern(); });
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

void SynthView::chooseExportFile (const exporter::Options& options)
{
    const auto folder = settings.getExportFolder();
    folder.createDirectory();

    const auto projectFile = session.getProjectFile();
    const auto base = projectFile != juce::File() ? projectFile.getFileNameWithoutExtension() : juce::String ("Bassline");
    const auto name = base + " - Pattern " + juce::String (session.sequencer.getCurrentPattern() + 1);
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

void SynthView::runExport (const exporter::Options& options, const juce::File& file)
{
    // Owned here, so closing the window cancels an export that is still running.
    auto job = std::make_unique<ExportJob> (session.capturePattern(), options, file, this);
    job->onFinished = [this] { exportJob.reset(); };
    exportJob = std::move (job);
    exportJob->launchThread();
}
