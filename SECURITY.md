# Security policy

## Supported versions

BassSynth is a small hobby project. Only the latest release, and the `main` branch, get fixes.

| Version | Supported |
| --- | --- |
| Latest release | Yes |
| Older releases | No |

## Reporting a vulnerability

Please do not open a public issue for a security problem.

Report it privately instead: on the repository's **Security** tab, click **Report a vulnerability**. That opens a private advisory that only the maintainer can see.

Please include:

- What the problem is, and what an attacker could do with it
- Steps to reproduce it, such as a crafted `.basssynth` project file or MIDI input
- The BassSynth version (or commit) and macOS version you used

You should hear back within two weeks. Once a fix is released, the advisory is published with credit to you, unless you would rather stay anonymous.

## Scope

BassSynth runs locally and makes no network connections. The most likely problems are in the parts that read outside data:

- Opening a `.basssynth` project file (JSON)
- MIDI input from connected devices
- Settings stored on disk

Problems in JUCE itself should go to the [JUCE project](https://github.com/juce-framework/JUCE/security).

The DMG builds are signed ad hoc, not with an Apple Developer ID, so macOS Gatekeeper warns on first launch. That is expected and is not a vulnerability. Only download builds from this repository's Releases or Actions pages.
