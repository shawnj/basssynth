#pragma once

#include "Pattern.h"
#include "Timing.h"

#include <cstdint>

namespace basssynth
{

// How long an export is. Plain C++ so it can be unit tested.
//
// One pattern cycle is the pattern's length in sixteenths, so a 16-step
// pattern is one bar and a 12-step pattern three quarters of one. Exporting a
// whole number of bars instead repeats the pattern to fill them.

constexpr int kMaxExportBars = 64;
constexpr int64_t kSixteenthsPerBar = 16;

constexpr int clampExportBars (int bars) noexcept
{
    return bars < 1 ? 1 : (bars > kMaxExportBars ? kMaxExportBars : bars);
}

constexpr int64_t cycleSixteenths (const Pattern& p) noexcept
{
    return static_cast<int64_t> (clampSteps (p.length));
}

// Number of frames in a stretch of sixteenths. It uses the same grid as the
// sequencer, so a rendered cycle ends exactly where the next one would start
// and the file loops without a gap or overlap.
inline int64_t sixteenthsToFrames (int64_t sixteenths, double bpm, double sampleRate) noexcept
{
    return stepStartSample (sixteenths, clampBpm (bpm), sampleRate);
}

} // namespace basssynth
