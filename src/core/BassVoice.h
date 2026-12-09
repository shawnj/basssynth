#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>

namespace basssynth
{

// The bass voice: one oscillator (saw or square) through a resonant four-pole
// low-pass filter swept by a decaying envelope, with accent, slide and an
// overdrive at the end. Monophonic, like the classic bass-line machines this
// is modelled on. Plain C++ so it can be unit tested; nothing here allocates
// or locks, so the audio thread can own it.

// Values are stored in projects by id ("saw", "square").
enum class Waveform : int
{
    saw = 0,
    square = 1
};

inline Waveform toWaveform (int value) noexcept
{
    return value == 1 ? Waveform::square : Waveform::saw;
}

// How a parameter's value reads in the UI.
enum class ParamUnit
{
    hz,
    seconds,
    milliseconds,
    semitones,
    percent // 0..1 shown as 0..100%
};

struct ParamSpec
{
    const char* id = "";     // stored in projects; never rename
    const char* name = "";   // knob caption
    float min = 0.0f, max = 1.0f, def = 0.0f;
    ParamUnit unit = ParamUnit::percent;
    bool logScale = false;   // knob travel is even per octave (or per doubling of time)
    const char* tooltip = "";
};

// Knob order in the synth panel. Do not renumber: the engine indexes by these.
enum Param : int
{
    tune = 0,
    cutoff,
    resonance,
    envMod,
    decay,
    accent,
    slideTime,
    drive,
    kNumParams
};

using ParamValues = std::array<float, kNumParams>;

inline const std::array<ParamSpec, kNumParams>& paramSpecs() noexcept
{
    using U = ParamUnit;
    static const std::array<ParamSpec, kNumParams> specs {{
        { "tune", "Tune", -12.0f, 12.0f, 0.0f, U::semitones, false, "Pitch of the whole synth, in semitones" },
        { "cutoff", "Cutoff", 40.0f, 8000.0f, 420.0f, U::hz, true, "Where the filter sits before the envelope opens it" },
        { "resonance", "Res", 0.0f, 1.0f, 0.7f, U::percent, false, "Filter resonance: the squelch. Near the top it almost sings on its own." },
        { "envMod", "Env Mod", 0.0f, 1.0f, 0.55f, U::percent, false, "How far each note's envelope sweeps the filter open" },
        { "decay", "Decay", 0.1f, 2.5f, 0.45f, U::seconds, true, "How long the filter sweep takes to close again (accented notes always close fast)" },
        { "accent", "Accent", 0.0f, 1.0f, 0.6f, U::percent, false, "How much louder and brighter accented steps are" },
        { "slideTime", "Slide", 10.0f, 300.0f, 60.0f, U::milliseconds, true, "How long a slide takes to glide to the next note" },
        { "drive", "Drive", 0.0f, 1.0f, 0.0f, U::percent, false, "Overdrive after the filter" } }};
    return specs;
}

// Index of a parameter by its id, or -1.
inline int paramIndex (const char* id) noexcept
{
    for (int i = 0; i < kNumParams; ++i)
        if (std::strcmp (paramSpecs()[static_cast<std::size_t> (i)].id, id) == 0)
            return i;
    return -1;
}

inline float clampParam (int index, float value) noexcept
{
    const auto& p = paramSpecs()[static_cast<std::size_t> (index)];
    return std::isfinite (value) ? std::clamp (value, p.min, p.max) : p.def;
}

inline ParamValues defaultParams() noexcept
{
    ParamValues v {};
    for (int i = 0; i < kNumParams; ++i)
        v[static_cast<std::size_t> (i)] = paramSpecs()[static_cast<std::size_t> (i)].def;
    return v;
}

struct SynthSound
{
    Waveform waveform = Waveform::saw;
    ParamValues params = defaultParams();

    bool operator== (const SynthSound&) const = default;
};

inline SynthSound clampSound (SynthSound s) noexcept
{
    s.waveform = toWaveform (static_cast<int> (s.waveform));
    for (int i = 0; i < kNumParams; ++i)
        s.params[static_cast<std::size_t> (i)] = clampParam (i, s.params[static_cast<std::size_t> (i)]);
    return s;
}

inline double midiNoteToHz (double note) noexcept
{
    return 440.0 * std::exp2 ((note - 69.0) / 12.0);
}

class BassVoice
{
public:
    // How far the envelope can open the filter at full Env Mod, in octaves.
    static constexpr double kEnvOctaves = 4.5;
    // How far a full accent sweep opens it at full Accent, before resonance adds more.
    static constexpr double kAccentOctaves = 1.5;
    // Accented notes ignore Decay and close the filter this fast.
    static constexpr double kAccentDecaySeconds = 0.2;
    // Accented notes are up to this much louder (linear gain) at full Accent.
    static constexpr double kAccentGain = 1.0;
    static constexpr double kAttackSeconds = 0.003;
    static constexpr double kReleaseSeconds = 0.004;     // time constant after the gate closes
    static constexpr double kHoldDecaySeconds = 3.0;     // time constant of the level while the gate is open
    static constexpr double kOutputGain = 0.35;

    void prepare (double newSampleRate) noexcept
    {
        sampleRate = newSampleRate > 0.0 ? newSampleRate : 44100.0;
        smoothCoeff = onePole (0.01);
        attackStep = 1.0 / std::max (1.0, kAttackSeconds * sampleRate);
        releaseCoeff = onePole (kReleaseSeconds);
        holdCoeff = onePole (kHoldDecaySeconds);
        accentChargeCoeff = onePole (0.02);
        accentDrainCoeff = onePole (0.25);
        dcCoeff = std::exp (-2.0 * 3.14159265358979323846 * 15.0 / sampleRate);
        setSound (sound);
        snapParameters();
        reset();
    }

    // Parameters are read every block; cutoff and resonance glide over ~10 ms.
    void setSound (const SynthSound& newSound) noexcept
    {
        sound = clampSound (newSound);
        updateCutoffTarget();
        targetRes = static_cast<double> (sound.params[resonance]);
        slideCoeff = onePole (static_cast<double> (sound.params[slideTime]) / 1000.0 / 3.0);
        decayCoeff = onePole (static_cast<double> (sound.params[decay]) / 4.6); // ~1% after Decay
        accentDecayCoeff = onePole (kAccentDecaySeconds / 4.6);
    }

    const SynthSound& getSound() const noexcept { return sound; }

    // The cutoff lane: while hz > 0 it replaces the Cutoff knob, gliding
    // there like a knob move, or in a straight line (in octaves) over
    // rampSamples if that is longer. 0 (or less) hands the cutoff back to the knob.
    void setCutoffOverride (double hz, int rampSamples = 0) noexcept
    {
        cutoffOverrideHz = hz > 0.0 ? hz : 0.0;
        updateCutoffTarget();
        const int minRamp = static_cast<int> (0.01 * sampleRate);
        if (cutoffOverrideHz > 0.0 && rampSamples > minRamp)
        {
            cutoffRampLeft = rampSamples;
            cutoffRampStep = (targetLogCutoff - logCutoff) / rampSamples;
        }
        else
        {
            cutoffRampLeft = 0;
        }
    }

    double getCutoffOverride() const noexcept { return cutoffOverrideHz; }

    void snapParameters() noexcept
    {
        cutoffRampLeft = 0;
        logCutoff = targetLogCutoff;
        res = targetRes;
    }

    // Silence and clear all state.
    void reset() noexcept
    {
        for (auto& s : stage)
            s = 0.0;
        phase = 0.0;
        amp = 0.0;
        meg = 0.0;
        accentSweep = 0.0;
        gate = false;
        attacking = false;
        dcIn = dcOut = 0.0;
    }

    // Starts a note. legato: if a note is still held, glide to the new pitch
    // without restarting the envelopes (a slide). Otherwise the pitch jumps
    // and the envelopes start again.
    void noteOn (int midiNote, bool accented, bool legato) noexcept
    {
        targetLogHz = std::log2 (midiNoteToHz (static_cast<double> (midiNote)));

        if (legato && gate)
            return;

        logHz = targetLogHz;
        gate = true;
        attacking = true;
        accentedNote = accented;
        peak = 1.0 + (accented ? kAccentGain * static_cast<double> (sound.params[accent]) : 0.0);
        meg = 1.0;
    }

    // Closes the gate: the note fades out over a few milliseconds.
    void noteOff() noexcept
    {
        gate = false;
        attacking = false;
    }

    bool isGateOpen() const noexcept { return gate; }
    bool isSounding() const noexcept { return gate || amp > 1.0e-5; }
    double getFrequency() const noexcept { return std::exp2 (logHz); }
    double getCutoffHz() const noexcept { return lastCutoffHz; }

    // The next sample.
    float process() noexcept
    {
        if (! isSounding())
        {
            amp = 0.0;
            glide();
            return 0.0f;
        }

        glide();

        // Envelopes.
        if (gate)
        {
            if (attacking)
            {
                amp += attackStep * peak;
                if (amp >= peak)
                {
                    amp = peak;
                    attacking = false;
                }
            }
            else
            {
                amp -= amp * holdCoeff;
            }
        }
        else
        {
            amp -= amp * releaseCoeff;
        }

        meg -= meg * (accentedNote ? accentDecayCoeff : decayCoeff);

        // The accent sweep charges from the envelope on accented notes and
        // drains slowly, so accents close together build on each other.
        const double accentIn = accentedNote ? meg : 0.0;
        accentSweep += (accentIn - accentSweep) * (accentIn > accentSweep ? accentChargeCoeff : accentDrainCoeff);

        // Oscillator.
        const double hz = std::exp2 (logHz) * std::exp2 (static_cast<double> (sound.params[tune]) / 12.0);
        const double dt = std::min (0.5, hz / sampleRate);
        double osc;
        if (sound.waveform == Waveform::saw)
        {
            osc = 2.0 * phase - 1.0 - polyBlep (phase, dt);
        }
        else
        {
            const double p2 = phase + 0.5 >= 1.0 ? phase - 0.5 : phase + 0.5;
            osc = (phase < 0.5 ? 1.0 : -1.0) + polyBlep (phase, dt) - polyBlep (p2, dt);
            osc *= 0.8; // a square sounds louder than a saw at the same peak
        }
        phase += dt;
        if (phase >= 1.0)
            phase -= 1.0;

        // Filter.
        const double accentAmount = static_cast<double> (sound.params[accent]);
        const double octaves = static_cast<double> (sound.params[envMod]) * kEnvOctaves * meg
                             + accentAmount * accentSweep * kAccentOctaves * (1.0 + res);
        const double fc = std::clamp (std::exp2 (logCutoff + octaves), 20.0, sampleRate * 0.45);
        lastCutoffHz = fc;
        double y = ladder (osc, fc);

        // Amplifier, DC blocker, then overdrive (so the drive's output stays bounded).
        y *= amp;
        const double blocked = y - dcIn + dcCoeff * dcOut;
        dcIn = y;
        dcOut = blocked;
        y = blocked;

        const double d = static_cast<double> (sound.params[drive]);
        if (d > 0.0)
        {
            const double pre = 1.0 + 15.0 * d * d;
            // Normalised so full drive peaks at 1, a little under a loud undriven note.
            const double driven = std::tanh (pre * y) / std::tanh (pre);
            y += (driven - y) * std::min (1.0, d * 4.0);
        }

        return static_cast<float> (y * kOutputGain);
    }

private:
    void updateCutoffTarget() noexcept
    {
        const double hz = cutoffOverrideHz > 0.0 ? cutoffOverrideHz : static_cast<double> (sound.params[cutoff]);
        targetLogCutoff = std::log2 (hz);
    }

    double cutoffOverrideHz = 0.0;
    double cutoffRampStep = 0.0;
    int cutoffRampLeft = 0;

    double onePole (double seconds) const noexcept
    {
        return 1.0 - std::exp (-1.0 / std::max (1.0, seconds * sampleRate));
    }

    void glide() noexcept
    {
        logHz += (targetLogHz - logHz) * slideCoeff;
        if (cutoffRampLeft > 0)
        {
            logCutoff = --cutoffRampLeft == 0 ? targetLogCutoff : logCutoff + cutoffRampStep;
        }
        else
        {
            logCutoff += (targetLogCutoff - logCutoff) * smoothCoeff;
        }
        res += (targetRes - res) * smoothCoeff;
    }

    // Removes the step at a waveform jump (polynomial band-limited step), so
    // high notes do not alias.
    static double polyBlep (double t, double dt) noexcept
    {
        if (t < dt)
        {
            t /= dt;
            return t + t - t * t - 1.0;
        }
        if (t > 1.0 - dt)
        {
            t = (t - 1.0) / dt;
            return t * t + t + t + 1.0;
        }
        return 0.0;
    }

    // Four one-pole low-pass stages with feedback from the last stage
    // (zero-delay feedback, after Vadim Zavalishin's "The Art of VA Filter
    // Design"). The feedback is solved for the linear filter, then the input
    // is softly saturated, which keeps high resonance from blowing up and
    // gives the squelch some grit.
    double ladder (double in, double fc) noexcept
    {
        constexpr double pi = 3.14159265358979323846;
        const double g = std::tan (pi * fc / sampleRate);
        const double G = g / (1.0 + g);
        const double beta = 1.0 / (1.0 + g);
        const double k = 3.9 * res; // 4 would ring on its own

        const double G2 = G * G, G3 = G2 * G, G4 = G3 * G;
        const double S = beta * (G3 * stage[0] + G2 * stage[1] + G * stage[2] + stage[3]);
        const double y4 = (G4 * in + S) / (1.0 + k * G4);
        double x = std::tanh (in - k * y4);

        for (auto& s : stage)
        {
            const double v = (x - s) * G;
            const double y = v + s;
            s = y + v;
            x = y;
        }

        // Resonance thins the low end, as on the original; give some of it back.
        return x * (1.0 + 0.5 * k);
    }

    SynthSound sound;
    double sampleRate = 44100.0;

    // Smoothing and envelope coefficients.
    double smoothCoeff = 0.002, slideCoeff = 0.01, decayCoeff = 0.0001, accentDecayCoeff = 0.001;
    double attackStep = 0.01, releaseCoeff = 0.005, holdCoeff = 0.00001;
    double accentChargeCoeff = 0.001, accentDrainCoeff = 0.0001, dcCoeff = 0.998;

    // State.
    double targetLogHz = std::log2 (65.40639), logHz = targetLogHz;
    double targetLogCutoff = std::log2 (420.0), logCutoff = targetLogCutoff;
    double targetRes = 0.7, res = 0.7;
    double phase = 0.0, amp = 0.0, peak = 1.0, meg = 0.0, accentSweep = 0.0;
    double lastCutoffHz = 420.0;
    double dcIn = 0.0, dcOut = 0.0;
    std::array<double, 4> stage {};
    bool gate = false, attacking = false, accentedNote = false;
};

} // namespace basssynth
