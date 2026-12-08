#pragma once

#include <algorithm>
#include <cmath>

namespace basssynth
{

// Output volume. Plain C++ so it can be unit tested.

constexpr float kMinVolumeDb = -60.0f; // at or below this the synth is silent
constexpr float kMaxVolumeDb = 6.0f;
constexpr float kDefaultVolumeDb = 0.0f;

inline float clampVolumeDb (float db) noexcept
{
    return std::isfinite (db) ? std::clamp (db, kMinVolumeDb, kMaxVolumeDb) : kDefaultVolumeDb;
}

// Linear gain for a volume in dB. The bottom of the range is silence.
inline float dbToGain (float db) noexcept
{
    db = clampVolumeDb (db);
    return db <= kMinVolumeDb ? 0.0f : std::pow (10.0f, db / 20.0f);
}

// Moves a gain linearly to a new target over a fixed time, so knob moves do
// not click (no zipper noise). Audio thread only; never allocates.
class GainRamp
{
public:
    void prepare (double sampleRate, double rampSeconds = 0.02) noexcept
    {
        rampFrames = std::max (1, static_cast<int> (sampleRate * rampSeconds));
        snap();
    }

    void setTarget (float g) noexcept
    {
        // Same target: keep any ramp in progress going rather than restarting it.
        if (std::abs (g - target) < 1.0e-7f)
            return;

        target = g;
        remaining = rampFrames;
        step = (target - current) / static_cast<float> (rampFrames);
    }

    // Jump straight to the target.
    void snap() noexcept
    {
        current = target;
        remaining = 0;
    }

    // The gain for the next frame.
    float next() noexcept
    {
        if (remaining > 0)
        {
            if (--remaining == 0)
                current = target;
            else
                current += step;
        }
        return current;
    }

    float getCurrent() const noexcept { return current; }
    float getTarget() const noexcept { return target; }
    bool isRamping() const noexcept { return remaining > 0; }

private:
    float current = 1.0f, target = 1.0f, step = 0.0f;
    int remaining = 0;
    int rampFrames = 882;
};

} // namespace basssynth
