# Arkitekt

A free bass-processing effect plugin by [Loop Cult](https://loopcult.com).
One chain, eight macros: Gain In, Mid/Side EQ, Notch, noise layers, OTT-style multiband
compression, Heft/Punch, Reverb and a Limiter, plus a global Mix, Output and an
X1 / X2 / X4 intensity switch.

Formats: VST3, Audio Unit (macOS), Standalone. macOS 11+ (Apple Silicon and Intel), Windows 10/11 (x64).

## Download

Ready-made installers (macOS `.pkg`, Windows `.exe`) are on the
[Releases](https://github.com/LoopCult/arkitekt/releases) page.

* macOS: signed and notarized by Apple.
* Windows: not code-signed. SmartScreen may show "Windows protected your PC";
  choose **More info -> Run anyway**.

## Build from source

Requires CMake 3.22+ and a C++17 compiler (Xcode on macOS, Visual Studio 2022 on Windows).
JUCE 8.0.4 is downloaded automatically.

```bash
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
```

Offline DSP test of the chain:

```bash
cmake --build build --target ChainTest --config Release
./build/ChainTest_artefacts/Release/ChainTest
```

## License

AGPL-3.0, see [LICENSE](LICENSE) and [NOTICE](NOTICE). The Loop Cult name and logo are not part of the license.
