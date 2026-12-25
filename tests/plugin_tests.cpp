// Tests for the plugin's processor, played the way a host does it.

#include "plugin/PluginProcessor.h"

#include <cmath>
#include <cstdio>
#include <thread>

static int failures = 0;

#define CHECK(cond)                                                       \
    do                                                                    \
    {                                                                     \
        if (! (cond))                                                     \
        {                                                                 \
            std::printf ("FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond); \
            ++failures;                                                   \
        }                                                                 \
    } while (false)

static bool near (double a, double b, double eps = 1e-3) { return std::abs (a - b) < eps; }

constexpr double rate = 48000.0;
constexpr int blockSize = 480; // 0.02 beats at 120 BPM

// A host with a transport that runs from beat 0.
struct Host final : private juce::AudioPlayHead
{
    explicit Host (BassSynthProcessor& p) : processor (p)
    {
        processor.setPlayHead (this);
        processor.setRateAndBufferSizeDetails (rate, blockSize);
        processor.prepareToPlay (rate, blockSize);
    }

    ~Host() override { processor.setPlayHead (nullptr); }

    juce::Optional<PositionInfo> getPosition() const override
    {
        PositionInfo info;
        info.setIsPlaying (playing);
        info.setBpm (bpm);
        info.setPpqPosition (beat);
        return info;
    }

    // Runs numBlocks and returns the output.
    juce::AudioBuffer<float> run (int numBlocks, juce::MidiBuffer midi = {})
    {
        juce::AudioBuffer<float> all (2, numBlocks * blockSize);
        for (int b = 0; b < numBlocks; ++b)
        {
            juce::AudioBuffer<float> block (2, blockSize);
            processor.processBlock (block, midi);
            midi.clear();
            for (int ch = 0; ch < 2; ++ch)
                all.copyFrom (ch, b * blockSize, block, ch, 0, blockSize);
            if (playing)
                beat += blockSize * bpm / 60.0 / rate;
        }
        return all;
    }

    int note() const { return processor.session.engine.getSoundingNote(); }

    BassSynthProcessor& processor;
    bool playing = false;
    double bpm = 120.0, beat = 0.0;
};

static juce::AudioProcessorParameter* parameter (BassSynthProcessor& p, const juce::String& id)
{
    for (auto* candidate : p.getParameters())
        if (auto* withId = dynamic_cast<juce::AudioProcessorParameterWithID*> (candidate); withId != nullptr && withId->paramID == id)
            return candidate;
    CHECK (false);
    return nullptr;
}

static juce::MidiBuffer midiAt (int offset, const juce::MidiMessage& message)
{
    juce::MidiBuffer midi;
    midi.addEvent (message, offset);
    return midi;
}
static juce::MidiMessage on (int note, int velocity = 80) { return juce::MidiMessage::noteOn (1, note, (juce::uint8) velocity); }
static juce::MidiMessage off (int note) { return juce::MidiMessage::noteOff (1, note); }

// A pattern with the same held note on every step.
static basssynth::Pattern drone (int note)
{
    basssynth::Pattern p;
    for (auto& s : p.steps)
        s = { note, 0, true, false, true };
    return p;
}

static void testFollowsTransport()
{
    BassSynthProcessor p;
    Host host (p);

    // A new instance is silent, whether the host plays or not.
    host.playing = true;
    CHECK (near (host.run (100).getMagnitude (0, 48000), 0.0));
    host.playing = false;
    host.run (1);

    basssynth::Pattern pattern;
    pattern.steps[4].gate = true; // beat 2 of the bar
    p.session.setPattern (0, pattern);
    CHECK (near (host.run (100).getMagnitude (0, 48000), 0.0)); // stopped: silent

    host.beat = 0.0;
    host.playing = true;
    auto out = host.run (100); // one second = 2 beats
    CHECK (near (out.getMagnitude (0, 24000), 0.0));
    CHECK (out.getMagnitude (24000, 3000) > 0.1f);
    CHECK (near (p.session.getBpm(), 120.0) && near (p.session.engine.getBpm(), 120.0));

    // Stopping the host ends the note.
    p.session.setPattern (0, drone (0));
    host.run (20);
    CHECK (host.note() == 36);
    host.playing = false;
    host.run (10);
    CHECK (host.note() == -1);

    // At another tempo the step moves with the beat.
    p.session.setPattern (0, pattern);
    host.bpm = 60.0;
    host.beat = 0.0;
    host.playing = true;
    out = host.run (110);
    CHECK (near (out.getMagnitude (0, 48000), 0.0) && out.getMagnitude (48000, 3000) > 0.1f);
    CHECK (near (p.session.engine.getBpm(), 60.0));
}

static void testKeys()
{
    BassSynthProcessor p;
    Host host (p);

    // A key starts at its exact frame, host stopped or not.
    const auto out = host.run (1, midiAt (123, on (40)));
    CHECK (near (out.getMagnitude (0, 123), 0.0, 1e-9) && out.getMagnitude (123, 300) > 0.0f);
    CHECK (host.note() == 40);
    host.run (5, midiAt (0, off (40)));
    CHECK (host.note() == -1);

    // The channel is respected.
    basssynth::MidiMap map;
    map.channel = 5;
    p.session.setMidiMap (map);
    host.run (1, midiAt (0, on (40)));
    CHECK (host.note() == -1);
    p.session.setMidiMap ({});

    // A key has the voice to itself while it is held, then the pattern is back.
    p.session.setPattern (0, drone (0));
    host.playing = true;
    host.run (20);
    CHECK (host.note() == 36);
    host.run (1, midiAt (10, on (50)));
    for (int b = 0; b < 50; ++b)
    {
        host.run (1);
        CHECK (host.note() == 50);
    }

    // Let go exactly where a step starts, that step plays.
    host.beat = 8.0;
    host.run (1, midiAt (0, off (50)));
    CHECK (host.note() == 36);

    // Pattern off: only keys play.
    parameter (p, "patternOn")->setValue (0.0f);
    host.run (20);
    CHECK (host.note() == -1);
    host.run (1, midiAt (0, on (45)));
    CHECK (host.note() == 45);
    host.run (5, midiAt (0, juce::MidiMessage::allNotesOff (1)));
    CHECK (host.note() == -1);

    // A flood of notes in one block leaves none hanging.
    juce::MidiBuffer flood;
    for (int i = 0; i < 400; ++i)
        flood.addEvent (on (i % 100), i);
    for (int n = 0; n < 100; ++n)
        flood.addEvent (off (n), 450);
    host.run (6, flood);
    CHECK (host.note() == -1);
}

static void testControllers()
{
    BassSynthProcessor p;
    Host host (p);
    host.run (1, midiAt (0, juce::MidiMessage::controllerEvent (1, 74, 127)));
    CHECK (near (p.session.engine.getParam (basssynth::cutoff), 8000.0, 1.0));
    CHECK (near (parameter (p, "cutoff")->getValue(), 1.0));

    p.session.startMidiLearn (1); // Res
    host.run (1, midiAt (0, juce::MidiMessage::controllerEvent (1, 20, 0)));
    CHECK (p.session.takeLearnedSlot() == 1 && p.session.takeLearnedSlot() == -1);
    CHECK (p.session.getMidiMap().knobCc[1] == 20);
    CHECK (near (p.session.engine.getParam (basssynth::resonance), 0.0));
}

static void testParameters()
{
    BassSynthProcessor p;
    CHECK (p.getParameters().size() == basssynth::kNumParams + 14);

    // Every parameter reads back what was set, and starts at its default.
    for (auto* param : p.getParameters())
    {
        CHECK (near (param->getValue(), param->getDefaultValue()));
        for (const float v : { 0.0f, 1.0f, 0.3f })
        {
            param->setValue (v);
            const float steps = (float) (param->getNumSteps() - 1);
            CHECK (near (param->getValue(), param->isDiscrete() ? std::round (v * steps) / steps : v, 0.02));
            // Text converts back to the same value.
            const auto text = param->getText (param->getValue(), 64);
            CHECK (text.isNotEmpty() && near (param->getValueForText (text), param->getValue(), 0.01));
        }
        param->setValue (param->getDefaultValue());
    }

    // They control the same thing as the window.
    parameter (p, "reverbMix")->setValue (0.5f);
    parameter (p, "delayPingPong")->setValue (1.0f);
    CHECK (near (p.session.engine.getEffects().reverbMix, 0.5) && p.session.engine.getEffects().delayPingPong);
    p.session.engine.setWaveform (basssynth::Waveform::square);
    CHECK (near (parameter (p, "waveform")->getValue(), 1.0));
    CHECK (parameter (p, "waveform")->getText (1.0f, 20) == "Square");

    // Automating Pattern switches what plays.
    p.session.setPattern (0, drone (0));
    p.session.setPattern (3, drone (7));
    Host host (p);
    host.playing = true;
    host.run (20);
    CHECK (host.note() == 36);
    auto* pattern = parameter (p, "pattern");
    pattern->setValue (pattern->getValueForText ("4"));
    host.run (20);
    CHECK (host.note() == 43 && p.session.capture().currentPattern == 3);

    // Editing one effect leaves another alone, even from an old copy.
    auto before = p.session.engine.getEffects();
    auto after = before;
    after.delayTone = 0.9f;
    parameter (p, "reverbMix")->setValue (0.8f); // in between
    p.session.engine.changeEffects (before, after);
    CHECK (near (p.session.engine.getEffects().reverbMix, 0.8) && near (p.session.engine.getEffects().delayTone, 0.9));
}

// Counts what a host hears about parameters.
struct HostListener final : juce::AudioProcessorListener
{
    void audioProcessorParameterChanged (juce::AudioProcessor*, int, float) override { ++changes; }
    void audioProcessorParameterChangeGestureBegin (juce::AudioProcessor*, int) override { ++begins; }
    void audioProcessorParameterChangeGestureEnd (juce::AudioProcessor*, int) override { ++ends; }
    void audioProcessorChanged (juce::AudioProcessor*, const ChangeDetails& d) override { dirty += d.nonParameterStateChanged ? 1 : 0; }
    int changes = 0, begins = 0, ends = 0, dirty = 0;
};

static void testTellsHostAboutEdits()
{
    BassSynthProcessor p;
    HostListener host;
    p.addListener (&host);

    p.tellHostAboutEdits (true);
    CHECK (host.changes == 0 && host.dirty == 0);

    p.session.engine.setParam (basssynth::cutoff, 1000.0f); // in the window
    p.tellHostAboutEdits (true);
    CHECK (host.changes == 1 && host.begins == 1 && host.ends == 1 && host.dirty == 0);

    parameter (p, "drive")->setValue (0.9f); // by the host: nothing to tell
    {
        Host transport (p);
        transport.run (1, midiAt (0, juce::MidiMessage::controllerEvent (1, 71, 10)));
    }
    p.tellHostAboutEdits (true);
    CHECK (host.changes == 1 && host.dirty == 0);

    p.session.setPattern (2, drone (3));
    p.tellHostAboutEdits (true);
    p.tellHostAboutEdits (true);
    CHECK (host.changes == 1 && host.dirty == 1);

    // Restoring a state is the host's own doing.
    juce::MemoryBlock state;
    BassSynthProcessor().getStateInformation (state);
    p.setStateInformation (state.getData(), (int) state.getSize());
    p.tellHostAboutEdits (true);
    CHECK (host.changes == 1 && host.dirty == 1);
    p.removeListener (&host);
}

static void testSaveAndRestore()
{
    juce::MemoryBlock state;
    ProjectState saved;
    {
        BassSynthProcessor p;
        p.session.setPattern (6, basssynth::randomPattern (9, 11, -3));
        p.session.sequencer.setCurrentPattern (6);
        p.session.sequencer.setPatternOn (false);
        for (auto* param : p.getParameters())
            if (! param->isDiscrete())
                param->setValue (0.4f);
        p.session.engine.setWaveform (basssynth::Waveform::square);
        basssynth::MidiMap map;
        map.channel = 4;
        map.accentVelocity = 90;
        map.knobCc = { 20, 21, basssynth::MidiMap::kNoCc, 23 };
        p.session.setMidiMap (map);
        p.editorWidth = 900;
        p.getStateInformation (state);
        saved = p.session.capture();
    }

    BassSynthProcessor p;
    p.setStateInformation (state.getData(), (int) state.getSize());
    const auto restored = p.session.capture();
    CHECK (restored.patterns == saved.patterns && restored.currentPattern == 6);
    CHECK (restored.sound.waveform == basssynth::Waveform::square);
    for (size_t i = 0; i < saved.sound.params.size(); ++i)
        CHECK (near (restored.sound.params[i], saved.sound.params[i], 1e-4 * std::abs (saved.sound.params[i]) + 1e-6));
    CHECK (near (restored.effects.reverbMix, 0.4) && near (restored.volumeDb, saved.volumeDb) && near (restored.swing, 60.0));
    CHECK (! p.session.sequencer.isPatternOn());
    const auto map = p.session.getMidiMap();
    CHECK (map.channel == 4 && map.accentVelocity == 90 && map.knobCc == (std::array<int, 4> { 20, 21, -1, 23 }));
    CHECK (p.editorWidth == 900);

    // Saving again gives the same bytes.
    juce::MemoryBlock again;
    p.getStateInformation (again);
    CHECK (again == state);

    // A project saved from the plugin opens in the app, and the other way round.
    const auto file = juce::File::createTempFile (project::extension);
    CHECK (project::save (restored, file).isEmpty());
    ProjectState opened;
    CHECK (project::load (file, opened).isEmpty() && opened.patterns == restored.patterns);
    file.deleteFile();

    // Rubbish, and states cut short anywhere, must not crash or change anything.
    juce::MemoryBlock rubbish (64, true);
    p.setStateInformation (rubbish.getData(), (int) rubbish.getSize());
    p.setStateInformation (nullptr, 0);
    for (size_t size = 0; size + 2 < state.getSize(); size += state.getSize() / 40 + 1)
        p.setStateInformation (state.getData(), (int) size);
    CHECK (p.session.capture().patterns == saved.patterns);
}

static void testRestoringOnAnotherThread()
{
    // Hosts may do this while the audio runs and the window is open.
    BassSynthProcessor source, p;
    source.session.setPattern (0, drone (5));
    juce::MemoryBlock state;
    source.getStateInformation (state);

    std::atomic<bool> done { false };
    std::thread restorer ([&]
    {
        for (int i = 0; i < 50; ++i)
        {
            p.setStateInformation (state.getData(), (int) state.getSize());
            juce::MemoryBlock saved;
            p.getStateInformation (saved);
        }
        done = true;
    });

    Host host (p);
    host.playing = true;
    while (! done)
    {
        host.run (1);
        p.tellHostAboutEdits();
    }
    restorer.join();
    host.run (20);
    CHECK (host.note() == 41);
}

static void testWindow()
{
    BassSynthProcessor p;
    {
        const std::unique_ptr<juce::AudioProcessorEditor> editor (p.createEditor());
        CHECK (editor->getWidth() == 1100 && editor->getHeight() == 800);
        editor->setSize (880, 640);
    }
    const std::unique_ptr<juce::AudioProcessorEditor> editor (p.createEditor()); // reopened
    CHECK (editor->getWidth() == 880 && editor->getHeight() == 640);
}

int main()
{
    juce::ScopedJuceInitialiser_GUI juceInit;

    testFollowsTransport();
    testKeys();
    testControllers();
    testParameters();
    testTellsHostAboutEdits();
    testSaveAndRestore();
    testRestoringOnAnotherThread();
    testWindow();

    if (failures == 0)
        std::printf ("All plugin tests passed\n");

    return failures == 0 ? 0 : 1;
}
