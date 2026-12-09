#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <vector>

namespace basssynth
{

// The output effects: a tempo-synced delay, then a reverb, after the voice and
// before the volume. Ported from DrumSynth's send effects (src/core/SendFx.h
// there) so the two apps sound alike. Plain C++ so they can be unit tested.
//
// prepare() allocates, so call it before audio starts. Everything else is
// for the audio thread and never allocates or locks.

// --- Settings ----------------------------------------------------------------

// Delay time as a note length, so it follows the tempo, shortest first. Stored in projects
// by id (see delaySyncId), not by number, but keep the numbers stable anyway.
enum class DelaySync : int
{
    d32 = 0,
    d16t,
    d16,
    d8t,
    d16d,
    d8,
    d4t,
    d8d,
    d4,
    d4d,
    d2
};

constexpr int kNumDelaySyncs = 11;

struct DelaySyncSpec
{
    DelaySync sync;
    const char* id;    // stored in projects; never rename
    const char* name;  // menu text
    double quarters;   // length in quarter notes
};

inline const DelaySyncSpec& delaySyncSpec (DelaySync sync) noexcept
{
    static const std::array<DelaySyncSpec, kNumDelaySyncs> specs {{
        { DelaySync::d32, "1/32", "1/32", 0.125 },
        { DelaySync::d16t, "1/16t", "1/16 triplet", 1.0 / 6.0 },
        { DelaySync::d16, "1/16", "1/16", 0.25 },
        { DelaySync::d8t, "1/8t", "1/8 triplet", 1.0 / 3.0 },
        { DelaySync::d16d, "1/16d", "1/16 dotted", 0.375 },
        { DelaySync::d8, "1/8", "1/8", 0.5 },
        { DelaySync::d4t, "1/4t", "1/4 triplet", 2.0 / 3.0 },
        { DelaySync::d8d, "1/8d", "1/8 dotted", 0.75 },
        { DelaySync::d4, "1/4", "1/4", 1.0 },
        { DelaySync::d4d, "1/4d", "1/4 dotted", 1.5 },
        { DelaySync::d2, "1/2", "1/2", 2.0 },
    }};
    const int i = static_cast<int> (sync);
    return specs[static_cast<std::size_t> (i >= 0 && i < kNumDelaySyncs ? i : static_cast<int> (DelaySync::d8d))];
}

inline DelaySync toDelaySync (int value) noexcept
{
    return value >= 0 && value < kNumDelaySyncs ? static_cast<DelaySync> (value) : DelaySync::d8d;
}

inline DelaySync delaySyncFromId (const char* id, DelaySync fallback = DelaySync::d8d) noexcept
{
    for (int i = 0; i < kNumDelaySyncs; ++i)
        if (std::strcmp (delaySyncSpec (static_cast<DelaySync> (i)).id, id) == 0)
            return static_cast<DelaySync> (i);
    return fallback;
}

// Longest delay the delay line holds. A half note at 60 BPM is 2 s; slower
// tempos with long notes are capped here.
constexpr double kMaxDelaySeconds = 4.0;

inline double delaySeconds (DelaySync sync, double bpm) noexcept
{
    const double safeBpm = std::isfinite (bpm) && bpm > 1.0 ? bpm : 120.0;
    return std::min (kMaxDelaySeconds, delaySyncSpec (sync).quarters * 60.0 / safeBpm);
}

constexpr float kMaxDelayFeedback = 0.95f;

inline float clampUnit (float v, float fallback) noexcept
{
    return std::isfinite (v) ? std::clamp (v, 0.0f, 1.0f) : fallback;
}

// The kinds of reverb. Stored in projects by id (see reverbTypeSpec), not by
// number, but keep the numbers stable anyway.
enum class ReverbType : int
{
    room = 0,
    hall,
    plate,
    spring,
    gated
};

constexpr int kNumReverbTypes = 5;

struct ReverbTypeSpec
{
    ReverbType type;
    const char* id;    // stored in projects; never rename
    const char* name;  // menu text
    const char* tooltip;
    double combScale;  // length of the comb delays against Hall's
    double decayMin, decayMax; // decay time (RT60, seconds, before Tone's damping) across the Size knob
    double dampScale;  // high-frequency loss in the tail against Hall's
    double diffusion;  // allpass feedback: higher is denser
    double inputGain;  // so every type comes out at about the same loudness
    bool spring;       // add the spring's dispersion (the "boing") and band-limit it
    bool gated;        // cut the tail off after a hold time set by Size
};

inline const ReverbTypeSpec& reverbTypeSpec (ReverbType type) noexcept
{
    static const std::array<ReverbTypeSpec, kNumReverbTypes> specs {{
        { ReverbType::room, "room", "Room", "A small, tight room", 0.45, 0.4, 1.6, 1.0, 0.5, 0.013, false, false },
        { ReverbType::hall, "hall", "Hall", "A large, smooth hall", 1.0, 1.5, 7.0, 1.0, 0.5, 0.0225, false, false },
        { ReverbType::plate, "plate", "Plate", "A bright, dense plate", 0.75, 1.2, 6.0, 0.4, 0.7, 0.012, false, false },
        { ReverbType::spring, "spring", "Spring", "A twangy spring tank", 0.32, 1.0, 4.5, 0.3, 0.6, 0.0105, true, false },
        { ReverbType::gated, "gated", "Gated", "A big reverb cut short: the 80s snare. Size sets how long it stays open", 0.7, 1.43, 1.43, 0.6, 0.6, 0.016, false, true },
    }};
    const int i = static_cast<int> (type);
    return specs[static_cast<std::size_t> (i >= 0 && i < kNumReverbTypes ? i : static_cast<int> (ReverbType::hall))];
}

inline ReverbType toReverbType (int value) noexcept
{
    return value >= 0 && value < kNumReverbTypes ? static_cast<ReverbType> (value) : ReverbType::hall;
}

inline ReverbType reverbTypeFromId (const char* id, ReverbType fallback = ReverbType::hall) noexcept
{
    for (int i = 0; i < kNumReverbTypes; ++i)
        if (std::strcmp (reverbTypeSpec (static_cast<ReverbType> (i)).id, id) == 0)
            return static_cast<ReverbType> (i);
    return fallback;
}

// Gated reverb: how long the gate stays open after the last sound, across Size.
constexpr double kMinGateSeconds = 0.08, kMaxGateSeconds = 0.6;

// The effect settings saved with a project. Every value but the reverb type,
// delay time and ping-pong is 0..1. Both mixes default to 0, so a project
// saved before there were effects sounds as it did.
struct EffectsSettings
{
    DelaySync delayTime = DelaySync::d8d;
    float delayFeedback = 0.4f;  // 0 .. kMaxDelayFeedback
    float delayTone = 0.5f;      // 0 dark .. 1 bright repeats
    float delayMix = 0.0f;       // how loud the echoes are against the dry sound
    bool delayPingPong = false;  // echoes bounce left and right
    ReverbType reverbType = ReverbType::room;
    float reverbSize = 0.5f;     // decay length
    float reverbTone = 0.5f;     // 0 dark .. 1 bright
    float reverbMix = 0.0f;      // how loud the reverb is against the dry sound

    bool operator== (const EffectsSettings&) const = default;
};

inline EffectsSettings clampEffects (EffectsSettings s) noexcept
{
    const EffectsSettings d;
    s.delayTime = toDelaySync (static_cast<int> (s.delayTime));
    s.delayFeedback = std::min (kMaxDelayFeedback, clampUnit (s.delayFeedback, d.delayFeedback));
    s.delayTone = clampUnit (s.delayTone, d.delayTone);
    s.delayMix = clampUnit (s.delayMix, d.delayMix);
    s.reverbType = toReverbType (static_cast<int> (s.reverbType));
    s.reverbSize = clampUnit (s.reverbSize, d.reverbSize);
    s.reverbTone = clampUnit (s.reverbTone, d.reverbTone);
    s.reverbMix = clampUnit (s.reverbMix, d.reverbMix);
    return s;
}

// Wet level for a mix knob: a gentle square law, so the middle of the knob is
// not too loud.
inline float mixToGain (float mix) noexcept
{
    const float m = clampUnit (mix, 0.0f);
    return m * m;
}

namespace detail
{
constexpr double kTwoPiSend = 6.28318530717958647692;

// Below this a tail is treated as finished (-100 dB).
constexpr float kTailSilence = 1.0e-5f;

inline bool nonZero (float x) noexcept { return std::abs (x) > 0.0f; }

inline float flushDenormal (float x) noexcept
{
    return std::abs (x) < 1.0e-20f ? 0.0f : x;
}

// One-pole smoothing towards a target, so knob moves do not click.
struct Smoothed
{
    void prepare (double sampleRate, double seconds) noexcept
    {
        coeff = 1.0 - std::exp (-1.0 / (sampleRate * seconds));
        current = target;
    }

    double next() noexcept
    {
        current += (target - current) * coeff;
        return current;
    }

    double target = 0.0, current = 0.0, coeff = 1.0;
};
} // namespace detail

// --- Reverb --------------------------------------------------------------------

// A Schroeder/Moorer reverb in the Freeverb layout: eight damped comb filters
// in parallel, then four allpasses in series, per side. The right side's
// delays are a little longer, for width. The type (see ReverbTypeSpec) sets
// the comb lengths, how long and bright the tail is and how dense; Spring adds
// a chain of allpasses that smear the highs in time (the chirp of a real
// spring), and Gated closes a gate on the tail after a hold time. Takes a
// stereo bus and replaces it with the wet signal (no dry).
class Reverb
{
public:
    void prepare (double newSampleRate)
    {
        sampleRate = newSampleRate > 0.0 ? newSampleRate : 44100.0;

        // Room for the longest type (Hall); shorter types use part of each buffer.
        for (std::size_t side = 0; side < 2; ++side)
        {
            for (std::size_t i = 0; i < kCombs; ++i)
                combs[side][i].buffer.assign (std::max<std::size_t> (1, baseLength (combTunings[i], side)), 0.0f);
            for (std::size_t i = 0; i < kAllpasses; ++i)
                allpasses[side][i].buffer.assign (std::max<std::size_t> (1, baseLength (allpassTunings[i], side)), 0.0f);
        }

        feedback.prepare (sampleRate, 0.05);
        level.prepare (sampleRate, 0.05);
        damping.prepare (sampleRate, 0.05);
        fadeFrames = std::max (1, static_cast<int> (sampleRate * 0.01));
        gateAttack = 1.0 - std::exp (-1.0 / (sampleRate * 0.001));
        gateRelease = 1.0 / (sampleRate * 0.02); // closes in a straight line over 20 ms
        // Spring: band-limit to roughly 150 Hz .. 5 kHz, like a spring tank's transducers.
        springHighPass = 1.0 - std::exp (-detail::kTwoPiSend * 150.0 / sampleRate);
        springLowPass = 1.0 - std::exp (-detail::kTwoPiSend * std::min (5000.0, sampleRate * 0.45) / sampleRate);
        applyType (targetType);
    }

    void setParameters (ReverbType type, float size, float tone) noexcept
    {
        targetType = toReverbType (static_cast<int> (type));
        const auto& spec = reverbTypeSpec (targetType);
        const double sizeAmount = static_cast<double> (clampUnit (size, 0.6f));
        // Size sweeps the decay time evenly in ratio (log), and the comb
        // feedback is set to give that time for this type's comb lengths.
        // (DrumSynth set the feedback directly, which left Hall and Plate
        // tails short for a sustained bass line.)
        const double decay = spec.decayMin * std::pow (spec.decayMax / spec.decayMin, sizeAmount);
        feedback.target = std::min (0.985, std::pow (10.0, -3.0 * meanCombSeconds (spec) / decay));
        // A longer tail piles up more sound under a held bass line (its
        // energy grows with the decay time), which drove the output into the
        // ceiling at high Size. Above kLevelDecay seconds, turn the input
        // down by the square root of the extra length so every Size comes
        // out at about the same loudness.
        level.target = spec.inputGain * std::sqrt (std::min (1.0, kLevelDecay / decay));
        // Freeverb's damping range is 0..0.4 per sample at 44.1 kHz.
        const double damp44 = std::min (0.9, 0.4 * spec.dampScale * (1.0 - static_cast<double> (clampUnit (tone, 0.6f))));
        // Keep the damping's corner frequency the same at any sample rate.
        damping.target = 1.0 - std::pow (1.0 - damp44, 44100.0 / sampleRate);
        gateHoldFrames = static_cast<int> ((kMinGateSeconds + (kMaxGateSeconds - kMinGateSeconds) * sizeAmount) * sampleRate);

        // Nothing ringing: switch type at once (while ringing, process() fades first).
        if (targetType != currentType && ! isActive())
            applyType (targetType);
    }

    // Kept for code that predates the reverb types: a Hall.
    void setParameters (float size, float tone) noexcept { setParameters (ReverbType::hall, size, tone); }

    ReverbType getType() const noexcept { return currentType; }

    // True while the tail is still sounding (or the bus has input).
    bool isActive() const noexcept { return quietFrames < 2 * longestComb; }

    void clear() noexcept
    {
        for (auto& side : combs)
            for (auto& c : side)
            {
                std::fill (c.buffer.begin(), c.buffer.end(), 0.0f);
                c.store = 0.0f;
                c.index = 0;
            }
        for (auto& side : allpasses)
            for (auto& a : side)
            {
                std::fill (a.buffer.begin(), a.buffer.end(), 0.0f);
                a.index = 0;
            }
        for (auto& side : dispersion)
            side.fill ({});
        springState = {};
        gateHoldLeft = 0;
        gateGain = 0.0;
        quietFrames = 1 << 30;
        cleared = true;
    }

    // In place: the bus in, the wet reverb out.
    void process (float* left, float* right, int numFrames) noexcept
    {
        bool hasInput = false;
        for (int i = 0; i < numFrames && ! hasInput; ++i)
            hasInput = detail::nonZero (left[i]) || detail::nonZero (right[i]);

        if (! hasInput && ! isActive())
        {
            // Finished: switch type now if one is waiting, clear what is left
            // (far below hearing) once, then skip the work.
            if (targetType != currentType)
                applyType (targetType);
            if (! cleared)
                clear();
            std::fill (left, left + numFrames, 0.0f);
            std::fill (right, right + numFrames, 0.0f);
            return;
        }

        cleared = false;
        const auto& spec = reverbTypeSpec (currentType);
        const auto diffusion = static_cast<float> (spec.diffusion);

        for (int i = 0; i < numFrames; ++i)
        {
            // A new type while sounding: fade the old tail out over ~10 ms,
            // then switch and start clean.
            double fade = 1.0;
            if (targetType != currentType)
            {
                if (fadeLeft < 0)
                    fadeLeft = fadeFrames;
                fade = static_cast<double> (fadeLeft) / static_cast<double> (fadeFrames);
                if (--fadeLeft < 0)
                {
                    applyType (targetType);
                    fade = 1.0;
                }
            }

            const float fb = static_cast<float> (feedback.next());
            const float damp = static_cast<float> (damping.next());
            const float input = (left[i] + right[i]) * static_cast<float> (level.next());

            float out[2];
            for (std::size_t side = 0; side < 2; ++side)
            {
                float sum = 0.0f;
                for (auto& c : combs[side])
                    sum += c.process (input, fb, damp);
                for (auto& a : allpasses[side])
                    sum = a.process (sum, diffusion);
                out[side] = sum;
            }

            if (spec.spring)
                for (std::size_t side = 0; side < 2; ++side)
                    out[side] = springColour (side, out[side]);

            double gain = fade;
            if (spec.gated)
            {
                if (std::abs (input) > 1.0e-5f)
                    gateHoldLeft = gateHoldFrames;
                const double target = gateHoldLeft > 0 ? 1.0 : 0.0;
                if (gateHoldLeft > 0)
                    --gateHoldLeft;
                if (target > gateGain)
                    gateGain += (target - gateGain) * gateAttack;
                else
                    gateGain = std::max (0.0, gateGain - gateRelease);
                gain *= gateGain;
            }

            left[i] = static_cast<float> (out[0] * gain);
            right[i] = static_cast<float> (out[1] * gain);

            if (detail::nonZero (input) || std::abs (left[i]) > detail::kTailSilence || std::abs (right[i]) > detail::kTailSilence)
                quietFrames = 0;
            else if (quietFrames < (1 << 30))
                ++quietFrames;
        }
    }

private:
    static constexpr std::size_t kCombs = 8, kAllpasses = 4, kDispersion = 12;
    static constexpr double combTunings[kCombs] { 1116, 1188, 1277, 1356, 1422, 1491, 1557, 1617 };
    static constexpr double allpassTunings[kAllpasses] { 556, 441, 341, 225 };
    static constexpr double stereoSpread = 23.0;

    static double meanCombSeconds (const ReverbTypeSpec& spec) noexcept
    {
        double sum = 0.0;
        for (const auto t : combTunings)
            sum += t;
        return sum / static_cast<double> (kCombs) * spec.combScale / 44100.0;
    }

    std::size_t baseLength (double tuning, std::size_t side, double scale = 1.0) const noexcept
    {
        return static_cast<std::size_t> ((tuning * scale + static_cast<double> (side) * stereoSpread) * sampleRate / 44100.0);
    }

    // Sets the delay lengths for a type and clears the tail. Audio thread
    // (or prepare); the buffers are already big enough, so nothing allocates.
    void applyType (ReverbType type) noexcept
    {
        currentType = type;
        const auto scale = reverbTypeSpec (type).combScale;
        longestComb = 0;
        for (std::size_t side = 0; side < 2; ++side)
            for (std::size_t i = 0; i < kCombs; ++i)
            {
                auto& c = combs[side][i];
                c.length = std::clamp<std::size_t> (baseLength (combTunings[i], side, scale), 1, c.buffer.size());
                longestComb = std::max (longestComb, static_cast<int> (c.length));
            }
        fadeLeft = -1;
        clear();
    }

    // Spring: a chain of first-order allpasses smears the highs later than
    // the lows (dispersion), then a band-pass.
    float springColour (std::size_t side, float x) noexcept
    {
        constexpr float a = 0.62f;
        for (auto& stage : dispersion[side])
        {
            const float y = -a * x + stage.x1 + a * stage.y1;
            stage.x1 = x;
            stage.y1 = detail::flushDenormal (y);
            x = y;
        }

        auto& st = springState[side];
        st.low = detail::flushDenormal (st.low + (x - st.low) * static_cast<float> (springLowPass));
        st.lowest = detail::flushDenormal (st.lowest + (st.low - st.lowest) * static_cast<float> (springHighPass));
        return (st.low - st.lowest) * 1.4f;
    }

    struct Comb
    {
        float process (float input, float fb, float damp) noexcept
        {
            const float out = buffer[index];
            store = detail::flushDenormal (out * (1.0f - damp) + store * damp);
            buffer[index] = detail::flushDenormal (input + store * fb);
            if (++index >= length)
                index = 0;
            return out;
        }

        std::vector<float> buffer;
        std::size_t index = 0, length = 1;
        float store = 0.0f;
    };

    struct Allpass
    {
        float process (float input, float diffusion) noexcept
        {
            const float delayed = buffer[index];
            buffer[index] = detail::flushDenormal (input + delayed * diffusion);
            if (++index >= buffer.size())
                index = 0;
            return delayed - input;
        }

        std::vector<float> buffer;
        std::size_t index = 0;
    };

    struct AllpassStage
    {
        float x1 = 0.0f, y1 = 0.0f;
    };

    struct SpringState
    {
        float low = 0.0f, lowest = 0.0f;
    };

    double sampleRate = 44100.0;
    std::array<std::array<Comb, kCombs>, 2> combs;
    std::array<std::array<Allpass, kAllpasses>, 2> allpasses;
    std::array<std::array<AllpassStage, kDispersion>, 2> dispersion {};
    std::array<SpringState, 2> springState {};
    double springHighPass = 0.02, springLowPass = 0.5;
    detail::Smoothed feedback, damping, level;
    static constexpr double kLevelDecay = 1.5;
    ReverbType currentType = ReverbType::hall, targetType = ReverbType::hall;
    int fadeFrames = 441, fadeLeft = -1;
    int gateHoldFrames = 4410, gateHoldLeft = 0;
    double gateGain = 0.0, gateAttack = 0.02, gateRelease = 0.001;
    int longestComb = 0;
    int quietFrames = 1 << 30;
    bool cleared = true;
};

// --- Delay ---------------------------------------------------------------------

// A stereo tempo-synced delay. The repeats pass through a low-pass (Tone) on
// the way round, so each echo is a little darker. When the time changes (a
// new note length or tempo) the read point glides there rather than jumping,
// so it does not click. Takes a stereo bus and replaces it with the echoes
// (no dry).
class StereoDelay
{
public:
    void prepare (double newSampleRate)
    {
        sampleRate = newSampleRate > 0.0 ? newSampleRate : 44100.0;
        const auto len = static_cast<std::size_t> (kMaxDelaySeconds * sampleRate) + 4;
        for (auto& b : buffers)
            b.assign (len, 0.0f);
        writeIndex = 0;
        lowState = { 0.0f, 0.0f };
        delayFrames.prepare (sampleRate, 0.08);
        delayFrames.current = delayFrames.target;
        fb.prepare (sampleRate, 0.05);
        toneCoeff.prepare (sampleRate, 0.05);
        quietFrames = 1 << 30;
        cleared = true;
    }

    void setParameters (double seconds, float feedback, float tone) noexcept
    {
        const double maxFrames = static_cast<double> (buffers[0].size()) - 4.0;
        delayFrames.target = std::clamp (seconds * sampleRate, 1.0, std::max (1.0, maxFrames));
        fb.target = static_cast<double> (std::min (kMaxDelayFeedback, clampUnit (feedback, 0.35f)));
        // Tone 0 = 1 kHz, 1 = 16 kHz corner on the repeats.
        const double hz = 1000.0 * std::pow (16.0, static_cast<double> (clampUnit (tone, 0.6f)));
        toneCoeff.target = 1.0 - std::exp (-detail::kTwoPiSend * std::min (hz, sampleRate * 0.45) / sampleRate);
    }

    // Jump straight to the new time (e.g. before playback starts).
    void snap() noexcept
    {
        delayFrames.current = delayFrames.target;
        fb.current = fb.target;
        toneCoeff.current = toneCoeff.target;
    }

    double getDelayFrames() const noexcept { return delayFrames.current; }

    // Ping-pong echoes. Takes effect on the next echo written; the ones
    // already in the line play out where they were going.
    void setPingPong (bool shouldPingPong) noexcept { pingPong = shouldPingPong; }

    bool isActive() const noexcept { return quietFrames < static_cast<int> (delayFrames.current) + 64; }

    void clear() noexcept
    {
        for (auto& b : buffers)
            std::fill (b.begin(), b.end(), 0.0f);
        lowState = { 0.0f, 0.0f };
        quietFrames = 1 << 30;
        cleared = true;
    }

    // In place: the bus in, the echoes out.
    void process (float* left, float* right, int numFrames) noexcept
    {
        if (buffers[0].empty())
            return;

        bool hasInput = false;
        for (int i = 0; i < numFrames && ! hasInput; ++i)
            hasInput = detail::nonZero (left[i]) || detail::nonZero (right[i]);

        if (! hasInput && ! isActive())
        {
            // Nothing in the line: keep the glide going so the time is right
            // when the next sound arrives, but skip the work.
            // Clear what is left once, so a longer time later cannot read old echoes.
            if (! cleared)
                clear();
            for (int i = 0; i < numFrames; ++i)
                delayFrames.next();
            std::fill (left, left + numFrames, 0.0f);
            std::fill (right, right + numFrames, 0.0f);
            return;
        }

        cleared = false;

        const auto size = buffers[0].size();
        float* io[2] { left, right };

        for (int i = 0; i < numFrames; ++i)
        {
            const double d = delayFrames.next();
            const float feedback = static_cast<float> (fb.next());
            const float tone = static_cast<float> (toneCoeff.next());

            // Read with linear interpolation, d frames behind the write point.
            double readPos = static_cast<double> (writeIndex) - d;
            if (readPos < 0.0)
                readPos += static_cast<double> (size);
            const auto i0 = static_cast<std::size_t> (readPos);
            const auto i1 = i0 + 1 < size ? i0 + 1 : 0;
            const float frac = static_cast<float> (readPos - static_cast<double> (i0));

            bool loud = false;
            for (int ch = 0; ch < 2; ++ch)
            {
                const auto& b = buffers[(std::size_t) ch];
                const float echo = b[i0] + (b[i1] - b[i0]) * frac;
                auto& low = lowState[(std::size_t) ch];
                low = detail::flushDenormal (low + (echo - low) * tone);
                loud = loud || detail::nonZero (io[ch][i]) || std::abs (low) > detail::kTailSilence;
            }

            // Straight: each side repeats itself. Ping-pong: the input goes in
            // on the left only and each side feeds the other, so the echoes
            // bounce left, right, left...
            const float inL = io[0][i], inR = io[1][i];
            const float writeL = pingPong ? 0.5f * (inL + inR) + lowState[1] * feedback : inL + lowState[0] * feedback;
            const float writeR = pingPong ? lowState[0] * feedback : inR + lowState[1] * feedback;
            buffers[0][writeIndex] = detail::flushDenormal (writeL);
            buffers[1][writeIndex] = detail::flushDenormal (writeR);
            io[0][i] = lowState[0];
            io[1][i] = lowState[1];

            if (++writeIndex >= size)
                writeIndex = 0;

            if (loud)
                quietFrames = 0;
            else if (quietFrames < (1 << 30))
                ++quietFrames;
        }
    }

private:
    double sampleRate = 44100.0;
    std::array<std::vector<float>, 2> buffers;
    std::size_t writeIndex = 0;
    std::array<float, 2> lowState { 0.0f, 0.0f };
    detail::Smoothed delayFrames, fb, toneCoeff;
    int quietFrames = 1 << 30;
    bool cleared = true;
    bool pingPong = false;
};

// How loud the reverb comes back at full Mix, and how far the dry sound dips
// under it then. The reverb rings over every following note, so added at full
// level on top of a full-level dry bass it went well past 0 dBFS and clipped
// (heard as crackle). These keep full Mix at about the dry level.
constexpr float kReverbReturn = 0.55f;
constexpr float kReverbDryDip = 0.3f;

// Above this the chain's output bends smoothly towards 1.0 (0 dBFS) instead
// of clipping hard. Below it the signal is untouched.
constexpr float kSoftClipKnee = 0.8f;

// A smooth ceiling: unchanged up to the knee, then a tanh curve that meets it
// with the same slope and never passes 1.
inline float softClip (float x) noexcept
{
    const float a = std::abs (x);
    if (a <= kSoftClipKnee)
        return x;
    const float range = 1.0f - kSoftClipKnee;
    const float y = kSoftClipKnee + range * std::tanh ((a - kSoftClipKnee) / range);
    return x < 0.0f ? -y : y;
}

// --- The chain -------------------------------------------------------------------

// Delay, then reverb, on the voice's output. Each effect is added on top of
// the dry sound, so both Mix knobs at 0 leave the sound exactly as it was.
// The reverb hears the echoes too, so they sit in the same space. As reverb
// Mix goes up the dry sound dips a little, and while either effect is on the
// output passes a soft ceiling (softClip), so a loud mix bends instead of
// clipping.
//
// prepare() allocates; process() is for the audio thread and does neither
// allocate nor lock.
class EffectsChain
{
public:
    // Frames process() handles at once; render longer blocks in pieces.
    static constexpr int kMaxBlock = 256;

    void prepare (double sampleRate)
    {
        delay.prepare (sampleRate);
        reverb.prepare (sampleRate);
        delayMix.prepare (sampleRate, 0.02);
        reverbMix.prepare (sampleRate, 0.02);
        setSettings (settings, bpm);
        snap();
    }

    // Call once per block before process(). The delay time follows bpm.
    void setSettings (const EffectsSettings& newSettings, double newBpm) noexcept
    {
        settings = clampEffects (newSettings);
        bpm = newBpm;
        delay.setParameters (delaySeconds (settings.delayTime, bpm), settings.delayFeedback, settings.delayTone);
        delay.setPingPong (settings.delayPingPong);
        reverb.setParameters (settings.reverbType, settings.reverbSize, settings.reverbTone);
        delayMix.target = mixToGain (settings.delayMix);
        reverbMix.target = mixToGain (settings.reverbMix);
    }

    // Jump straight to the settings (before playback or an export starts).
    void snap() noexcept
    {
        delay.snap();
        delayMix.current = delayMix.target;
        reverbMix.current = reverbMix.target;
    }

    void clear() noexcept
    {
        delay.clear();
        reverb.clear();
    }

    // True while echoes or a reverb tail are still sounding.
    bool isActive() const noexcept { return delay.isActive() || reverb.isActive(); }

    // In place on a stereo pair. numFrames must be at most kMaxBlock.
    void process (float* left, float* right, int numFrames) noexcept
    {
        numFrames = std::clamp (numFrames, 0, kMaxBlock);

        // An effect whose mix is at zero is skipped, so it costs nothing when off.
        const bool delayOn = delayMix.target > 0.0 || delayMix.current > 1.0e-6;
        if (delayOn)
        {
            std::copy (left, left + numFrames, wetL.begin());
            std::copy (right, right + numFrames, wetR.begin());
            delay.process (wetL.data(), wetR.data(), numFrames);
            for (int i = 0; i < numFrames; ++i)
            {
                const auto g = static_cast<float> (delayMix.next());
                left[i] += wetL[(std::size_t) i] * g;
                right[i] += wetR[(std::size_t) i] * g;
            }
        }
        else if (delay.isActive())
        {
            // Turned off: drop what is left, so turning it up later starts clean.
            delay.clear();
        }

        const bool reverbOn = reverbMix.target > 0.0 || reverbMix.current > 1.0e-6;
        if (reverbOn)
        {
            std::copy (left, left + numFrames, wetL.begin());
            std::copy (right, right + numFrames, wetR.begin());
            reverb.process (wetL.data(), wetR.data(), numFrames);
            for (int i = 0; i < numFrames; ++i)
            {
                const auto g = static_cast<float> (reverbMix.next());
                const float dry = 1.0f - kReverbDryDip * g, wet = kReverbReturn * g;
                left[i] = left[i] * dry + wetL[(std::size_t) i] * wet;
                right[i] = right[i] * dry + wetR[(std::size_t) i] * wet;
            }
        }
        else if (reverb.isActive())
        {
            // Turned off: drop what is left, so turning it up later starts clean.
            reverb.clear();
        }

        if (delayOn || reverbOn)
            for (int i = 0; i < numFrames; ++i)
            {
                left[i] = softClip (left[i]);
                right[i] = softClip (right[i]);
            }
    }

    const EffectsSettings& getSettings() const noexcept { return settings; }
    double getDelayFrames() const noexcept { return delay.getDelayFrames(); }

private:
    StereoDelay delay;
    Reverb reverb;
    detail::Smoothed delayMix, reverbMix;
    EffectsSettings settings;
    double bpm = 120.0;
    std::array<float, kMaxBlock> wetL {}, wetR {};
};

} // namespace basssynth
