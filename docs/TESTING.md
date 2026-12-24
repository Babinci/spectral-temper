# Testing Spectral Temper

The shelf sweep plays two peaks and a quiet tone at the far end through low and high shelves. It covers all three filters, Live and Efficient, Stereo, Mid and Side, at 44.1, 48 and 96 kHz. The cut at the peaks must stay within 2 dB from Sharp 0% to 100%, the coral curve must match the measured cut within 1.5 dB and nothing may pass Max cut by more than 0.3 dB. Each quarter of Sharp must do its part of the way from wide to narrow, and at high Sharp more Edge must always mean more cut at the end. A second sweep checks that shelves saved by 1.4 and 1.5 still work as they did.

One command tests the whole plug-in on your own computer, from the sound engine to the picture on the screen:

```sh
tools/gate quick     # before a commit: about a minute, plus the build
tools/gate changed   # daily work: shows which parts your change needs and why, then runs them
tools/gate full      # before every release: adds a real REAPER (about 19 min on 20 threads)
```

`tools/gate full` leaves 3 threads free (or takes the worker count from `PC_SHARE_WORKERS`; `--mode fast|normal|gentle` sets it through `pc-share`), runs the CPU-heavy stages (`twin`, `shell`, `contract`, `sound`, and the unit tests that do not check wall-clock timing) together from one queue at `nice 10`, runs `reaper` and `update` across up to four private REAPER instances (waiting until at least 8 GB of memory is available before each launch), and runs `engine_swap`, `engine_swap_host`, and `update_e2e` alone at the end.

Start a run that must be green when nothing else is running. `reaper` and `update` click like a person does: on a computer that is short of processor time a click comes late and these stages fail although the plug-in is fine.

It ends with one table and one word. **GREEN** means every check passed. **RED** lists what failed and where the pictures are. **PARTIAL** means you left stages out, so it does not count.

## Only what a change can affect

`changed` does not repeat a test when nothing it reads has changed. `full`, `check` and `nightly` always run every part, and a release refuses an attestation with results from an earlier run. This is not a guess from file names. After the build, every slow part gets a fingerprint: a hash of the programs, scripts and data files it is started with, the libraries those load, the gate itself, the compiler, the dependencies, REAPER, the settings and this computer. If an earlier GREEN run here had the same fingerprint, its result is taken over. The plan and the table name every such part with the commit and the time of that run.

- **Runs every time:** the build, the version and text checks, the Windows and macOS compile, the quick unit tests, and all filter tests: the width that is heard, the drawn curve against the sound, Sharpness, Edge and the golden numbers. A new sweep always runs too, until `REUSABLE` in [`tools/gate`](../tools/gate) names it.
- **Runs when in doubt:** a new, renamed or deleted source file, a file no test claims, a changed gate, test helper, compiler or dependency makes everything run.
- **Never taken over:** a result without one passed check, a result older than 7 days, and a test that failed even once with the same inputs.
- **The window and the sound:** the sound sweeps never open the window, so they get a script without `@gfx`. A change of the window cannot reach them. The random lives and REAPER see both.
- **The version number:** the random lives and the sweeps get a script with `0.0.0` in its place. The listed lives, the unit tests, `shell`, `reaper` and `update` get the real number and run for every release.

`tools/gate changed --plan` only shows the choice. `tools/gate changed --fresh` runs everything. When a run fails where an earlier green one had the same fingerprint, the table says FINGERPRINT: either that test is unsteady, or [`tools/reuse.py`](../tools/reuse.py) misses something the test reads.

`tools/gate reads` starts a piece of every part under `strace` and lists each file it opens that its fingerprint lacks. Run it after adding a test or an input. `nightly` does it too.

`tools/gate prove` tests the choice too. With each old bug put back, the part that catches it must be among those that run.

## The idea

Tests that compare with a saved picture break with every design change, and they only look where somebody thought to look. Most of this gate asks a different question:

> Whatever a host and a user do to the plug-in, it must then look and sound exactly like a brand-new one that opens the same project.

So the test lets one instance live through a random life: play, stop, seek, change the sample rate, close and open the window, save and load, drag points, click menus. Then it opens a new instance with the same project, plays both the same material and compares them, every pixel and every sample. Any difference is a bug. The test does not need to know what the plug-in should look like.

The sequence `open run:300 play run:500` checks that the editor keeps repainting when playback starts.

When a life fails, the test removes steps until only the needed ones are left, and prints them.

That question cannot find a filter that has always been wrong. The stage `contract` asks a second one: does every filter do what its controls promise, in the sound? [The filter contract](FILTER-CONTRACT.md) lists the promises.

## What runs

| Stage | What it proves | quick | full | nightly |
|---|---|---|---|---|
| build | It compiles from clean, patched sources | yes | yes | yes |
| release | Version numbers agree and public text passes privacy and author-voice checks | yes | yes | yes |
| portability | Our sources compile for Windows and macOS. The Windows pass hides names that Microsoft’s compiler does not have | yes | yes | yes |
| ctest | The unit tests in `tests/`, and the updater against a fake release server | without the server | all | all |
| twin | Any life ends like a new instance: sound, picture, saved settings and reported delay, for the JSFX and the native engine. Every label has its font, fits its box, stays in the window and is drawn once | 90 lives | 900 | 900 and 12,000 new ones |
| shell | The same for the VST3/CLAP shell around the engine, and all 396 choice names | 45 lives | 300 | 300 and 3,000 new ones |
| contract | Every filter keeps [its promises](FILTER-CONTRACT.md): it cuts without a point, follows Sharpness, stays inside Max cut, draws what you hear, and every control moves the sound. No promise and no check left since the last release without a written reason | the script | with the native engine | with the native engine |
| sound | More than a thousand renders: today’s sound equals the last release, in old projects and in a new copy as it opens, Heron equals the filter it was made from, also in projects from 1.4.0 on and in the bass, native equals JSFX, a Side point leaves the middle alone and the reverse, no clicks while settings change, bells that overlap stay inside Max cut and match the curve, a dragged bell does not click, older projects open with the same sound. | a sample | all | all |
| reaper | The JSFX, VST3 and CLAP side by side in a real REAPER: windows before, during and after playback, mouse, automation, undo (one step for each action), freeze, save and restart, offline renders at three sample rates | no | yes | yes |
| update | The Update button in the released versions, clicked with the mouse in a real REAPER, against a copy of the release page on this computer. It finds the new version or says there is none, refuses a damaged download, replaces the VST3 and the CLAP or switches live, asks for a restart only when one is needed, and an older project keeps its sound. The new version must then find the one after it and never offer a test version, whatever Channel an older version left in the settings | no | yes | yes |
| prove | Every old bug, put back on purpose, is still caught | no | no | yes |

All test signals are synthetic and made by the tests from fixed seeds. The repository holds no recordings.

The test REAPER is separate from yours. It has its own invisible screen, settings folder and home folder, uses no sound device and sees only the plug-ins under test. Your REAPER can stay open.

The test REAPERs work in memory, because a busy disk holds them up so long that mouse moves get lost and starts time out. Without room in memory they use the build folder, and the gate stops right after the build if that disk is busy.

While sound plays, the three editors are compared by the average of twelve pictures, because each one draws at its own moment. The plots must move in those pictures, so a run without sound fails. Labels, handles and the trigger line are also checked one by one. These checks do not see a fault that shows for a moment only, or a curve that moves right but a little late.

## Five control checks in the sound

These measure the output while one copy keeps running, because a fault can hide when every value starts a fresh copy:

`build-gate/tests/e2e/sfs_contract controls tests/e2e/contract.txt build-gate/lab/working.jsfx`

Use `working.native.jsfx` for the native engine. The contract stage runs the script in quick and both in full.

- Heron's Sharpness goes from 0 to 100% and back during playback. The cut must get narrow and wide again.
- Point 32 alone cuts about 18 dB, then 3 dB after its own Max cut is set.
- After a change from 48 to 88.2 kHz, Bypass gives back both channels unchanged, exactly as late as the plug-in reports.
- 25% Mix with +9 dB Output is the exact blend of the dry and the filtered sound. At 0% Mix, Delta still gives what the filter takes away.
- Listen brings up a quiet 2 kHz tone and keeps out a loud tone at 500 Hz.

All five run in Live and Efficient, the last three with every filter. They set the values directly, so they do not check mouse, menus or automation from REAPER.

## Moving a Swallow point

`sfs_drag SCRIPT check` changes Freq, Q, Threshold and both Depths of one Swallow point 24 times each during sound, and compares every change with a copy that keeps the old value. No change may jump by more than -60 dBFS at its first sample. It is part of the contract stage.

`sfs_drag SCRIPT switch` does the same while one of eight points is switched off and on, deleted and added again, and gets another channel and another shape. It is part of the clicks sweep.

## Set up once

You need Linux, the [build dependencies](../.github/workflows/release.yml), [uv](https://docs.astral.sh/uv/), REAPER, Xvfb, `xdotool` and `xwd`. If a tool is not on your `PATH`, name it in `~/.config/sfs-gate.env`:

```sh
SFS_REAPER=/opt/REAPER/reaper
SFS_XVFB=/path/to/Xvfb
SFS_SYSROOT=/path/to/usr      # only if development headers live outside /usr
SFS_RELEASES=/path/to/releases  # older release files, see tests/e2e/update_from.txt
SFS_WORK=/path/to/folder      # only if the test REAPERs should not work in memory (/dev/shm)
```

To make Git refuse a push to main, to `release/<version>` or of a version tag without a green full run of exactly those files:

```sh
tools/gate hook
```

## When something is red

- The table names the check. The full log is `build-gate/lab/gate.log`. Pictures are in `build-gate/lab/failures`, one of the old instance and one of the new one.
- A failed life prints its steps. Run it alone with `build-gate/tests/e2e/sfs_twin once build-gate/lab/working.jsfx build-gate/lab/working.native.jsfx /tmp "open run:300 play run:500"`.
- `tools/gate full --only twin` runs one stage.
- `tools/gate at COMMIT --only twin` runs today’s checks on an older commit. Use it to find when a bug appeared.

## Found a new bug? Make it red first

1. **Write it down as a failing check, before you fix it.**
   - Something went wrong after some steps: add a line to [`regressions.txt`](../tests/e2e/regressions.txt). The steps are plain words, listed at the top of the file.
   - It needs a real host: add a check to [`real_host.py`](../tests/e2e/reaper/real_host.py).
   - A control does nothing, or a filter breaks a promise: add a line to [`contract.txt`](../tests/e2e/contract.txt).
   - It is about sound: add a case to [`cases.h`](../tests/e2e/cases.h), and every sweep will use it.
2. Run the stage and see it fail for the right reason.
3. Fix the bug and see it pass.
4. Add the bug to [`seeded.py`](../tests/e2e/seeded.py): the edit that brings it back and the stage that must notice. Run `tools/gate prove`. From then on, the gate proves that it can still catch this bug.

Ask also why no random life found it. A missing kind of step in `random_life` is worth more than one more fixed case.

## Intended changes

- **The sound changes on purpose.** Add a `changed` line with a limit and a reason to [`baseline.txt`](../tests/e2e/baseline.txt). After the release, move the reference to the new tag and delete the line.
- **A start value changes on purpose.** Add it to `new_starts` in [`sweep.cpp`](../tests/e2e/sweep.cpp). The reference then gets the new value by hand, and everything else in a new copy must still sound the same.
- **A filter cuts differently on purpose.** It needs a line in [`filter-changes.txt`](../gate/filter-changes.txt) and new curves, see [the filters stay as they are](FILTER-CONTRACT.md#the-filters-stay-as-they-are). Without the line the gate and the release refuse.
- **A promise of a filter changes, or a check leaves.** Add a row to [`contract-decisions.txt`](../tests/e2e/contract-decisions.txt) or [`removed.txt`](../tests/e2e/removed.txt). The gate is red without it.
- **The look changes on purpose.** Do nothing. No pictures are stored.
- **A small cosmetic flaw has to wait.** List it in [`known.txt`](../tests/e2e/known.txt). The table counts it under Known, so it stays visible. A rounding difference in the sound can be listed too, for one exact list of steps and only below -200 dBFS.

## Releasing a version

Nobody tags by hand. A release is a commit whose files passed the full gate:

1. Commit the new version: `CMakeLists.txt`, `version.txt`, the `## <version>` section of `CHANGELOG.md` (moved from Unreleased), `docs/RELEASE-NOTES.md` (absolute GitHub URLs only), the JSFX `version:` line and help title, `packaging/setup.iss` and `index.xml`, and run `tools/release --sync-links <version>`.
2. `tools/gate full`. When it is green it writes `gate/attestation.json`: the attested tree, every stage with its checks and failures, the time, the kind of computer and the REAPER version.
3. `tools/release <version>`. It refuses unless the attestation is green for exactly the committed files, the version is higher than the latest tag and the changelog has its section. Then it commits the attestation, rebases on `origin/main` (running the full gate again if the rebase brought in other changes) and pushes to the branch `release/<version>`. With `--dry-run` it stops right before the push.
4. Leave it running. When the release is public, it opens every link to this project in the new `README.md`, `docs/INSTALL.md` and `index.xml`, and then moves main to the released commit. If you stopped it, `tools/release <version> --finish` does this step later.

On GitHub, [`auto-release.yml`](../.github/workflows/auto-release.yml) runs on that branch. It checks the attestation again, runs the unit tests and builds Linux, Windows and macOS. Only when all of that passes does [`publish.py`](../packaging/publish.py) upload the files to a draft, download them again and compare them. Then the draft becomes the public release, with the tag `v<version>`. Any failure leaves no tag and no release, and main keeps the links to the old version, which work. Run the failed jobs again on GitHub, then `tools/release <version> --finish`.

Main moves last and only forward. If it got other commits meanwhile, `tools/release` stops and forces nothing. For a moment the Update button offers the new version while the README names the old one. Both work. `tests/release_test.py` plays all this through against a pretend GitHub.

After a release, add its files to [`update_from.txt`](../tests/e2e/update_from.txt) (`from`), so the next gate starts from it.

A manual run of `auto-release.yml` defaults to a dry run. Clearing `dry_run` on `release/<version>` publishes the release after the checks pass. Finish review before that run or a push to such a branch. A push to main releases nothing. Pushing a `v*` tag by hand still runs `release.yml`, which refuses it without a green attestation.

## What it cannot see

- The real release page. The update stage uses a copy of it on this computer.
- Windows and macOS: the sources compile here, but the plug-ins run only on Linux. GitHub builds the installers, and nobody has tested them in a DAW there.
- Other hosts than REAPER, and real sound cards.
- Whether it sounds good. That needs ears.
- High-DPI OS scaling in real desktop compositors: the headless resize suite verifies VST3 and CLAP pixel parity against JSFX at 760 × 470, 1120 × 680, and 1680 × 1020, while real fractional-DPI monitors still need visual checks.
- CPU load. `tests/benchmark.py` measures it.
