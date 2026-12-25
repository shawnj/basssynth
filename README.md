# BassSynth

A 303-inspired bass line synthesizer and step sequencer for Apple silicon Macs, as an app and as a VST3 instrument for your DAW. Built with C++20 and [JUCE](https://juce.com).

It is a sibling of [DrumSynth](https://github.com/shawnj/drumsynth) and [Sampler](https://github.com/shawnj/sampler), and keeps their app shell, transport bar, settings, MIDI input, project files and export. The difference is the instrument: one monophonic voice with a resonant filter, driven by a pattern of notes with accent and slide.

BassSynth is an original program. It is not affiliated with or endorsed by any maker of the hardware that inspired it.

![BassSynth playing a 16-step acid line: synth knobs, delay and reverb, the pattern editor with accent and slide rows, and the cutoff lane underneath](docs/screenshot.png)

## Features

- One voice: a saw or square oscillator into a resonant four-pole low-pass filter, swept by a decaying envelope, with an overdrive at the end
- Knobs for **Tune**, **Cutoff**, **Res**, **Env Mod**, **Decay**, **Accent**, **Slide** and **Drive**, plus output **Volume**
- **Accent:** accented steps are louder, and their filter sweep is brighter and snappier. Accents close together build on each other, so a run of accents gets more and more vocal, more so at high resonance.
- **Slide:** a sliding step holds its note into the next step, and the pitch glides there without a new attack
- **Tie:** a tied step starts no note of its own; it carries on the note before it, so ties make longer notes. Ties and slides combine: tie a note over a few steps and slide out of the last one.
- A step sequencer with 8 patterns of up to 32 sixteenth-note steps. Each step has a note (C to the C above), octave up or down, a rest or note, accent, slide and tie. Each pattern has its own length and transpose; swing applies to all of them.
- A **Cutoff lane** under each pattern: one Cutoff value per step, as long as the pattern, that turns the Cutoff knob while the pattern plays (the same travel as CC 74). It is saved with the project and heard in exports.
- **Random** makes up a new line in a minor pentatonic scale; **Copy** and **Paste** move patterns between slots
- MIDI input: keys play the synth directly, with accent above a velocity you choose. Hold one key and press another to slide to it.
- **Delay** (tempo-synced, with Feedback, Tone, Mix and Ping-pong) and **Reverb** (Room, Hall, Plate, Spring or Gated, with Size, Tone and Mix) on the output. Both are off until you turn up their Mix, are saved in projects, and are heard in exports.
- Export the current pattern to WAV or AIFF
- A VST3 instrument plugin that follows your DAW's tempo and transport, with automation of every knob, the effects and the pattern that plays
- MIDI CC control of the Cutoff, Res, Env Mod and Decay knobs, with MIDI learn
- A Settings window for the audio output device, sample rate, buffer size, MIDI input devices, MIDI channel, accent velocity and knob CCs

### How the voice works

| Part | What it does |
| --- | --- |
| Oscillator | Band-limited saw or square (polyBLEP), so high notes do not alias |
| Filter | Four one-pole low-pass stages with feedback from the last stage (zero-delay feedback), softly saturated at the input. **Res** goes almost to self-oscillation. Like the original circuit, high resonance thins the low end. |
| Filter envelope | Starts at full on every new note and decays over **Decay**. **Env Mod** sets how many octaves (up to 4.5) it opens the filter above **Cutoff**. Accented notes always decay in about 200 ms. |
| Accent | Adds up to double the level and an extra sweep of the filter (up to 1.5 octaves, more with resonance) that charges on each accent and drains slowly |
| Amplifier | Fast attack, holds while the gate is open, and fades in a few milliseconds when it closes. A note's gate is open for half a step unless it slides. |
| Slide | The pitch glides to the new note over **Slide** (10 to 300 ms) without restarting either envelope |
| Tie | Keeps the gate open through the tied step, so the note and both envelopes carry on as one long note |
| Drive | A soft-clipping overdrive after the amplifier |
| Delay | Stereo echoes at a note length (1/32 to 1/2, with dotted and triplet values) that follows the BPM. Each echo passes a low-pass set by **Tone**, so repeats get darker. **Ping-pong** bounces them left and right. |
| Reverb | A Freeverb-style reverb after the delay, so the echoes sit in the same space. The types and sound match DrumSynth's reverb. As **Mix** goes up the dry sound dips a little, so full Mix stays about as loud as the dry bass. While either effect is on, a soft ceiling bends any peaks over 0 dBFS instead of clipping them. |
| Volume | The output level, after the effects |

### Status

| Version | Scope | State |
| --- | --- | --- |
| v0.1 | App shell from DrumSynth, bass voice, pattern sequencer with accent, slide and tie, 8 patterns, MIDI, projects, export, CI | Done |
| v0.2 | MIDI CC knob control with MIDI learn, delay and reverb, cutoff automation lane | Done |
| v0.3 | VST3 plugin | Done |

Ideas for later versions:

- Pattern chaining (play 1, 1, 2, 3 in a row), and cueing the next pattern to start at the end of the current one
- Triplet steps
- Pattern transpose from a MIDI keyboard while the pattern plays
- MIDI clock sync, and MIDI output so the sequencer can play other synths

## Using it

- **Make a sound:** choose **Saw** or **Square** and turn the knobs. Hover over a knob to see its value; double-click it to go back to the default. **Reset** sets every knob back. Hold **Preview** to hear the pattern's root note.
- **Write a line:** click a cell in the keyboard rows to set that step's note (the step turns on), click the lit cell again to make the step a rest, or drag to draw. The rows underneath switch a step's octave **Up** or **Down**, **Accent**, **Slide** and **Tie**. A tied step shows as the note before it stretched across that step; drawing a note on it, or clicking the stretch, takes the tie off. While the pattern is stopped, clicking a note plays it.
- **Play:** press **Play** or Space. Change the BPM at any time. **Steps** sets the pattern length (1 to 32), **Transpose** moves the whole pattern up or down, and **Swing** delays every second step (50% is straight, 66% a triplet feel). With swing, each note keeps half of its swung step, so the first note of a pair is long and the second short.
- **Cutoff lane:** the bars under the step switches set the Cutoff for each step. Click or drag to draw them (bottom is the knob's lowest setting, top its highest, the same range CC 74 sweeps); right-click, Ctrl-click or Alt-drag to empty a step. An empty step holds the value before it, wrapping round from the end of the pattern, so every pass sounds the same; empty steps show that held value as a faint bar. While the pattern plays, the lane is in charge of the cutoff: the Cutoff knob follows it on screen in the lane's yellow, and a CC 74 move or a drag of the knob sets the knob's own value, which is heard again when you stop or switch to a pattern with an empty lane. The small **Smooth** knob under the lane's label sets how the cutoff moves between steps: at 0% it glides to each new value over about 10 ms, like a knob move; turned up, it sweeps there in a straight line over that share of the step, so at 100% the cutoff moves continuously from one bar to the next. Each pattern has its own Smooth, saved with it and heard in exports. **Clear** empties the lane with the rest of the pattern; **Random** keeps it.
- **Patterns:** the buttons 1 to 8 switch patterns, at once, even while playing. Patterns with notes in them have brighter numbers. **Clear** turns every step into a rest, **Random** makes up a new line, and **Copy** and **Paste** copy a pattern to another slot.
- **MIDI:** play the synth from a keyboard or controller. In Settings, choose the channel (or Any) and the velocity at which a key plays accented (100 by default).
- **Knob controllers:** turn Cutoff, Res, Env Mod and Decay from a MIDI controller. By default they follow CC 74, CC 71, CC 12 and CC 75 on the MIDI channel above. In Settings, under Knob controllers, pick another CC for a knob, or press Learn and move a control on your controller. The knobs on screen follow, and the moves are saved with the project like any knob change.
- **Projects:** use **Project** > New, Open, Save or Save As, or press Cmd+N, Cmd+O, Cmd+S or Cmd+Shift+S. A project is a single `Name.basssynth` file (by default in `~/Music/BassSynth/Projects`). It saves the sound, effects, volume, all 8 patterns, which one is selected, swing and BPM. The last project reopens when you start the app. You can also drop a `.basssynth` file onto the window.
- **Effects:** turn up **Mix** under Delay or Reverb to hear it. Pick the delay **Time** as a note length; it follows the BPM. Hover over a knob to see its value; double-click it for its default.
- **Export:** click **Export** to render the current pattern (one cycle, or a set number of bars) to WAV or AIFF. The cutoff lane plays in the export just as it does live, and the file starts with the filter where the lane leaves it at the end of the pattern, so the first pass sounds like every repeat. One cycle loops seamlessly, though with delay or reverb on the file starts dry, without the tail of the cycle before it.

## Using the plugin

![The BassSynth plugin playing a pattern, with Pattern on and the tempo from the DAW at the top right](docs/plugin-screenshot.png)

The plugin has the same synth, effects and patterns as the app. Add it to a MIDI or instrument track. These things differ:

- **Transport:** the pattern follows your DAW's play position, loop and tempo, so there is no Play or BPM. Step 1 lines up with the start of the song. A slide on the last step glides over the seam of a loop.
- **Starting point:** a new plugin has empty patterns, so it stays silent next to your MIDI clips until you draw a line or press **Random**.
- **MIDI notes and the pattern:** the synth has one voice. While a MIDI note is held it has the voice to itself, and the pattern comes back when the note ends. Turn **Pattern on** off to play from MIDI only. As in the app, overlapping notes slide and hard notes are accented.
- **Automation:** every knob, the waveform, all delay and reverb controls, **Swing**, **Pattern** (which of the 8 plays) and **Pattern On** appear in your DAW. Automate **Pattern** to arrange a song from the 8 slots. In Ableton Live, click **Configure** on the device and move a knob to add it. While a pattern's cutoff lane plays, it overrides Cutoff automation.
- **Settings:** the MIDI channel, accent velocity and knob CCs belong to each copy of the plugin.
- **Saving:** everything is saved inside your DAW project. **Project** still opens and saves `.basssynth` files, to swap work with the app.
- **Window size:** drag the bottom right corner.

## Install a build

Every merged pull request publishes a new GitHub Release with the DMG attached, so the easiest way to get the latest build is the **Releases** page of this repository: open the newest release and download `BassSynth-<version>.dmg`.

Pull requests that are still open also build a DMG. To get one, open the run under **Actions** and download the **BassSynth-macOS** artifact. GitHub delivers it as a zip file; unzip it to get the DMG.

The DMG holds the app, the plugin and a short install guide.

### The app

The app is not signed with an Apple Developer ID, so macOS blocks it the first time you open it. After you drag it to Applications, use either of these to open it:

- In Terminal, run `xattr -dr com.apple.quarantine /Applications/BassSynth.app` once. This also fixes an "app is damaged" message.
- Or try to open the app once, then go to **System Settings > Privacy & Security** and click **Open Anyway** next to the message about BassSynth.

### The VST3 plugin

1. Quit your DAW, then drag `BassSynth.vst3` from the DMG into `~/Library/Audio/Plug-Ins/VST3`. In Finder, press Cmd+Shift+G to go there. If the folder does not exist, create it.
2. The plugin is not signed either, and **Open Anyway** is not reliable for plugins. In Terminal, run `xattr -dr com.apple.quarantine ~/Library/Audio/Plug-Ins/VST3/BassSynth.vst3`. Do this again after each update.
3. Open your DAW and rescan its plugins. In Ableton Live, turn on **Use VST3 Plug-In System Folders** under **Plug-Ins** in Live's settings.

The plugin needs a DAW that supports VST3 and runs natively on Apple silicon, not under Rosetta. Logic Pro and GarageBand do not support VST3.

### Releases and version numbers

Each merge to `main` gets the next tag in the form `vMAJOR.MINOR.N`:

- `MAJOR.MINOR` comes from `project(BassSynth VERSION ...)` in `CMakeLists.txt` (currently `0.3`).
- `N` counts up by one with every merge: `v0.3.0`, `v0.3.1`, `v0.3.2`, and so on.
- To start a new series, change the version in `CMakeLists.txt` (for example to `0.4.0`). The next merge is then released as `v0.4.0`.
- The version of the app and the plugin (in Finder's Get Info) is set to the same number when CI builds it, so you never edit the version by hand for each pull request. Local builds show the version from `CMakeLists.txt`.

The release notes list the pull requests merged since the previous release. You can still release by hand by pushing a tag (for example `git tag v1.0.0 && git push --tags`); that release uses your tag as is.

## Build from source

You need macOS 13 or later on Apple silicon, Xcode 15 or later (or the Command Line Tools), and CMake 3.25 or later (`brew install cmake`).

```sh
git clone https://github.com/shawnj/basssynth.git ~/repos/basssynth
cd ~/repos/basssynth

# Command-line build. The first configure downloads JUCE (about 1 minute).
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release -j
open build/BassSynth_artefacts/Release/BassSynth.app
# The plugin is build/BassSynthPlugin_artefacts/Release/VST3/BassSynth.vst3

# Run the unit tests
ctest --test-dir build --output-on-failure
```

To debug in Xcode, generate an Xcode project instead:

```sh
cmake -S . -B build-xcode -G Xcode
open build-xcode/BassSynth.xcodeproj
```

To use a local JUCE checkout instead of downloading one, add `-DJUCE_SOURCE_DIR=/path/to/JUCE` when you configure.

The engine core has no JUCE dependency, so its tests also build on their own: `cmake -S . -B build-core -DBASSSYNTH_BUILD_APP=OFF && cmake --build build-core && ctest --test-dir build-core`.

## Project layout

```text
src/core/     Engine code with no JUCE dependency, unit tested: the bass voice (BassVoice.h),
              patterns, the sequencer, timing, MIDI settings, volume, delay and reverb (Effects.h), export lengths
src/engine/   SynthEngine (the voice on the audio thread, with live MIDI notes) and the pattern exporter
src/session/  One synth instance's state and playback, with no UI (the window shows and edits it)
src/plugin/   VST3 plugin: the processor, its automation parameters and its window
src/project/  Project save/load (.basssynth files)
src/ui/       The window shared by the app and the plugin (SynthView): transport bar, synth panel, effects panel, pattern editor, Settings and Export windows
src/          App entry point, main window, persistent settings
tests/        Unit tests for src/core, export and engine tests, project save/load tests, and tests of the plugin's processor
assets/icon/  App icon: icon.svg source, icon-1024.png (used by the build), BassSynth.icns
docs/         The README screenshots and the install guide in the DMG
tools/        make_icon.py regenerates the icon PNG and .icns from icon.svg
.github/      CI: build, test, validate the plugin and package a DMG on macos-15; release it on merge
```

## Contributing

Bug reports and ideas are welcome as GitHub issues. Pull requests are welcome too; please keep each one to a single change, and make sure the build and the unit tests pass (`ctest --test-dir build --output-on-failure`). CI builds and tests every pull request on macOS. Workflows from first-time contributors run only after the maintainer approves them.

By contributing, you agree that your contribution is licensed under the same license as the project (AGPLv3).

## Security

Please report security problems privately, not in a public issue. See [SECURITY.md](SECURITY.md).

## License

Copyright (C) 2026 the BassSynth contributors.

BassSynth is free software: you can redistribute it and modify it under the terms of the GNU Affero General Public License, version 3, as published by the Free Software Foundation. It comes with no warranty. See [LICENSE](LICENSE) for the full text.

### Why AGPLv3

BassSynth is built on [JUCE](https://juce.com), which it downloads at configure time. JUCE is offered under the AGPLv3 or a paid commercial license. This project uses JUCE under the AGPLv3, so BassSynth as a whole is licensed under the AGPLv3 too. If you fork it, your fork must stay under the AGPLv3 (and publish its source) unless you buy a JUCE commercial license and relicense your own code.

### Third-party code

- [JUCE](https://github.com/juce-framework/JUCE), AGPLv3 or commercial, fetched by CMake and not stored in this repository
- Steinberg's VST 3 SDK, as included in JUCE, [MIT licensed](https://github.com/steinbergmedia/vst3sdk/blob/master/LICENSE.txt)
- The delay and reverb in `src/core/Effects.h` follow the public-domain Freeverb design by Jezar at Dreampoint
