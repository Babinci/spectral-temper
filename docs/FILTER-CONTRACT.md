# The filter contract

The filters differ in how they cut. They do not differ in what the controls do. This page says what every filter in the **Filter** menu owes the ear, and `tools/gate` measures it on every run.

Between 1.0 and 1.6.1 the gate compared each version with the one before it. A fault that shipped once then counted as correct, and Heron stayed deaf to most of **Sharpness** through every green run. The contract does not ask what the last version did. It asks what you hear.

## What every filter must do

"Heard" is the output against the input, measured on synthetic sounds. "Drawn" is the coral curve in the window. What the detector asks for is never read, because a filter may ignore it.

| | Every filter must | Measured as | Word in `contract.txt` |
|---|---|---|---|
| F1 | cut without any point once the sound passes **Threshold** | at least 90% of the cut it is asked for | `least` |
| F2 | narrow the cut with **Sharpness**, over the whole slider | at least 1.5 octaves wide at 0%, at most 0.2 at 100%, never wider on the way. With a Mid or Side point, at least 1 octave at 0% | `narrows` |
| F3 | cut a peak beside a point as deeply as one on the point | the same 90% | `least` |
| F4 | draw what you hear | within 1.5 dB, at the peak and 1/3 octave to each side | `drawn` |
| F5 | stay inside **Max cut** | at most 0.3 dB over, from 100 Hz to 12 kHz | `limit` |
| F6 | let every control move the sound | a least change in dB between two ends of each control | `moves` |
| F7 | keep its sound from release to release | within 0.1 dB of stored numbers | `cut` |

Heron has one more, `same`: a shelf that puts the line at a level must cut like **Threshold** at that level without a point, within 0.5 dB, on the peak and beside it. In a dense setting with two shelves this holds at Sharpness 0, 50 and 100%. On a single tone it holds at 100%. Towards 0% the shelf may cut deeper, because there the whole side moves together. On the way to 100% the cut beside the peak must shrink, and no step may add more than 0.2 dB (`shrinks`).

**Lookahead** needs delay, and Live adds none. So in Live the promise is the reverse (`still`): the control stores its value and leaves the sound alone.

All of it runs in Live and in Efficient, in the script and in the native engine. The scenes include several points, no point, two shelves, a Mid and a Side point, a new copy as it opens, and 44.1 and 96 kHz.

Heron's numbers in F7 come from the original filter, before the Filter menu existed. Its shelf numbers come from the repaired filter, because the shelf was a part of the fault. Canopy's and Swallow's come from 1.6.1, faults included, so a repair of one of them changes its numbers and needs a decision.

## Known faults

Canopy and Swallow break some of these promises, and did so in 1.6.1. Their sound does not change without a decision, so the gate lists each fault as an exception instead:

- **Canopy** passes **Max cut** by up to 16.3 dB at high Sharpness, its curve can show 5.4 dB less than it cuts, and **Resolution** Low sounds like High on low notes. With **Link left/right** below 100%, **Threshold** and a Mid or Side point can together cut up to 8.6 dB more than **Max cut** in the bass.
- **Swallow** cuts only at a point, less beside it, and **Sharpness** does not narrow the cut. Several controls change nothing there.

Every exception names one line, its measured size and a ceiling 0.1 above it. The gate prints them on every run as KNOWN. A fault that grows is red. A fault that is repaired is red too, until its exception is deleted. Heron has two accepted exceptions, both from the original filter. Below about 300 Hz a cut can go much deeper than Max cut when Max cut is high, and the curve does not show it. The line at 100 Hz misses by 0.8 dB, and other notes and settings miss by far more. The `bass` sweep compares Heron with the original filter at seven notes from 35 to 290 Hz, with Max cut at 3, 18 and 24 dB, with and without a point, so the excess can’t grow. With **Link left/right** below 100%, Threshold and a Mid or Side point add up. The lines for that miss by 18.3 dB at 1 kHz and 28.3 dB at 100 Hz with a Max cut of 18, and by 3.1 dB at 500 Hz and 4.4 dB at 63 Hz with a Max cut of 3.

The run ends with one line per filter, for example `Heron: all promises kept` and `Canopy: 38 known faults`. Live and Efficient count separately. With known faults left, the verdict says so next to GREEN.

## New filters and new controls

The list of filters and the list of controls are read from the plug-in itself. A filter without its own numbers, or a control without a `moves` line, is red on the day it appears.

If a control cannot work in a filter, hide it there or do not ship the filter. A sentence in the help is not a repair.

## The filters stay as they are

A release must not change Heron, Canopy or Swallow by accident. [`filter-reference.txt`](../tests/e2e/filter-reference.txt) holds how each filter cut in 1.6.2: fixed test signals, with and without points, at low, middle and full **Sharpness**, at three **Max cut** values, in Live and Efficient. The gate measures the script and the native engine again. A curve that is more than 0.1 dB off at any place is red. The check sets every control itself, so a new start value changes nothing here.

The stored curves must equal those of the last public version. `tools/release` checks that too, and refuses.

To change a filter on purpose:

1. Add a line to [`filter-changes.txt`](../gate/filter-changes.txt): the version, the filter, the date with the time and the words of the decision in quotes, as in `1.7.0 | Heron | 2027-01-05 14:20 | "..."`. It covers one filter in one version.
2. Measure only that filter again: `tools/filter_lock.py measure build-gate/tests/e2e/sfs_contract build-gate/lab/working.jsfx Heron`.

There is no other switch.

## Changing the contract

- A changed number, a wider tolerance, a removed line and every exception need a row in [`contract-decisions.txt`](../tests/e2e/contract-decisions.txt): the date, the line, what changes and why. The gate compares with the last release tag and is red without the row.
- An exception holds only up to the size it names. It shows as KNOWN and in the count at the end.
- A check that leaves the gate needs a row in [`removed.txt`](../tests/e2e/removed.txt) with what replaces it.

## A steady sound stays the same

A repair of a click or of switching must not change a steady tone, not even inside the tolerances above. So each commit that touches the engine script is played against the commit before it. Every steady scene must stay below -120 dBFS of difference.

A commit that means to change the sound says so with a line in its message:

```
Steady sound: Heron cuts beside a point as deeply as on it
```

Work that is not committed yet is not compared.

## Working with it

```sh
tools/gate quick --only contract    # about a minute: the script, every filter
tools/gate full --only contract     # the native engine too
tools/gate prove --only "Heron does nothing without a point (1.0 to 1.6.1)"
```

To see the numbers behind the F7 lines, for a new filter or an intended change:

```sh
build-gate/tests/e2e/sfs_contract show tests/e2e/contract.txt build-gate/lab/working.jsfx 0/1
```

## What it does not measure

- Whether a filter sounds good. That needs ears.
- Music. The sounds are steady tones, noise, bursts and hits.
- Every pair of controls. Each control moves on its own, in one scene.
- That a control does the right thing. `moves` proves only that it does something. Sharpness, Max cut, Threshold and the curve have their own lines.
