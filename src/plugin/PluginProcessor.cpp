#include "PluginProcessor.h"

#include "PluginEditor.h"
#include "ui/ParamFormat.h"

#include <algorithm>

namespace
{
constexpr int stateMagic = 0x42534e54; // "BSNT"
constexpr int stateVersion = 1;

using Range = juce::NormalisableRange<float>;
using Kind = SynthParameter::Kind;

float plainNumber (const juce::String& text) { return text.trim().getFloatValue(); }
juce::String percentText (float v) { return paramformat::formatPercent (v); }
float percentValue (const juce::String& text) { return plainNumber (text) / 100.0f; }
juce::String volumeText (float db) { return paramformat::formatVolume (db); }
float volumeValue (const juce::String& text)
{
    return text.containsIgnoreCase ("off") || text.containsIgnoreCase ("inf") ? basssynth::kMinVolumeDb : plainNumber (text);
}
juce::String switchText (float v) { return v >= 0.5f ? "On" : "Off"; }
float switchValue (const juce::String& text) { return text.trim().equalsIgnoreCase ("on") || plainNumber (text) >= 0.5f ? 1.0f : 0.0f; }

// Knob names have to fit under a knob; a host has room for the whole word.
const char* hostName (int param) { return param == basssynth::resonance ? "Resonance" : basssynth::paramSpecs()[(size_t) param].name; }
} // namespace

BassSynthProcessor::BassSynthProcessor()
    : AudioProcessor (BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo(), true))
{
    addParameters();
    knownState = describeUnautomatedState();
}

// The ranges and steps match the controls in the window. A parameter's id is
// stored in the host's projects, so ids must never change, and neither may the
// order of the choices. New parameters go at the end.
void BassSynthProcessor::addParameters()
{
    auto& engine = session.engine;
    auto& sequencer = session.sequencer;

    auto add = [this] (const char* id, const char* name, Range range, float initial, Kind kind, SynthParameter::Access access)
    {
        auto parameter = std::make_unique<SynthParameter> (juce::ParameterID { id, 1 }, name, std::move (range), initial,
                                                           kind, std::move (access));
        parameters.push_back (parameter.get());
        addParameter (parameter.release());
    };

    // One of names, by its place in the list.
    auto addChoice = [&add] (const char* id, const char* name, const juce::StringArray& names, int initial,
                             std::function<int()> get, std::function<void (int)> set)
    {
        add (id, name, Range (0.0f, (float) (names.size() - 1), 1.0f), (float) initial, Kind::choice,
             { [get] { return (float) get(); }, [set] (float v) { set (juce::roundToInt (v)); },
               [names] (float v) { return names[juce::roundToInt (v)]; },
               [names] (const juce::String& text) { return (float) juce::jmax (0, names.indexOf (text.trim(), true)); } });
    };

    // The knobs.
    for (int i = 0; i < basssynth::kNumParams; ++i)
    {
        const auto& spec = basssynth::paramSpecs()[(size_t) i];
        add (spec.id, hostName (i), paramformat::rangeFor<float> (spec), spec.def, Kind::continuous,
             { [&engine, i] { return engine.getParam (i); }, [&engine, i] (float v) { engine.setParam (i, v); },
               [&spec] (float v) { return paramformat::formatValue (spec, v); },
               [&spec] (const juce::String& text) { return paramformat::parseValue (spec, text); } });
    }

    addChoice ("waveform", "Waveform", { "Saw", "Square" }, 0,
               [&engine] { return (int) engine.getWaveform(); },
               [&engine] (int v) { engine.setWaveform (basssynth::toWaveform (v)); });
    add ("volume", "Volume", paramformat::volumeRange<float>(), basssynth::kDefaultVolumeDb, Kind::continuous,
         { [&engine] { return engine.getVolumeDb(); }, [&engine] (float v) { engine.setVolumeDb (v); }, volumeText, volumeValue });

    // The effects. Each one changes only its own setting.
    const basssynth::EffectsSettings defaults;
    auto edit = [&engine] (auto change)
    {
        const auto before = engine.getEffects();
        auto after = before;
        change (after);
        engine.changeEffects (before, after);
    };
    auto addAmount = [&] (const char* id, const char* name, float basssynth::EffectsSettings::* field, float most)
    {
        add (id, name, Range (0.0f, most, 0.01f), defaults.*field, Kind::continuous,
             { [&engine, field] { return engine.getEffects().*field; },
               [edit, field] (float v) { edit ([field, v] (auto& fx) { fx.*field = v; }); }, percentText, percentValue });
    };

    juce::StringArray delayTimes, reverbTypes;
    for (int i = 0; i < basssynth::kNumDelaySyncs; ++i)
        delayTimes.add (basssynth::delaySyncSpec ((basssynth::DelaySync) i).name);
    for (int i = 0; i < basssynth::kNumReverbTypes; ++i)
        reverbTypes.add (basssynth::reverbTypeSpec ((basssynth::ReverbType) i).name);

    addChoice ("delayTime", "Delay Time", delayTimes, (int) defaults.delayTime,
               [&engine] { return (int) engine.getEffects().delayTime; },
               [edit] (int v) { edit ([v] (auto& fx) { fx.delayTime = basssynth::toDelaySync (v); }); });
    addAmount ("delayFeedback", "Delay Feedback", &basssynth::EffectsSettings::delayFeedback, basssynth::kMaxDelayFeedback);
    addAmount ("delayTone", "Delay Tone", &basssynth::EffectsSettings::delayTone, 1.0f);
    addAmount ("delayMix", "Delay Mix", &basssynth::EffectsSettings::delayMix, 1.0f);
    add ("delayPingPong", "Delay Ping-pong", Range (0.0f, 1.0f, 1.0f), (float) defaults.delayPingPong, Kind::onOff,
         { [&engine] { return engine.getEffects().delayPingPong ? 1.0f : 0.0f; },
           [edit] (float v) { edit ([v] (auto& fx) { fx.delayPingPong = v >= 0.5f; }); }, switchText, switchValue });
    addChoice ("reverbType", "Reverb Type", reverbTypes, (int) defaults.reverbType,
               [&engine] { return (int) engine.getEffects().reverbType; },
               [edit] (int v) { edit ([v] (auto& fx) { fx.reverbType = basssynth::toReverbType (v); }); });
    addAmount ("reverbSize", "Reverb Size", &basssynth::EffectsSettings::reverbSize, 1.0f);
    addAmount ("reverbTone", "Reverb Tone", &basssynth::EffectsSettings::reverbTone, 1.0f);
    addAmount ("reverbMix", "Reverb Mix", &basssynth::EffectsSettings::reverbMix, 1.0f);

    // The pattern: which of the eight plays, so a song can switch between them.
    juce::StringArray numbers;
    for (int i = 0; i < basssynth::kNumPatterns; ++i)
        numbers.add (juce::String (i + 1));
    addChoice ("pattern", "Pattern", numbers, 0,
               [&sequencer] { return sequencer.getCurrentPattern(); }, [&sequencer] (int v) { sequencer.setCurrentPattern (v); });
    add ("patternOn", "Pattern On", Range (0.0f, 1.0f, 1.0f), 1.0f, Kind::onOff,
         { [&sequencer] { return sequencer.isPatternOn() ? 1.0f : 0.0f; },
           [&sequencer] (float v) { sequencer.setPatternOn (v >= 0.5f); }, switchText, switchValue });
    add ("swing", "Swing", Range ((float) basssynth::kStraightSwing, (float) basssynth::kMaxSwing, 0.5f),
         (float) basssynth::kStraightSwing, Kind::continuous,
         { [&sequencer] { return (float) sequencer.getSwing(); }, [&sequencer] (float v) { sequencer.setSwing (v); },
           [] (float v) { return juce::String (v, 1) + "%"; }, plainNumber });
}

// ---------------------------------------------------------------------------
// Audio thread

bool BassSynthProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    return layouts.inputBuses.isEmpty() && layouts.outputBuses.size() == 1
        && layouts.getMainOutputChannelSet() == juce::AudioChannelSet::stereo();
}

void BassSynthProcessor::prepareToPlay (double sampleRate, int)
{
    session.engine.prepare (sampleRate);
}

basssynth::HostPosition BassSynthProcessor::readHostPosition()
{
    basssynth::HostPosition host;
    host.bpm = session.getBpm();

    const auto* hostClock = getPlayHead();
    const auto position = hostClock != nullptr ? hostClock->getPosition() : juce::Optional<juce::AudioPlayHead::PositionInfo>();
    if (! position.hasValue())
        return host; // not playing

    host.playing = position->getIsPlaying();
    if (const auto bpm = position->getBpm(); bpm.hasValue() && *bpm > 0.0)
        host.bpm = *bpm;

    if (const auto beat = position->getPpqPosition(); beat.hasValue())
        host.beat = *beat;
    else if (const auto seconds = position->getTimeInSeconds(); seconds.hasValue())
        host.beat = *seconds * host.bpm / 60.0;
    else
        host.playing = false; // nowhere to play from

    if (const auto loop = position->getLoopPoints(); loop.hasValue() && position->getIsLooping())
    {
        host.looping = true;
        host.loopStart = loop->ppqStart;
        host.loopEnd = loop->ppqEnd;
    }
    return host;
}

// Turns the keys in midi into events, and its controllers into knob moves.
int BassSynthProcessor::readMidi (const juce::MidiBuffer& midi, KeyEvents& events, int numFrames)
{
    using Type = basssynth::NoteEvent::Type;
    const auto map = session.getMidiMap();
    int count = 0;

    for (const auto metadata : midi)
    {
        const auto message = metadata.getMessage();
        if (! map.accepts (message.getChannel()))
            continue;

        const int offset = juce::jlimit (0, numFrames - 1, metadata.samplePosition);
        // The second half of the list is kept for keys let go, so a flood of
        // notes never leaves one hanging.
        const bool room = count < maxKeyEvents, roomForKey = count < maxKeyEvents / 2;

        if (message.isNoteOn())
        {
            if (roomForKey)
                events[(size_t) count++] = { offset, Type::keyOn, message.getNoteNumber(), map.isAccent (message.getVelocity()) };
        }
        else if (message.isNoteOff())
        {
            if (room)
                events[(size_t) count++] = { offset, Type::keyOff, message.getNoteNumber() };
        }
        else if (message.isAllNotesOff() || message.isAllSoundOff())
        {
            if (room)
                events[(size_t) count++] = { offset, Type::allOff };
        }
        else if (message.isController())
        {
            // The host sent this itself, so there is no edit to tell it about.
            const auto moved = session.handleController (message.getControllerNumber(), message.getControllerValue());
            for (int i = 0; i < basssynth::kNumParams; ++i)
                if ((moved & (1u << (unsigned) i)) != 0)
                    parameters[(size_t) i]->markAsKnown();
        }
    }
    return count;
}

void BassSynthProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    const juce::ScopedNoDenormals noDenormals;
    const int numFrames = buffer.getNumSamples();
    buffer.clear();
    if (numFrames == 0)
        return;

    const auto host = readHostPosition();
    if (! juce::approximatelyEqual (host.bpm, session.getBpm()))
        session.setBpm (host.bpm);

    KeyEvents keys;
    const int numKeys = readMidi (midi, keys, numFrames);

    std::array<basssynth::NoteEvent, maxPatternEvents> steps;
    const int numSteps = session.sequencer.advanceWithHost (host, getSampleRate(), numFrames, steps.data(), (int) steps.size());

    // In time order, keys before steps at the same frame: a key let go just
    // where a step starts leaves the voice to that step.
    std::array<basssynth::NoteEvent, maxKeyEvents + maxPatternEvents> events;
    std::merge (keys.begin(), keys.begin() + numKeys, steps.begin(), steps.begin() + numSteps, events.begin(),
                [] (const auto& a, const auto& b) { return a.offset < b.offset; });

    session.engine.render (buffer.getArrayOfWritePointers(), buffer.getNumChannels(), numFrames, events.data(), numKeys + numSteps);
}

// ---------------------------------------------------------------------------
// Saving in the host's project
//
// Two ints (magic and version), then the settings as JSON.

juce::var BassSynthProcessor::stateToVar (const ProjectState& state) const
{
    const auto map = session.getMidiMap();
    auto* knobs = new juce::DynamicObject();
    for (size_t i = 0; i < map.knobCc.size(); ++i)
        knobs->setProperty (basssynth::paramSpecs()[(size_t) basssynth::MidiMap::kKnobCcParams[i]].id, map.knobCc[i]);

    auto* root = new juce::DynamicObject();
    root->setProperty ("project", project::toVar (state));
    root->setProperty ("midiChannel", map.channel);
    root->setProperty ("accentVelocity", map.accentVelocity);
    root->setProperty ("knobCc", juce::var (knobs));
    return juce::var (root);
}

void BassSynthProcessor::getStateInformation (juce::MemoryBlock& destination)
{
    const auto root = stateToVar (session.capture());
    root.getDynamicObject()->setProperty ("patternOn", session.sequencer.isPatternOn());
    root.getDynamicObject()->setProperty ("editorWidth", editorWidth.load());

    juce::MemoryOutputStream out (destination, false);
    out.writeInt (stateMagic);
    out.writeInt (stateVersion);
    out.writeString (juce::JSON::toString (root, true));
}

void BassSynthProcessor::setStateInformation (const void* data, int size)
{
    juce::MemoryInputStream in (data, (size_t) juce::jmax (0, size), false);
    if (in.readInt() != stateMagic || in.readInt() > stateVersion)
        return; // not ours, or from a newer version

    juce::var root;
    ProjectState state;
    if (juce::JSON::parse (in.readString(), root).failed() || project::fromVar (root["project"], state).isNotEmpty())
        return;

    restoring = true;
    state.bpm = session.getBpm(); // the host's
    session.apply (state);
    session.sequencer.setPatternOn (root.getProperty ("patternOn", true));

    basssynth::MidiMap map;
    map.channel = (int) root.getProperty ("midiChannel", map.channel);
    map.accentVelocity = (int) root.getProperty ("accentVelocity", map.accentVelocity);
    for (size_t i = 0; i < map.knobCc.size(); ++i)
        map.knobCc[i] = (int) root["knobCc"].getProperty (basssynth::paramSpecs()[(size_t) basssynth::MidiMap::kKnobCcParams[i]].id,
                                                          map.knobCc[i]);
    session.setMidiMap (map);
    editorWidth = (int) root.getProperty ("editorWidth", 0);

    // The host reads the restored values itself.
    for (auto* parameter : parameters)
        parameter->markAsKnown();
    restored = true;
    restoring = false;
}

// ---------------------------------------------------------------------------
// Message thread

// Everything the host cannot see as a parameter, to notice when it changes.
juce::String BassSynthProcessor::describeUnautomatedState() const
{
    ProjectState state;
    state.patterns = session.getPatterns();
    return juce::JSON::toString (stateToVar (state), true);
}

void BassSynthProcessor::tellHostAboutEdits (bool closing)
{
    if (restoring.load())
        return; // look again next time

    const bool mouseIsDown = ! closing && juce::ModifierKeys::getCurrentModifiers().isAnyMouseButtonDown();
    for (auto* parameter : parameters)
        parameter->tellHost (mouseIsDown);

    // Steps and MIDI settings: a few times a second is enough.
    if (mouseIsDown || (! closing && ++ticksSinceStateCheck < 10))
        return;
    ticksSinceStateCheck = 0;

    const bool wasRestored = restored.exchange (false); // the host knows about that
    if (auto now = describeUnautomatedState(); now != knownState)
    {
        knownState = std::move (now);
        if (wasRestored)
            return;
        updateHostDisplay (ChangeDetails().withNonParameterStateChanged (true));
    }
}

juce::AudioProcessorEditor* BassSynthProcessor::createEditor()
{
    return new BassSynthEditor (*this);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new BassSynthProcessor();
}
