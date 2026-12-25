#include "AppSettings.h"

namespace
{
const juce::Identifier midiChannelKey { "midiChannel" };
const juce::Identifier accentVelocityKey { "accentVelocity" };
const juce::Identifier audioDeviceStateKey { "audioDeviceState" };

// "midiCc.cutoff" and so on: the CC number a knob follows (-1 = none).
juce::String knobCcKey (size_t slot)
{
    const auto param = basssynth::MidiMap::kKnobCcParams[slot];
    return "midiCc." + juce::String (basssynth::paramSpecs()[(size_t) param].id);
}
} // namespace

AppSettings::AppSettings (const juce::String& fileName)
{
    juce::PropertiesFile::Options options;
    options.applicationName = fileName;
    options.filenameSuffix = "settings";
    options.folderName = "BassSynth";
    options.osxLibrarySubFolder = "Application Support";
    options.storageFormat = juce::PropertiesFile::storeAsXML;
    appProperties.setStorageParameters (options);
}

juce::PropertiesFile& AppSettings::props() const
{
    return *appProperties.getUserSettings();
}

juce::File AppSettings::getLastProject() const
{
    const auto path = props().getValue ("lastProject");
    return path.isNotEmpty() ? juce::File (path) : juce::File();
}

void AppSettings::setLastProject (const juce::File& file)
{
    props().setValue ("lastProject", file == juce::File() ? juce::String() : file.getFullPathName());
    props().saveIfNeeded();
}

basssynth::MidiMap AppSettings::getMidiMap() const
{
    basssynth::MidiMap map;
    map.channel = basssynth::clampMidiChannel (props().getIntValue (midiChannelKey.toString(), 0));
    map.accentVelocity = basssynth::clampAccentVelocity (
        props().getIntValue (accentVelocityKey.toString(), basssynth::MidiMap::kDefaultAccentVelocity));
    for (size_t i = 0; i < map.knobCc.size(); ++i)
        map.knobCc[i] = basssynth::clampCcNumber (props().getIntValue (knobCcKey (i), basssynth::MidiMap::kDefaultKnobCcs[i]));
    return map;
}

void AppSettings::setMidiMap (const basssynth::MidiMap& map)
{
    props().setValue (midiChannelKey.toString(), map.channel);
    props().setValue (accentVelocityKey.toString(), map.accentVelocity);
    for (size_t i = 0; i < map.knobCc.size(); ++i)
        props().setValue (knobCcKey (i), basssynth::clampCcNumber (map.knobCc[i]));
    props().saveIfNeeded();
}

exporter::Options AppSettings::getExportOptions() const
{
    exporter::Options o;
    o.format = props().getValue ("exportFormat") == "aiff" ? exporter::Format::aiff : exporter::Format::wav;

    const auto bits = props().getIntValue ("exportBitDepth", o.bitDepth);
    if (exporter::bitDepthsFor (o.format).contains (bits))
        o.bitDepth = bits;

    const auto rate = props().getDoubleValue ("exportSampleRate", o.sampleRate);
    if (rate >= 8000.0 && rate <= 192000.0)
        o.sampleRate = rate;

    const auto bars = props().getIntValue ("exportBars", 0);
    o.bars = bars <= 0 ? 0 : basssynth::clampExportBars (bars);
    o.ringOut = props().getBoolValue ("exportRingOut", false);
    return o;
}

void AppSettings::setExportOptions (const exporter::Options& o)
{
    props().setValue ("exportFormat", o.format == exporter::Format::aiff ? "aiff" : "wav");
    props().setValue ("exportBitDepth", o.bitDepth);
    props().setValue ("exportSampleRate", o.sampleRate);
    props().setValue ("exportBars", o.bars);
    props().setValue ("exportRingOut", o.ringOut);
    props().saveIfNeeded();
}

juce::File AppSettings::getExportFolder() const
{
    const auto path = props().getValue ("exportFolder");
    if (path.isNotEmpty() && juce::File::isAbsolutePath (path) && juce::File (path).isDirectory())
        return juce::File (path);

    return juce::File::getSpecialLocation (juce::File::userMusicDirectory).getChildFile ("BassSynth").getChildFile ("Exports");
}

void AppSettings::setExportFolder (const juce::File& folder)
{
    props().setValue ("exportFolder", folder.getFullPathName());
    props().saveIfNeeded();
}

std::unique_ptr<juce::XmlElement> AppSettings::getAudioDeviceState() const
{
    return props().getXmlValue (audioDeviceStateKey.toString());
}

void AppSettings::setAudioDeviceState (const juce::XmlElement* state)
{
    props().setValue (audioDeviceStateKey.toString(), state);
    props().saveIfNeeded();
}
