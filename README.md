# Arkitekt

A bass processing chain by [Loop Cult](https://loopcult.com), driven by eight macros: Harmonics, Drive, Focus, Grit, Scoop, OTT, Heft and Fizz. It also has Mix, Output, an X1 / X2 / X4 intensity switch, and a Phone button that shows what a small phone speaker cannot play.

VST3 (macOS, Windows) and Audio Unit (macOS). macOS 11+ (Apple Silicon and Intel), Windows 10 and newer (x64). Installers and the price are at [loopcult.com/arkitekt](https://loopcult.com/arkitekt/).

* macOS: the installer is signed and notarized by Apple.
* Windows: the installer is not code-signed. SmartScreen may show "Windows protected your PC"; choose **More info -> Run anyway**.

The source is open under the AGPL-3.0. Building it yourself is free; the ready-made, signed installers are what the price pays for.

## Build

Requires CMake 3.22+ and a C++17 compiler (Xcode on macOS, Visual Studio 2022 on Windows). JUCE 8.0.4 is downloaded automatically.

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
