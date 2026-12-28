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

A saved JSFX project stores Filter type in slot 251. Native plug-ins expose 32 additional Max cut values before Filter type in slot 283, the 32 Edge values after it, the 32 values of Threshold below -36 dB in slots 316 to 347 and Lift in slots 348 to 385. The JSFX has the first five Lift settings in slots 252 to 256. It keeps Edge, Threshold below -36 dB, the Lift points and the other Lift settings in its saved state, because REAPER allows 256 sliders. The upgrade test maps that control, restores while stopped, then compares delay and audio during playback. See [Testing](../docs/TESTING.md) for the full gate.
