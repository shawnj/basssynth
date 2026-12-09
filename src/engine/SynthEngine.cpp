#include "SynthEngine.h"

#include <algorithm>

SynthEngine::SynthEngine()
{
    setSound ({});
    setEffects ({});
}

basssynth::SynthSound SynthEngine::getSound() const
{
    return readSound();
}

basssynth::SynthSound SynthEngine::readSound() const noexcept
{
    basssynth::SynthSound s;
    s.waveform = basssynth::toWaveform (waveform.load());
    for (size_t i = 0; i < params.size(); ++i)
        s.params[i] = params[i].load();
    return s;
}

void SynthEngine::setSound (const basssynth::SynthSound& sound)
{
    const auto s = basssynth::clampSound (sound);
    waveform.store ((int) s.waveform);
    for (size_t i = 0; i < params.size(); ++i)
        params[i].store (s.params[i]);
}

basssynth::EffectsSettings SynthEngine::getEffects() const
{
    return readEffects();
}

basssynth::EffectsSettings SynthEngine::readEffects() const noexcept
{
    basssynth::EffectsSettings s;
    s.delayTime = basssynth::toDelaySync (delayTime.load());
    s.delayFeedback = delayFeedback.load();
    s.delayTone = delayTone.load();
    s.delayMix = delayMix.load();
    s.delayPingPong = delayPingPong.load();
    s.reverbType = basssynth::toReverbType (reverbType.load());
    s.reverbSize = reverbSize.load();
    s.reverbTone = reverbTone.load();
    s.reverbMix = reverbMix.load();
    return s;
}

void SynthEngine::setEffects (const basssynth::EffectsSettings& settings)
{
    const auto s = basssynth::clampEffects (settings);
    delayTime.store ((int) s.delayTime);
    delayFeedback.store (s.delayFeedback);
    delayTone.store (s.delayTone);
    delayMix.store (s.delayMix);
    delayPingPong.store (s.delayPingPong);
    reverbType.store ((int) s.reverbType);
    reverbSize.store (s.reverbSize);
    reverbTone.store (s.reverbTone);
    reverbMix.store (s.reverbMix);
}

void SynthEngine::setParam (int index, float value)
{
    if (index >= 0 && index < basssynth::kNumParams)
        params[(size_t) index].store (basssynth::clampParam (index, value));
}

void SynthEngine::previewNoteOn (int note, bool accent)
{
    previewQueue.push ({ true, std::clamp (note, 0, 127), accent });
}

void SynthEngine::previewNoteOff (int note)
{
    previewQueue.push ({ false, std::clamp (note, 0, 127), false });
}

void SynthEngine::liveNoteOn (int note, bool accent)
{
    midiQueue.push ({ true, std::clamp (note, 0, 127), accent });
}

void SynthEngine::liveNoteOff (int note)
{
    midiQueue.push ({ false, std::clamp (note, 0, 127), false });
}

void SynthEngine::allNotesOff()
{
    pendingAllOff.store (true);
}

void SynthEngine::prepare (double outputSampleRate)
{
    voice.setSound (readSound());
    voice.prepare (outputSampleRate);
    volume.prepare (outputSampleRate);
    volume.setTarget (basssynth::dbToGain (volumeDb.load()));
    volume.snap();
    // Allocates the delay lines: safe here, before the audio callback starts.
    effects.setSettings (readEffects(), tempo.load());
    effects.prepare (outputSampleRate);
    effects.clear();
    numHeld = 0;
    voice.setCutoffOverride (0.0);
    voice.snapParameters();
    laneCutoff.store (-1.0f);
}

void SynthEngine::applyLive (const LiveNote& n) noexcept
{
    // Take the key out of the held list if it is there.
    int index = -1;
    for (int i = 0; i < numHeld; ++i)
        if (held[(size_t) i] == n.note)
            index = i;

    const bool wasTop = index >= 0 && index == numHeld - 1;
    if (index >= 0)
    {
        std::copy (held.begin() + index + 1, held.begin() + numHeld, held.begin() + index);
        --numHeld;
    }

    if (n.on)
    {
        const bool legato = numHeld > 0;
        if (numHeld == (int) held.size())
        {
            std::copy (held.begin() + 1, held.end(), held.begin());
            --numHeld;
        }
        held[(size_t) numHeld++] = n.note;
        voice.noteOn (n.note, n.accent, legato);
        lastNote = n.note;
        return;
    }

    if (! wasTop)
        return;

    if (numHeld > 0)
    {
        // Back to the key still held, gliding like a slide.
        lastNote = held[(size_t) numHeld - 1];
        voice.noteOn (lastNote, false, true);
    }
    else
    {
        voice.noteOff();
    }
}

void SynthEngine::applyEvent (const basssynth::NoteEvent& e) noexcept
{
    if (e.type == basssynth::NoteEvent::Type::cutoff)
    {
        const double hz = e.value == basssynth::kNoLaneValue
                              ? 0.0
                              : (double) basssynth::ccToParamValue (basssynth::cutoff, e.value);
        voice.setCutoffOverride (hz, e.rampFrames);
        laneCutoff.store (hz > 0.0 ? (float) hz : -1.0f);
    }
    else if (e.type == basssynth::NoteEvent::Type::noteOn)
    {
        voice.noteOn (e.note, e.accent, e.legato);
        lastNote = e.note;
    }
    else
    {
        voice.noteOff();
    }
}

void SynthEngine::render (float* const* outputs, int numOutputs, int numFrames,
                          const basssynth::NoteEvent* events, int numEvents)
{
    voice.setSound (readSound());
    volume.setTarget (basssynth::dbToGain (volumeDb.load()));

    if (pendingLaneRelease.exchange (false))
    {
        voice.setCutoffOverride (0.0);
        laneCutoff.store (-1.0f);
    }

    if (pendingAllOff.exchange (false))
    {
        numHeld = 0;
        voice.noteOff();
    }

    // Live notes start at the top of the block.
    LiveNote live;
    while (previewQueue.pop (live))
        applyLive (live);
    while (midiQueue.pop (live))
        applyLive (live);

    effects.setSettings (readEffects(), tempo.load());

    // In pieces the effects can take at once: the voice into a stereo pair,
    // through the effects, then the volume.
    int next = 0;
    for (int start = 0; start < numFrames; start += basssynth::EffectsChain::kMaxBlock)
    {
        const int n = std::min (basssynth::EffectsChain::kMaxBlock, numFrames - start);
        for (int i = 0; i < n; ++i)
        {
            while (next < numEvents && events[next].offset <= start + i)
                applyEvent (events[next++]);

            const float sample = voice.process();
            blockL[(size_t) i] = sample;
            blockR[(size_t) i] = sample;
        }

        effects.process (blockL.data(), blockR.data(), n);

        for (int i = 0; i < n; ++i)
        {
            const float gain = volume.next();
            for (int ch = 0; ch < numOutputs; ++ch)
                if (outputs[ch] != nullptr)
                    outputs[ch][start + i] += (ch % 2 == 0 ? blockL : blockR)[(size_t) i] * gain;
        }
    }

    // Any events past the end of the block (should not happen) still apply.
    while (next < numEvents)
        applyEvent (events[next++]);

    const bool on = voice.isSounding();
    sounding.store (on);
    soundingNote.store (on ? lastNote : -1);
    effectsRinging.store (effects.isActive());
}
