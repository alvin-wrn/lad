# Light Audio Driver (LAD)

**Lightweight by design. Flexible by nature.**

![Platform](https://img.shields.io/badge/Platform-Windows-555555?style=flat-square)
![ASIO](https://img.shields.io/badge/ASIO-x86%20%7C%20x64-BD0A58?style=flat-square)
![Language](https://img.shields.io/badge/Language-Pure%20C99-00599C?style=flat-square)
![Dependencies](https://img.shields.io/badge/External%20Dependencies-Zero-2EA043?style=flat-square)
![License](https://img.shields.io/badge/License-MIT-2EA043?style=flat-square)
![Price](https://img.shields.io/badge/Price-Free-BD0A58?style=flat-square)

Light Audio Driver (LAD) is a free, ultra-lightweight ASIO driver for Windows, written entirely in pure C99.

It combines a native WASAPI audio engine, flexible node-based audio routing, and a custom real-time pitch-shifting algorithm into a single minimal application.

Designed for musicians, producers, and audio enthusiasts who want greater control over their audio without unnecessary complexity or resource consumption.

**Your audio. Your routing. Your rules.**

![Light Audio Driver Interface](docs/screenshot-app.png)

## Features

### Lightweight by design

- Written entirely in pure C99.
- No external runtime dependencies.
- Native Windows graphical interface.
- Native WASAPI audio processing.
- ASIO support for both 32-bit and 64-bit applications.
- Designed for low resource consumption.
- All-in-one installer and uninstaller.

### Flexible node-based audio routing

LAD replaces rigid audio routing configurations with an interactive visual node editor.

Connect audio sources and destinations freely through virtual cables, distribute signals across multiple destinations, combine multiple signals into a single output, and mute/unmute individual cables without silencing the whole input (`Right-Click Wire -> Mute Wire` or press `M`).

Available node types include:

- Physical audio inputs.
- Physical audio outputs.
- Device and system audio loopbacks.
- ASIO input buses.
- ASIO output buses.

The routing system allows you to build custom monitoring and processing configurations without relying on additional virtual mixers or complicated external setups.

### Real-time pitch shifting

LAD features a custom pitch-shifting engine designed specifically for low-latency instrumental performance.

Unlike conventional window-based pitch-shifting techniques, its DSP engine uses a filterbank-based phase-transformation approach developed through experimentation with musical notes and their octave relationships.

The algorithm is designed to preserve the natural character of the original instrument while minimizing the bubbling, warbling, and other audible artifacts commonly associated with real-time pitch shifting.

Pitch shifting is integrated directly into the audio engine, removing the need for VST plugins or additional host software.

This makes it particularly useful when working with standalone audio applications that do not support external plugins.

### Integrated audio tools

- Real-time pitch shifting.
- Zero-latency input level normalization (`Normalize: ON/OFF` per input/loopback node).
- Signal gain adjustment.
- Dry/Wet mixing for pitch processing.
- Integrated instrument tuning.
- Direct instrument monitoring.
- Audio signal mixing, distribution, and per-wire muting.

## Download

LAD is completely free and requires no subscription or additional software.

[![Download LAD](https://img.shields.io/badge/Download-LAD%20Installer%20(Stable)-BD0A58?style=for-the-badge&logo=windows&logoColor=white)](https://github.com/alvin-wrn/lad/raw/main/bin/lad-setup.exe)

Alternatively, browse the [bin directory](https://github.com/alvin-wrn/lad/tree/main/bin) or the [Releases page](https://github.com/alvin-wrn/lad/releases/latest) to access the latest stable release (`v1.2.0`).

### Development & Beta builds

An experimental **Beta** branch (`feat/midi-quantizer`) is actively in development alongside this stable `main` release. It introduces early work-in-progress implementations of:

- Real-time polyphonic Audio-to-MIDI quantization (`.mid` export via `MIDI REC` + native 32-bit/64-bit Virtual MIDI port `Light Audio Driver MIDI` via `MIDI LIVE`).
- Configurable noise & string-squeak filter (`MIDI Filter`).

> [!NOTE]
> The `feat/midi-quantizer` builds are **early experimental betas** and are not recommended for production use yet. The `main` branch and latest stable release (`v1.2.0`) remain the primary production version of LAD.

- **Beta Source Branch:** [`feat/midi-quantizer`](https://github.com/alvin-wrn/lad/tree/feat/midi-quantizer)
- **Beta Pre-release:** [`v2.0.0-beta.1` (Pre-release)](https://github.com/alvin-wrn/lad/releases/tag/v2.0.0-beta.1)

## Installation

1. Download `lad-setup.exe`.
2. Run the installer.
3. Complete the installation process.
4. Open your preferred ASIO-compatible application.
5. Select Light Audio Driver as your ASIO driver.
6. Open LAD's control panel and configure your audio routing.

Both 32-bit and 64-bit ASIO driver implementations are included in the installer.

![Light Audio Driver Installer](docs/screenshot-installer.png)

## Getting started

### Basic instrument processing

A typical guitar processing configuration looks like this:

    Guitar Input
         |
         v
    To App (ASIO)
         |
         v
    Guitar Rig / DAW
         |
         v
    From App (ASIO)
         |
         v
    Headphones / Speakers

This configuration sends your instrument to your audio application and routes the processed signal back to your physical audio output.

### Playing along with backing tracks

LAD allows you to monitor system audio independently from your ASIO application.

    Guitar Input --> ASIO Application --+
                                        |
    System Audio Loopback --------------+
                                        |
                                        v
                                    Headphones

Your backing track can be heard alongside your processed instrument without being sent into the ASIO input bus.

### Clean and processed monitoring

A single input can be routed to multiple destinations simultaneously.

    Guitar Input ---------> ASIO Application --+
         |                                      |
         +--------------------------------------+
                                                |
                                                v
                                            Headphones

This allows you to listen to both the original instrument and the processed signal through the same physical output.

### Guitar-to-bass transformation

Enable the integrated pitch shifter and transpose your guitar down by one octave before sending it to your audio application.

    Guitar Input
         |
         v
    Pitch Shift (-12 semitones)
         |
         v
    ASIO Application
         |
         v
    Audio Output

Because pitch processing occurs inside LAD, your audio application does not need to support VST plugins.

This was one of the original motivations behind the project.

## The DSP engine

The custom pitch-shifting algorithm combines:

- Logarithmically distributed frequency bands.
- Cascaded state-variable filters.
- Subband frequency and amplitude estimation.
- Complex-domain phase transformations.
- Specialized octave transformation paths.
- Incremental phase rotation for general pitch ratios.
- Adaptive smoothing and gain control.
- Optimized mathematical approximations.

The engine processes audio continuously without relying on large FFT analysis windows.

Its primary objective is to deliver natural-sounding pitch transformations with the responsiveness required for real-time musical performance.

### A note on latency

LAD's pitch-shifting engine is designed to minimize algorithmic latency.

Actual end-to-end latency depends on several factors, including:

- ASIO buffer size.
- Sample rate.
- WASAPI buffering.
- Audio hardware.
- Application processing.
- Frequency-dependent filter response.

The ASIO buffer duration should not be interpreted as a measurement of total round-trip latency.

## Suggested use cases

- Real-time guitar and bass processing.
- Virtual guitar-to-bass transformation.
- Alternative instrumental tunings.
- Playing along with backing tracks.
- Parallel clean and processed monitoring.
- Custom audio routing configurations.
- Multiple audio input and output devices.
- Audio production and experimentation.
- Standalone instrument processing applications.

## Building from source

### Requirements

- Windows.
- GCC with support for both x86 and x64 Windows targets.
- Windows resource compiler (`windres`).
- A compatible MinGW-w64 toolchain.

Clone the repository:

    git clone https://github.com/alvin-wrn/lad.git
    cd lad

Run:

    build.bat

The build script compiles:

- The 64-bit ASIO driver.
- The 32-bit ASIO driver.
- The native LAD application.
- The all-in-one installer and uninstaller.

The final installer will be generated at:

    bin/lad-setup.exe

The project uses native Windows system libraries without requiring external application or audio-processing frameworks.

## Project structure

    lad/
    ├── bin/
    │   └── lad-setup.exe
    ├── src/
    │   ├── app/          # Main application
    │   ├── asio/         # ASIO driver implementation
    │   ├── audio/        # WASAPI audio engine
    │   ├── common/       # Configuration and shared state
    │   ├── dsp/          # Digital signal processing
    │   ├── installer/    # Installer and uninstaller
    │   └── ui/           # Native graphical interface
    ├── build.bat
    ├── LICENSE
    └── README.md

## Related projects

### LAD Pitch

The custom pitch-shifting engine originally developed for Light Audio Driver is also available as an independent VST3 plugin.

LAD Pitch brings the same DSP philosophy into a dedicated plugin featuring stereo processing, flexible pitch controls, and native DAW integration.

You can use LAD Pitch independently of Light Audio Driver, with your preferred audio interface and ASIO driver.

[![LAD Pitch](https://img.shields.io/badge/Explore-LAD%20Pitch-BD0A58?style=for-the-badge&logo=github&logoColor=white)](https://github.com/alvin-wrn/lad_pitch)

## Why was LAD created?

LAD originally started as a solution to a personal problem: I wanted to make my guitar sound like a bass while using Guitar Rig 5, without relying on external pitch-shifting plugins or complicated audio configurations.

I wanted something responsive, natural-sounding, lightweight, and flexible enough to adapt to my own needs.

What began as a personal tool gradually evolved into a more capable audio driver that I decided to share with the community.

Although music is no longer something I pursue professionally, it remains something I genuinely enjoy. Developing these tools allows me to combine my passion for music and technology while creating something that may also be useful to others.

## Feedback

Feedback, suggestions, bug reports, and compatibility reports are always welcome.

When reporting an issue, please include the following information whenever possible:

- Windows version.
- Audio application and version.
- Audio input and output devices.
- Sample rate and buffer size.
- Audio routing configuration.
- Description of the issue.

[Report an issue](https://github.com/alvin-wrn/lad/issues)

## License

Light Audio Driver is released under the [MIT License](LICENSE).

## Free for everyone

Light Audio Driver is completely free.

There are no paid features, premium editions, or Patreon-exclusive versions.

If you find this project useful and would like to support its continued development, you can voluntarily support me on Patreon.

Every gesture of support is genuinely appreciated. ♡

[![Support me on Patreon](https://img.shields.io/badge/Support%20me%20on-Patreon-BD0A58?style=for-the-badge&logo=patreon&logoColor=white)](https://www.patreon.com/c/alvin_wrn)

---

**Made out of passion. Shared with everyone. Supported by those who want to.**
