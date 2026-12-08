#pragma once

#include <cmath>
#include <cstdint>

namespace basssynth
{

// Tempo and the step grid. Every step of a pattern is a sixteenth note, as on
// the classic bass-line machines. Plain C++ so it can be unit tested.

constexpr int kMinBpm = 20;
constexpr int kMaxBpm = 300;
constexpr int kDefaultBpm = 125;

// One step is a sixteenth note: a quarter of a beat.
constexpr double kStepBeats = 0.25;

constexpr double clampBpm (double bpm) noexcept
{
    return bpm < kMinBpm ? kMinBpm : (bpm > kMaxBpm ? kMaxBpm : bpm);
}

// Length of one step in seconds.
inline double stepLengthSeconds (double bpm) noexcept
{
    return (60.0 / bpm) * kStepBeats;
}

// Sample position (rounded down) at which a step starts, counted from the start
// of playback. Computing from the step index rather than adding rounded
// lengths keeps long patterns locked to the tempo.
inline int64_t stepStartSample (int64_t stepIndex, double bpm, double sampleRate) noexcept
{
    const double beats = static_cast<double> (stepIndex) * kStepBeats;
    return static_cast<int64_t> (std::floor (beats * (60.0 / bpm) * sampleRate));
}

// Swing, in percent: how far through a pair of steps the second one lands.
// 50 is straight; 66.7 is a triplet feel; 75 delays the second step by half
// a step (a dotted feel).
constexpr double kStraightSwing = 50.0;
constexpr double kMaxSwing = 75.0;

constexpr double clampSwing (double swing) noexcept
{
    return swing < kStraightSwing ? kStraightSwing : (swing > kMaxSwing ? kMaxSwing : swing);
}

// Beat at which step k plays, with swing: every odd step (the second of each
// pair) is pushed later by (swing - 50)% of a step pair.
inline double swungStepBeat (int64_t k, double swing) noexcept
{
    const double base = static_cast<double> (k) * kStepBeats;
    if ((k & 1) == 0)
        return base;
    return base + (clampSwing (swing) - kStraightSwing) / 50.0 * kStepBeats;
}

} // namespace basssynth
