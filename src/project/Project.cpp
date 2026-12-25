#include "Project.h"

namespace project
{
namespace
{
const char* const noteNames[] { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B", "C'" };

juce::var soundToVar (const basssynth::SynthSound& sound)
{
    auto* o = new juce::DynamicObject();
    o->setProperty ("waveform", sound.waveform == basssynth::Waveform::square ? "square" : "saw");
    for (int i = 0; i < basssynth::kNumParams; ++i)
        o->setProperty (basssynth::paramSpecs()[(size_t) i].id, sound.params[(size_t) i]);
    return juce::var (o);
}

basssynth::SynthSound varToSound (const juce::var& v)
{
    basssynth::SynthSound sound;
    sound.waveform = v.getProperty ("waveform", {}).toString() == "square" ? basssynth::Waveform::square
                                                                          : basssynth::Waveform::saw;
    for (int i = 0; i < basssynth::kNumParams; ++i)
    {
        const auto value = v.getProperty (basssynth::paramSpecs()[(size_t) i].id, {});
        if (value.isDouble() || value.isInt() || value.isInt64())
            sound.params[(size_t) i] = basssynth::clampParam (i, (float) value);
    }
    return sound;
}

juce::var effectsToVar (const basssynth::EffectsSettings& settings)
{
    const auto fx = basssynth::clampEffects (settings);
    auto* delay = new juce::DynamicObject();
    delay->setProperty ("time", basssynth::delaySyncSpec (fx.delayTime).id);
    delay->setProperty ("feedback", fx.delayFeedback);
    delay->setProperty ("tone", fx.delayTone);
    delay->setProperty ("mix", fx.delayMix);
    delay->setProperty ("pingPong", fx.delayPingPong);
    auto* reverb = new juce::DynamicObject();
    reverb->setProperty ("type", basssynth::reverbTypeSpec (fx.reverbType).id);
    reverb->setProperty ("size", fx.reverbSize);
    reverb->setProperty ("tone", fx.reverbTone);
    reverb->setProperty ("mix", fx.reverbMix);
    auto* o = new juce::DynamicObject();
    o->setProperty ("delay", juce::var (delay));
    o->setProperty ("reverb", juce::var (reverb));
    return juce::var (o);
}

// Projects saved before there were effects have none: both mixes stay at 0.
basssynth::EffectsSettings varToEffects (const juce::var& v)
{
    basssynth::EffectsSettings fx;
    const auto delay = v.getProperty ("delay", {});
    const auto reverb = v.getProperty ("reverb", {});
    auto number = [] (const juce::var& value, float fallback)
    {
        return value.isDouble() || value.isInt() || value.isInt64() ? (float) value : fallback;
    };

    fx.delayTime = basssynth::delaySyncFromId (delay.getProperty ("time", {}).toString().toRawUTF8(), fx.delayTime);
    fx.delayFeedback = number (delay.getProperty ("feedback", {}), fx.delayFeedback);
    fx.delayTone = number (delay.getProperty ("tone", {}), fx.delayTone);
    fx.delayMix = number (delay.getProperty ("mix", {}), fx.delayMix);
    fx.delayPingPong = (bool) delay.getProperty ("pingPong", fx.delayPingPong);
    fx.reverbType = basssynth::reverbTypeFromId (reverb.getProperty ("type", {}).toString().toRawUTF8(), fx.reverbType);
    fx.reverbSize = number (reverb.getProperty ("size", {}), fx.reverbSize);
    fx.reverbTone = number (reverb.getProperty ("tone", {}), fx.reverbTone);
    fx.reverbMix = number (reverb.getProperty ("mix", {}), fx.reverbMix);
    return basssynth::clampEffects (fx);
}

juce::var patternToVar (const basssynth::Pattern& pattern)
{
    const auto p = basssynth::clampPattern (pattern);
    auto* o = new juce::DynamicObject();
    o->setProperty ("length", p.length);
    o->setProperty ("transpose", p.transpose);

    // Steps past the length are saved too, so shortening a pattern and
    // lengthening it again keeps them.
    juce::Array<juce::var> steps;
    int last = basssynth::kMaxSteps - 1;
    while (last >= p.length && p.steps[(size_t) last] == basssynth::Step {})
        --last;
    for (int i = 0; i <= last; ++i)
        steps.add (stepToText (p.steps[(size_t) i]));
    o->setProperty ("steps", steps);

    // The cutoff lane, only if it has values: 0..127 per step, null for a
    // step that holds the value before it. Trailing empty steps are left off.
    int lastValue = basssynth::kMaxSteps - 1;
    while (lastValue >= 0 && p.cutoffLane[(size_t) lastValue] == basssynth::kNoLaneValue)
        --lastValue;
    if (lastValue >= 0)
    {
        juce::Array<juce::var> lane;
        for (int i = 0; i <= lastValue; ++i)
        {
            const int v = p.cutoffLane[(size_t) i];
            lane.add (v == basssynth::kNoLaneValue ? juce::var() : juce::var (v));
        }
        o->setProperty ("cutoffLane", lane);
    }
    if (p.cutoffSmooth > 0)
        o->setProperty ("cutoffSmooth", p.cutoffSmooth);
    return juce::var (o);
}

basssynth::Pattern varToPattern (const juce::var& v, const basssynth::Pattern& fallback)
{
    if (! v.isObject())
        return fallback;

    basssynth::Pattern p;
    p.length = basssynth::clampSteps ((int) v.getProperty ("length", basssynth::kDefaultSteps));
    p.transpose = basssynth::clampTranspose ((int) v.getProperty ("transpose", 0));
    if (const auto* steps = v.getProperty ("steps", {}).getArray())
        for (int i = 0; i < basssynth::kMaxSteps && i < steps->size(); ++i)
            p.steps[(size_t) i] = stepFromText (steps->getReference (i).toString());
    p.cutoffSmooth = basssynth::clampLaneSmooth ((int) v.getProperty ("cutoffSmooth", 0));
    if (const auto* lane = v.getProperty ("cutoffLane", {}).getArray())
        for (int i = 0; i < basssynth::kMaxSteps && i < lane->size(); ++i)
        {
            const auto& value = lane->getReference (i);
            if (value.isInt() || value.isInt64() || value.isDouble())
                p.cutoffLane[(size_t) i] = basssynth::clampLaneValue (juce::roundToInt ((double) value));
        }
    return p;
}
} // namespace

juce::String stepToText (const basssynth::Step& step)
{
    auto s = basssynth::clampStep (step);
    if (s.tie)
    {
        // A tie, then what the step holds underneath it: "~ -", "~ G AS".
        s.tie = false;
        return "~ " + stepToText (s);
    }

    juce::String text = noteNames[s.note];
    if (s.octave > 0) text << "+";
    if (s.octave < 0) text << "-";

    if (! s.gate)
        return s.note == 0 && s.octave == 0 ? juce::String ("-") : "- " + text;

    if (s.accent || s.slide)
        text << " " << (s.accent ? "A" : "") << (s.slide ? "S" : "");
    return text;
}

basssynth::Step stepFromText (const juce::String& raw)
{
    basssynth::Step s;
    auto text = raw.trim();
    if (text.startsWithChar ('~'))
    {
        auto tied = stepFromText (text.substring (1));
        tied.tie = true;
        return tied;
    }

    if (text.startsWithChar ('-'))
    {
        // A rest, which may remember the note it had: "- D#+".
        text = text.substring (1).trim();
        s.gate = false;
        if (text.isEmpty())
            return s;
    }
    else
    {
        s.gate = true;
    }

    auto word = text.upToFirstOccurrenceOf (" ", false, false);
    const auto flags = text.fromFirstOccurrenceOf (" ", false, false).toUpperCase();

    if (word.endsWithChar ('+')) { s.octave = 1; word = word.dropLastCharacters (1); }
    else if (word.endsWithChar ('-')) { s.octave = -1; word = word.dropLastCharacters (1); }

    s.note = 0;
    bool known = false;
    for (int n = 0; n <= basssynth::kMaxNote; ++n)
        if (word.equalsIgnoreCase (noteNames[n]))
        {
            s.note = n;
            known = true;
        }

    if (! known)
        return {};

    s.accent = s.gate && flags.containsChar ('A');
    s.slide = s.gate && flags.containsChar ('S');
    return s;
}

juce::File withExtension (const juce::File& chosen)
{
    return chosen.hasFileExtension (extension) ? chosen : chosen.withFileExtension (extension);
}

juce::var toVar (const ProjectState& state)
{
    auto* root = new juce::DynamicObject();
    root->setProperty ("app", "BassSynth");
    root->setProperty ("version", formatVersion);
    root->setProperty ("bpm", basssynth::clampBpm (state.bpm));
    root->setProperty ("swing", basssynth::clampSwing (state.swing));
    root->setProperty ("volumeDb", basssynth::clampVolumeDb (state.volumeDb));
    root->setProperty ("sound", soundToVar (basssynth::clampSound (state.sound)));
    root->setProperty ("effects", effectsToVar (state.effects));
    root->setProperty ("currentPattern", juce::jlimit (0, basssynth::kNumPatterns - 1, state.currentPattern));

    juce::Array<juce::var> patterns;
    for (const auto& p : state.patterns)
        patterns.add (patternToVar (p));
    root->setProperty ("patterns", patterns);
    return juce::var (root);
}

juce::String save (const ProjectState& state, const juce::File& file)
{
    if (file.isDirectory())
        return file.getFileName() + " is a folder, not a project file.";

    if (const auto result = file.getParentDirectory().createDirectory(); result.failed())
        return "Could not create " + file.getParentDirectory().getFullPathName() + ": " + result.getErrorMessage();

    // Write to a temp file first so a failed save never leaves a half-written project.
    juce::TemporaryFile temp (file);
    if (! temp.getFile().replaceWithText (juce::JSON::toString (toVar (state))) || ! temp.overwriteTargetFileWithTemporary())
        return "Could not write " + file.getFullPathName() + ".";

    return {};
}

juce::String fromVar (const juce::var& root, ProjectState& state)
{
    if (root.getProperty ("app", {}).toString() != "BassSynth")
        return "This is not a BassSynth project.";

    if ((int) root.getProperty ("version", 0) > formatVersion)
        return "This project was saved by a newer version of BassSynth.";

    ProjectState loaded;
    loaded.bpm = basssynth::clampBpm ((double) root.getProperty ("bpm", (double) basssynth::kDefaultBpm));
    loaded.swing = basssynth::clampSwing ((double) root.getProperty ("swing", basssynth::kStraightSwing));
    loaded.volumeDb = basssynth::clampVolumeDb ((float) root.getProperty ("volumeDb", basssynth::kDefaultVolumeDb));
    loaded.sound = varToSound (root.getProperty ("sound", {}));
    loaded.effects = varToEffects (root.getProperty ("effects", {}));
    loaded.currentPattern = juce::jlimit (0, basssynth::kNumPatterns - 1, (int) root.getProperty ("currentPattern", 0));

    if (const auto* patterns = root.getProperty ("patterns", {}).getArray())
        for (int i = 0; i < basssynth::kNumPatterns; ++i)
            loaded.patterns[(size_t) i] = i < patterns->size() ? varToPattern (patterns->getReference (i), {})
                                                                : basssynth::Pattern {};

    state = loaded;
    return {};
}

juce::String load (const juce::File& file, ProjectState& state)
{
    if (! file.existsAsFile())
        return file.getFileName() + " could not be found.";

    juce::var root;
    if (const auto result = juce::JSON::parse (file.loadFileAsString(), root); result.failed())
        return file.getFileName() + " could not be read: " + result.getErrorMessage();

    return fromVar (root, state);
}
} // namespace project
