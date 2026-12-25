#pragma once

#include "BassVoice.h"
#include "Effects.h"
#include "MidiMap.h"
#include "Mixer.h"
#include "Sequencer.h"
#include "SpscQueue.h"

#include <array>
#include <atomic>

// The bass voice, its sound settings, and the notes that play it: steps from
// the sequencer, keys from MIDI input and the Preview button. The voice goes
// through the effects (delay, then reverb) and then the output volume.
//
// Threads: the message thread edits the sound and the volume, and the MIDI
// thread turns knobs with setParam (from MIDI CCs); both queue live notes;
// the audio thread renders.
// Steps also carry the cutoff lane: a cutoff event sets the filter cutoff at
// its frame, over the knob, until the lane empties or Stop releases it.
// Everything shared is atomic or a lock-free queue, so nothing blocks and
// nothing is allocated on the audio thread.
class SynthEngine
{
public:
    SynthEngine();

    // --- Message thread -----------------------------------------------------

    // The waveform and knob values. Changes are heard at once: the voice reads
    // them every block, and cutoff and resonance glide so moves do not click.
    basssynth::SynthSound getSound() const;
    void setSound (const basssynth::SynthSound& sound);

    float getParam (int index) const { return params[(size_t) index].load(); }
    // Also called on the MIDI thread, when a controller turns a knob.
    void setParam (int index, float value);

    basssynth::Waveform getWaveform() const { return basssynth::toWaveform (waveform.load()); }
    void setWaveform (basssynth::Waveform w) { waveform.store ((int) w); }

    // Output volume in dB (basssynth::kMinVolumeDb = silent). Changes glide
    // over ~20 ms on the audio thread.
    float getVolumeDb() const { return volumeDb.load(); }
    void setVolumeDb (float db) { volumeDb.store (basssynth::clampVolumeDb (db)); }

    // Delay and reverb. Changes are heard at once; the mixes glide.
    basssynth::EffectsSettings getEffects() const;
    void setEffects (const basssynth::EffectsSettings& effects);

    // Stores only the settings that differ between from and to, so an edit of
    // one control never undoes a change made to another on a different thread
    // (a host's automation). Real-time safe.
    void changeEffects (const basssynth::EffectsSettings& from, const basssynth::EffectsSettings& to);

    // The tempo the delay time follows.
    void setBpm (double bpm) { tempo.store (basssynth::clampBpm (bpm)); }
    double getBpm() const { return tempo.load(); }

    // Preview: plays a note while the button (or a pattern cell) is held.
    void previewNoteOn (int note, bool accent);
    void previewNoteOff (int note);

    // --- MIDI thread --------------------------------------------------------

    // Keys play the voice directly: the newest held key sounds, and pressing
    // a key while another is held slides to it.
    void liveNoteOn (int note, bool accent);
    void liveNoteOff (int note);

    // --- Any thread ---------------------------------------------------------

    // On: while a key is held, it has the voice to itself, and the pattern's
    // notes come back once every key is up. Off (the default): keys and the
    // pattern share the voice, and whichever note comes last sounds.
    void setKeysTakeOver (bool shouldTakeOver) { keysTakeOver.store (shouldTakeOver); }

    // Ends any note at once (on Stop, or when a project opens).
    void allNotesOff();

    // True while the voice makes sound, and the MIDI note it plays (-1 when silent).
    bool isSounding() const { return sounding.load(); }
    int getSoundingNote() const { return soundingNote.load(); }

    // The cutoff the pattern's cutoff lane is playing, in Hz, or a negative
    // number while the Cutoff knob is in charge.
    float getLaneCutoff() const { return laneCutoff.load(); }
    // Hands the cutoff back to the knob (on Stop). Export leaves the lane's
    // last value in place so the tail rings out the way it was playing.
    void releaseLaneCutoff()
    {
        pendingLaneRelease.store (true);
        laneCutoff.store (-1.0f);
    }

    // True while the voice or the effects (echoes, reverb tail) make sound.
    bool isRinging() const { return sounding.load() || effectsRinging.load(); }

    // --- Audio thread -------------------------------------------------------

    void prepare (double outputSampleRate);
    // Renders the voice into every output channel. events (in time order)
    // start and end notes at exact frames inside the block, for the sequencer
    // and for the keys a plugin's host plays.
    void render (float* const* outputs, int numOutputs, int numFrames,
                 const basssynth::NoteEvent* events = nullptr, int numEvents = 0);

private:
    struct LiveNote
    {
        bool on = false;
        int note = 0;
        bool accent = false;
    };

    void applyLive (const LiveNote& n) noexcept;
    void applyEvent (const basssynth::NoteEvent& e) noexcept;
    basssynth::SynthSound readSound() const noexcept;
    basssynth::EffectsSettings readEffects() const noexcept;

    std::array<std::atomic<float>, basssynth::kNumParams> params;
    std::atomic<int> waveform { 0 };
    std::atomic<float> volumeDb { basssynth::kDefaultVolumeDb };
    std::atomic<double> tempo { (double) basssynth::kDefaultBpm };

    // Effect settings, one atomic each.
    std::atomic<int> delayTime { 0 }, reverbType { 0 };
    std::atomic<float> delayFeedback { 0 }, delayTone { 0 }, delayMix { 0 };
    std::atomic<float> reverbSize { 0 }, reverbTone { 0 }, reverbMix { 0 };
    std::atomic<bool> delayPingPong { false };

    basssynth::SpscQueue<LiveNote, 256> midiQueue, previewQueue;
    std::atomic<bool> pendingAllOff { false };
    std::atomic<bool> keysTakeOver { false };
    std::atomic<bool> sounding { false };
    std::atomic<int> soundingNote { -1 };
    std::atomic<bool> effectsRinging { false };
    std::atomic<float> laneCutoff { -1.0f };
    std::atomic<bool> pendingLaneRelease { false };

    // Audio thread only.
    basssynth::BassVoice voice;
    basssynth::GainRamp volume;
    basssynth::EffectsChain effects;
    std::array<float, basssynth::EffectsChain::kMaxBlock> blockL {}, blockR {};
    std::array<int, 16> held {}; // live keys held down, oldest first
    int numHeld = 0;
    int lastNote = -1;
};
