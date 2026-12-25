#include "session/SynthSession.h"

SynthSession::SynthSession (Options o) : options (o)
{
    engine.setKeysTakeOver (options.keysTakeOver);
    setMidiMap ({});
    apply (freshState());
}

ProjectState SynthSession::freshState() const
{
    ProjectState state;
    if (! options.starterLine)
        state.patterns[0] = {};
    return state;
}

void SynthSession::setBpm (double newBpm)
{
    newBpm = basssynth::clampBpm (newBpm);
    bpm = newBpm;
    sequencer.setBpm (newBpm);
    engine.setBpm (newBpm); // the delay follows the tempo
}

void SynthSession::setPlaying (bool shouldPlay)
{
    sequencer.setPlaying (shouldPlay);
    if (! shouldPlay)
    {
        engine.allNotesOff();
        engine.releaseLaneCutoff(); // the Cutoff knob is in charge again
    }
}

SynthSession::Patterns SynthSession::getPatterns() const
{
    const juce::ScopedLock sl (lock);
    return patterns;
}

basssynth::Pattern SynthSession::getPattern (int index) const
{
    const juce::ScopedLock sl (lock);
    return patterns[(size_t) basssynth::clampPatternIndex (index)];
}

void SynthSession::setPattern (int index, const basssynth::Pattern& pattern)
{
    const juce::ScopedLock sl (lock);
    index = basssynth::clampPatternIndex (index);
    patterns[(size_t) index] = basssynth::clampPattern (pattern);
    sequencer.setPattern (index, patterns[(size_t) index]);
}

// ---------------------------------------------------------------------------
// Projects

bool SynthSession::hasContent() const
{
    const auto current = capture();
    const auto fresh = freshState();
    return ! (current.patterns == fresh.patterns) || ! (current.sound == fresh.sound)
        || ! (current.effects == fresh.effects)
        || ! juce::approximatelyEqual (current.volumeDb, fresh.volumeDb)
        || ! juce::approximatelyEqual (current.swing, fresh.swing);
}

void SynthSession::reset()
{
    const juce::ScopedLock sl (lock);
    apply (freshState());
    projectFile = juce::File();
}

ProjectState SynthSession::capture() const
{
    const juce::ScopedLock sl (lock);
    ProjectState state;
    state.bpm = bpm;
    state.swing = sequencer.getSwing();
    state.sound = engine.getSound();
    state.volumeDb = engine.getVolumeDb();
    state.effects = engine.getEffects();
    state.patterns = patterns;
    state.currentPattern = sequencer.getCurrentPattern();
    return state;
}

void SynthSession::apply (const ProjectState& state)
{
    const juce::ScopedLock sl (lock);
    setPlaying (false);

    engine.setSound (state.sound);
    engine.setVolumeDb (state.volumeDb);
    engine.setEffects (state.effects);
    for (int i = 0; i < basssynth::kNumPatterns; ++i)
        setPattern (i, state.patterns[(size_t) i]);
    sequencer.setCurrentPattern (state.currentPattern);
    sequencer.setSwing (state.swing);
    setBpm (state.bpm);
    ++generation;
}

exporter::Pattern SynthSession::capturePattern() const
{
    const auto state = capture();
    exporter::Pattern p;
    p.bpm = state.bpm;
    p.swing = state.swing;
    p.sound = state.sound;
    p.volumeDb = state.volumeDb;
    p.effects = state.effects;
    p.pattern = state.patterns[(size_t) state.currentPattern];
    return p;
}

juce::File SynthSession::getProjectFile() const
{
    const juce::ScopedLock sl (lock);
    return projectFile;
}

void SynthSession::setProjectFile (const juce::File& file)
{
    const juce::ScopedLock sl (lock);
    projectFile = file;
}

// ---------------------------------------------------------------------------
// MIDI

basssynth::MidiMap SynthSession::getMidiMap() const
{
    basssynth::MidiMap map;
    map.channel = midiChannel.load();
    map.accentVelocity = accentVelocity.load();
    for (size_t i = 0; i < knobCc.size(); ++i)
        map.knobCc[i] = knobCc[i].load();
    return map;
}

void SynthSession::setMidiMap (const basssynth::MidiMap& map)
{
    midiChannel = basssynth::clampMidiChannel (map.channel);
    accentVelocity = basssynth::clampAccentVelocity (map.accentVelocity);
    for (size_t i = 0; i < knobCc.size(); ++i)
        knobCc[i] = basssynth::clampCcNumber (map.knobCc[i]);
}

uint32_t SynthSession::handleController (int cc, int value)
{
    if (cc > basssynth::MidiMap::kMaxKnobCc)
        return 0; // a channel mode message

    // MIDI learn: the first control moved goes to the knob waiting for one.
    int slot = learnSlot.load();
    if (slot >= 0 && learnSlot.compare_exchange_strong (slot, -1))
    {
        knobCc[(size_t) slot].store (cc);
        learnedSlot.store (slot);
    }

    uint32_t moved = 0;
    for (size_t i = 0; i < knobCc.size(); ++i)
    {
        if (knobCc[i].load() != cc)
            continue;
        const int param = basssynth::MidiMap::kKnobCcParams[i];
        engine.setParam (param, basssynth::ccToParamValue (param, value));
        moved |= 1u << (unsigned) param;
    }
    return moved;
}

void SynthSession::startMidiLearn (int slot)
{
    learnSlot.store (slot >= 0 && slot < basssynth::MidiMap::kNumKnobCcs ? slot : -1);
}
