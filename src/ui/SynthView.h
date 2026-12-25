#pragma once

#include "AppSettings.h"
#include "engine/PatternExporter.h"
#include "session/SynthSession.h"
#include "ui/EffectsPanel.h"
#include "ui/PatternEditor.h"
#include "ui/SynthPanel.h"
#include "ui/TransportBar.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <memory>

// The synth's window content, shared by the app and the plugin: transport bar,
// the synth panel, the effects and the pattern editor. It shows and edits a
// SynthSession, and has the project and export commands.
//
// In a plugin the host plays, sets the tempo and may automate the controls, so
// the view has no Play or BPM and keeps its controls up to date.
class SynthView final : public juce::Component,
                        public juce::FileDragAndDropTarget,
                        private juce::Timer
{
public:
    enum class Mode
    {
        app,
        plugin
    };

    SynthView (SynthSession& session, AppSettings& settings, Mode mode);
    ~SynthView() override;

    static constexpr int defaultWidth = 1100, defaultHeight = 800;

    // The Settings button.
    std::function<void()> onSettings;
    // A project was opened, saved or closed (then the file is invalid).
    std::function<void (const juce::File& file)> onProjectChanged;

    TransportBar& getTransport() { return transport; }

    // Opens a project file. Returns an error message, or empty on success.
    juce::String applyProject (const juce::File& file);

    // Opens the first .basssynth project among files (command line / Finder "Open With").
    void openFiles (const juce::StringArray& files);

    // The app's keyboard shortcuts. Returns true if key was one.
    bool handleShortcut (const juce::KeyPress& key);

    void paint (juce::Graphics& g) override;
    void resized() override;
    void parentHierarchyChanged() override;
    // A dropped .basssynth file opens that project.
    bool isInterestedInFileDrag (const juce::StringArray& files) override;
    void filesDropped (const juce::StringArray& files, int x, int y) override;

private:
    void timerCallback() override;
    void showSession();
    void audition (int note, bool accent);
    void endAudition();
    bool isPatternPlaying() const;
    // Export
    void openExport();
    void chooseExportFile (const exporter::Options& options);
    void runExport (const exporter::Options& options, const juce::File& file);
    // Projects
    void showProjectMenu (juce::Component& button);
    void newProject();
    void openProject();
    void openProjectFile (const juce::File& file);
    void saveProject (bool chooseLocation);
    void resetProject();
    void projectChanged();
    void updateWindowTitle();

    SynthSession& session;
    AppSettings& settings;
    const Mode mode;

    TransportBar transport;
    SynthPanel synthPanel;
    EffectsPanel effectsPanel;
    PatternEditor patternEditor;
    int auditionNote = -1;
    int shownGeneration = -1;

    juce::Component::SafePointer<juce::DialogWindow> exportWindow;
    std::unique_ptr<juce::FileChooser> fileChooser;
    std::unique_ptr<juce::ThreadWithProgressWindow> exportJob;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SynthView)
};
