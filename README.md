# Light Audio Driver (LAD)

**Lightweight by design. Flexible by nature.**

Light Audio Driver is a free, ultra-lightweight ASIO driver for Windows, written entirely in pure C with no external dependencies.

Designed for musicians, producers, and audio enthusiasts, LAD combines efficient audio processing, flexible signal routing, and a custom real-time pitch-shifting algorithm into a single, minimal application.

## Key Features

### Lightweight and dependency-free

- Written entirely in pure C.
- No external dependencies.
- Designed for minimal resource consumption.
- Focused on performance and responsiveness.
- Clean, minimalistic user interface.

### Near-zero-latency pitch shifting

LAD features a custom pitch-shifting algorithm designed specifically for real-time audio processing.

Rather than relying on conventional pitch-shifting techniques, its implementation was developed through experimentation with musical notes, their octaves, and extrapolation from the resulting observations.

The goal is to preserve the natural character of an instrument while avoiding the bubbling, warbling, and artificial-sounding artifacts commonly associated with low-latency pitch shifters.

Because pitch shifting is integrated directly into the driver's audio processing, it does not require VST plugins or additional host software.

This makes it possible, for example, to make an electric guitar sound remarkably close to a bass guitar, even when using applications without VST hosting capabilities, such as Guitar Rig 5 in standalone mode.

### Node-based audio routing

Unlike traditional, rigid audio routing configurations, LAD provides an interactive node-based interface that allows users to freely connect audio sources and destinations.

Available routing elements include:

- Audio inputs
- Audio outputs
- System and device loopbacks
- ASIO input buses
- ASIO output buses

Signals can be distributed across multiple destinations, and multiple signals can be routed to the same output.

### Practical use cases

- Listen to backing tracks without sending them into your ASIO application.
- Monitor clean and processed instrument signals simultaneously through the same output.
- Route system audio independently from your instrument processing.
- Apply real-time pitch shifting without relying on VST support.
- Build customized audio monitoring configurations through virtual cabling.

All within a single lightweight driver.

## Why was LAD created?

LAD originally started as a solution to a personal problem: I wanted to use my guitar as a bass through Guitar Rig 5 without relying on external pitch-shifting plugins or complicated audio setups.

What began as a personal tool gradually evolved into a more flexible audio driver that I decided to share with the community.

## Free for everyone

Light Audio Driver is completely free.

There are no paid features, premium editions, or Patreon-exclusive versions.

If you find this project useful and would like to support its continued development, you can voluntarily support me on Patreon.

Support is always appreciated, but never required.

[![Support me on Patreon](https://img.shields.io/badge/Support%20me%20on-Patreon-BD0A58?style=for-the-badge&logo=patreon&logoColor=white)](https://www.patreon.com/c/alvin_wrn)

**Made out of passion. Shared with everyone. Supported by those who want to.**
