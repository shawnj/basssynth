#include "PatternExporter.h"

#include "Sequencer.h"

#include <array>

namespace exporter
{
namespace
{
constexpr int blockSize = 512;
constexpr int maxEvents = 64;

std::unique_ptr<juce::AudioFormat> makeFormat (Format format)
{
    if (format == Format::aiff)
        return std::make_unique<juce::AiffAudioFormat>();
    return std::make_unique<juce::WavAudioFormat>();
}
} // namespace

const char* extension (Format format) noexcept
{
    return format == Format::aiff ? ".aif" : ".wav";
}

juce::Array<int> bitDepthsFor (Format format)
{
    // JUCE writes AIFF at up to 24 bits; 32-bit is float WAV only.
    if (format == Format::aiff)
        return { 16, 24 };
    return { 16, 24, 32 };
}

int64_t lengthInSixteenths (const Pattern& pattern, const Options& options) noexcept
{
    return options.bars > 0 ? basssynth::clampExportBars (options.bars) * basssynth::kSixteenthsPerBar
                            : basssynth::cycleSixteenths (pattern.pattern);
}

int64_t lengthInFrames (const Pattern& pattern, const Options& options) noexcept
{
    return basssynth::sixteenthsToFrames (lengthInSixteenths (pattern, options), pattern.bpm, options.sampleRate);
}

bool Result::clipped (const Options& options) const noexcept
{
    const bool isFloat = options.format == Format::wav && options.bitDepth == 32;
    return ! isFloat && peak > 1.0f;
}

bool render (const Pattern& pattern, double sampleRate, int64_t lengthFrames, bool ringOut,
             const Sink& sink, const Progress& progress)
{
    if (sampleRate <= 0.0 || lengthFrames <= 0)
        return false;

    SynthEngine engine;
    basssynth::Sequencer sequencer;

    // With a cutoff lane, start the filter where the end of the pattern
    // leaves it, so the first pass glides into step 0 just as every repeat
    // does: the file loops seamlessly and never glides in from the knob.
    auto sound = pattern.sound;
    const int last = basssynth::clampSteps (pattern.pattern.length) - 1;
    if (const int v = basssynth::cutoffLaneValueAt (pattern.pattern, last); v != basssynth::kNoLaneValue)
        sound.params[basssynth::cutoff] = basssynth::ccToParamValue (basssynth::cutoff, v);

    engine.setSound (sound);
    engine.setVolumeDb (pattern.volumeDb);
    engine.setEffects (pattern.effects);
    engine.setBpm (pattern.bpm);
    sequencer.setPattern (pattern.pattern);
    sequencer.setSwing (pattern.swing);
    sequencer.setBpm (pattern.bpm);
    engine.prepare (sampleRate);
    sequencer.setPlaying (true);

    juce::AudioBuffer<float> block (2, blockSize);
    std::array<basssynth::NoteEvent, maxEvents> events;

    const auto maxRing = ringOut ? (int64_t) (kMaxRingOutSeconds * sampleRate) : 0;
    const auto totalForProgress = (double) (lengthFrames + maxRing);
    int64_t done = 0;
    int blocksSinceReport = 0;

    auto renderBlock = [&] (int n, bool withSteps)
    {
        block.clear();
        const int numEvents = withSteps ? sequencer.advance (sampleRate, n, events.data(), maxEvents) : 0;
        engine.render (block.getArrayOfWritePointers(), 2, n, events.data(), numEvents);
        if (! sink (block.getArrayOfReadPointers(), n))
            return false;

        done += n;
        if (progress && ++blocksSinceReport >= 64)
        {
            blocksSinceReport = 0;
            if (! progress ((double) done / totalForProgress))
                return false;
        }
        return true;
    };

    while (done < lengthFrames)
        if (! renderBlock ((int) std::min<int64_t> (blockSize, lengthFrames - done), true))
            return false;

    if (ringOut)
    {
        // No new steps: end any held note and let it, the echoes and the
        // reverb tail fade.
        sequencer.setPlaying (false);
        engine.allNotesOff();

        const auto end = lengthFrames + maxRing;
        do
        {
            if (! renderBlock ((int) std::min<int64_t> (blockSize, end - done), false))
                return false;
        } while (done < end && engine.isRinging());
    }

    return ! progress || progress (1.0);
}

juce::AudioBuffer<float> renderToBuffer (const Pattern& pattern, double sampleRate, int64_t lengthFrames, bool ringOut)
{
    const auto capacity = lengthFrames + (ringOut ? (int64_t) (kMaxRingOutSeconds * sampleRate) : 0);
    juce::AudioBuffer<float> out (2, (int) juce::jmax<int64_t> (0, capacity));
    out.clear();
    int written = 0;

    render (pattern, sampleRate, lengthFrames, ringOut,
            [&] (const float* const* channels, int n)
            {
                for (int ch = 0; ch < 2; ++ch)
                    out.copyFrom (ch, written, channels[ch], n);
                written += n;
                return true;
            });

    out.setSize (2, written, true);
    return out;
}

juce::File fileFor (const juce::File& chosen, Format format)
{
    if (format == Format::aiff && chosen.hasFileExtension ("aiff"))
        return chosen;
    return chosen.withFileExtension (extension (format));
}

juce::String exportPattern (const Pattern& pattern, const Options& options, const juce::File& chosenFile,
                            Result& result, const Progress& progress)
{
    result = {};
    const auto file = fileFor (chosenFile, options.format);
    const auto length = lengthInFrames (pattern, options);
    const auto format = makeFormat (options.format);

    if (! bitDepthsFor (options.format).contains (options.bitDepth))
        return juce::String (options.bitDepth) + "-bit is not available for this format.";

    if (const auto made = file.getParentDirectory().createDirectory(); made.failed())
        return "Could not create " + file.getParentDirectory().getFullPathName() + ": " + made.getErrorMessage();

    // FileOutputStream appends to an existing file, so start from nothing.
    if (file.exists() && ! file.deleteFile())
        return "Could not replace " + file.getFullPathName() + ".";

    std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::FileOutputStream> (file);
    if (auto* fos = dynamic_cast<juce::FileOutputStream*> (stream.get()); fos == nullptr || fos->failedToOpen())
        return "Could not write to " + file.getFullPathName() + ".";

    using WriterOptions = juce::AudioFormatWriterOptions;
    const auto writerOptions = WriterOptions()
                                   .withSampleRate (options.sampleRate)
                                   .withNumChannels (2)
                                   .withBitsPerSample (options.bitDepth)
                                   .withSampleFormat (options.bitDepth == 32 && options.format == Format::wav
                                                          ? WriterOptions::SampleFormat::floatingPoint
                                                          : WriterOptions::SampleFormat::integral);

    auto writer = format->createWriterFor (stream, writerOptions);
    if (writer == nullptr)
    {
        file.deleteFile();
        return "This bit depth or sample rate cannot be written to " + format->getFormatName() + ".";
    }

    float peak = 0.0f;
    bool cancelled = false;
    const bool ok = render (pattern, options.sampleRate, length, options.ringOut,
                            [&] (const float* const* channels, int n)
                            {
                                for (int ch = 0; ch < 2; ++ch)
                                    peak = juce::jmax (peak, juce::FloatVectorOperations::findMaximum (channels[ch], n),
                                                       -juce::FloatVectorOperations::findMinimum (channels[ch], n));
                                return writer->writeFromFloatArrays (channels, 2, n);
                            },
                            [&] (double p)
                            {
                                cancelled = progress && ! progress (p);
                                return ! cancelled;
                            });

    writer.reset(); // writes the header and closes the file

    if (cancelled)
    {
        file.deleteFile();
        result.cancelled = true;
        return {};
    }

    if (! ok)
    {
        file.deleteFile();
        return "Could not write " + file.getFileName() + ". The disk may be full.";
    }

    result.file = file;
    result.peak = peak;
    return {};
}
} // namespace exporter
