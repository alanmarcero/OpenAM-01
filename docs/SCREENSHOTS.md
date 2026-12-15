# Native OpenAM-01 editor

The editor renders at 2000 x 1020 (1:1 scale) and resizes freely in the host. These captures come directly from `OpenAm01Shot` running the JUCE editor.

![OpenAM-01 factory default panel](screenshots/preview.png)

![OpenAM-01 illuminated panel with arpeggio, hold, poly mode and touched VCF FREQ on the dot-matrix LCD](screenshots/lit.png)

Regenerate the captures from the repository root with `-DOPENAM01_SNAPSHOT=ON`:

```sh
cmake -B build -DCMAKE_BUILD_TYPE=Release -DOPENAM01_SNAPSHOT=ON
cmake --build build --config Release --target OpenAm01Shot --parallel
build/OpenAm01Shot_artefacts/Release/OpenAm01Shot docs/screenshots/preview.png 1 0
build/OpenAm01Shot_artefacts/Release/OpenAm01Shot docs/screenshots/lit.png 1 0 lit
```

## OpenVST Manager preview

OpenVST Manager shows `docs/screenshots/preview.png` from `main`, and the GitHub release body and README hero point at the same file.
