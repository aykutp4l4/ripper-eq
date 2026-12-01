![Ripper EQ](assets/ui.png)

# Ripper EQ

Windows 64-bit VST3 EQ plugin built with JUCE and CMake.

## Install

- **VST3:** Copy `Ripper EQ.vst3` to `C:\Program Files\Common Files\VST3` and rescan plugins in your DAW.

## Build

```bash
cmake -B build -A x64
cmake --build build --config Release --parallel
