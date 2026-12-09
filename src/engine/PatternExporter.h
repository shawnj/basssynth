#pragma once

#include "PatternLength.h"
#include "SynthEngine.h"

#include <juce_audio_formats/juce_audio_formats.h>

#include <functional>

// Offline export of the current pattern to WAV or AIFF.
//
// Export renders with its own SynthEngine and Sequencer, fed from a snapshot
// of the live state, so it runs on a worker thread while the app keeps
// playing, and it sounds exactly like playback, cutoff lane included.
namespace exporter
{
// The pattern and sound as they are when Export is pressed.
struct Pattern
{
    double bpm = basssynth::kDefaultBpm;
    double swing = basssynth::kStraightSwing;
    basssynth::SynthSound sound;
    float volumeDb = basssynth::kDefaultVolumeDb;
    basssynth::EffectsSettings effects;
    basssynth::Pattern pattern;

    // True if any step plays a note.
    bool sounds() const noexcept { return ! pattern.isSilent(); }
};

enum class Format
{
    wav,
    aiff
};

struct Options
{
    Format format = Format::wav;
    int bitDepth = 24;            // 16, 24, or 32-bit float (WAV only)
    double sampleRate = 48000.0;
    int bars = 0;                 // 0 = one pattern cycle, else 1..kMaxExportBars
    bool ringOut = false;         // let the last note, echoes and reverb ring out past the end (not loopable)
};

constexpr double kMaxRingOutSeconds = 10.0; // long enough for high delay feedback

const char* extension (Format format) noexcept;
juce::Array<int> bitDepthsFor (Format format);

// Length of the export in sixteenth notes, and in frames before any ring-out.
int64_t lengthInSixteenths (const Pattern& pattern, const Options& options) noexcept;
int64_t lengthInFrames (const Pattern& pattern, const Options& options) noexcept;

// Receives rendered audio, two channels, block by block.
using Sink = std::function<bool (const float* const* channels, int numFrames)>;
// Receives progress 0..1. Return false to cancel.
using Progress = std::function<bool (double)>;

// Renders the pattern from its first step. Returns false if cancelled or the sink failed.
bool render (const Pattern& pattern, double sampleRate, int64_t lengthFrames, bool ringOut,
             const Sink& sink, const Progress& progress = {});

// Same, into a buffer (for tests and short renders).
juce::AudioBuffer<float> renderToBuffer (const Pattern& pattern, double sampleRate, int64_t lengthFrames,
                                         bool ringOut = false);

// The file for a chosen path: the extension is set to match the format
// (.wav, or .aif unless the user typed .aiff).
juce::File fileFor (const juce::File& chosen, Format format);

struct Result
{
    juce::File file;
    float peak = 0.0f;  // highest sample (1.0 = 0 dBFS)
    bool cancelled = false;

    // Integer formats clip above 0 dBFS.
    bool clipped (const Options& options) const noexcept;
};

// Renders and writes fileFor (chosenFile). Returns an error message, or empty
// on success. A cancelled export deletes the file it had started.
juce::String exportPattern (const Pattern& pattern, const Options& options, const juce::File& chosenFile,
                            Result& result, const Progress& progress = {});
} // namespace exporter
