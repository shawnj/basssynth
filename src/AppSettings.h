#pragma once

#include "MidiMap.h"
#include "engine/PatternExporter.h"

#include <juce_data_structures/juce_data_structures.h>

// Persistent app preferences, stored in
// ~/Library/Application Support/BassSynth/BassSynth.settings on macOS. The
// plugin has its own file there, so the two never overwrite each other.
class AppSettings
{
public:
    explicit AppSettings (const juce::String& fileName = "BassSynth");

    // The project file that was open when the app last quit (invalid if none).
    juce::File getLastProject() const;
    void setLastProject (const juce::File& file);

    basssynth::MidiMap getMidiMap() const;
    void setMidiMap (const basssynth::MidiMap& map);

    // The choices made in the Export window last time, and where files went.
    exporter::Options getExportOptions() const;
    void setExportOptions (const exporter::Options& options);
    juce::File getExportFolder() const;
    void setExportFolder (const juce::File& folder);

    // Audio/MIDI device setup as produced by AudioDeviceManager::createStateXml().
    std::unique_ptr<juce::XmlElement> getAudioDeviceState() const;
    void setAudioDeviceState (const juce::XmlElement* state);

private:
    juce::PropertiesFile& props() const;

    mutable juce::ApplicationProperties appProperties;
};
