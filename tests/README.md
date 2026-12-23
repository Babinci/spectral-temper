# Headless regression tests

Run `tools/gate quick` before a commit and `tools/gate full` before a push to main. The full run includes end-to-end checks in an isolated REAPER. See [Testing](../docs/TESTING.md).

Install the Linux dependencies listed in the [workflow](../.github/workflows/release.yml). From the repository root, run

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DSFS_TESTS=ON
cmake --build build --parallel 3
ctest --test-dir build -V
```

The Linux Actions job runs these tests before packaging. The programs synthesize their inputs in memory and use no DAW, audio device, display or private files. A temporary reference render lives in the build tree. No reference code or test fixtures are linked into the distributed plugins.

## Coverage

CTest covers audio processing, editor gestures and redraw, saved settings, the update path, engine switching, the public interface and release checks. The integration suite compares a running instance with a fresh one and checks the rendered audio, Mid and Side routing, clicks, switching and plug-in delay.

Slots 1 to 250 hold the same controls in every format. The rest differs:

| Format | Slots | Control |
| --- | --- | --- |
| JSFX | 251 | Filter type |
| VST3 and CLAP | 251 to 282 | Max cut of each point |
| VST3 and CLAP | 283 | Filter type |
| VST3 and CLAP | 284 to 315 | Edge of each point |
| VST3 and CLAP | 316 to 347 | Threshold below -36 dB of each point |

The JSFX keeps Max cut, Edge and Threshold below -36 dB of the points in its saved state, because REAPER allows 256 sliders. The chosen view, Carved spectrum or Cut curtain, is saved with the project in every format and is not a parameter. The upgrade test maps that control, restores while stopped, then compares delay and audio during playback. See [Testing](../docs/TESTING.md) for the full gate.
