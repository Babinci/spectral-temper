# How Spectral Temper makes a cut

The gold line sets where a frequency starts to trigger gain reduction. A point changes that line locally. For a bell, the detector measures how far a frequency sticks out above its neighbours, so a quiet harsh word can trigger it like a loud one. A shelf uses the same measure across its whole side. **Threshold** compares that with the line, **Knee** eases the start of the cut and **Depth** sets how much of the requested reduction to use. The filter determines where that reduction lands.

## Heron • one curve, wide or narrow

Heron works out one gain curve for the whole spectrum and plays it as a single minimum-phase filter. **Sharpness** sets how wide that curve is around each peak: at 0% a cut at 2 kHz is at least 1.5 octaves wide at half its depth, at 100% at most a fifth of one. At 0% it is also shallower. It needs no point. **Threshold** alone is enough.

The filter has a step of about 12 Hz at 48 kHz. That is plenty for a whistle at 3 kHz and coarse for a bass note. Below about 300 Hz a cut can go much deeper than Max cut when Max cut is high, and the coral curve does not show it.

Live and Efficient cut the same. Live adds no delay. Efficient collects a block first, which costs less processor and adds 1,024 samples at 48 kHz.

## Canopy • even out a range

Canopy uses a fixed set of overlapping filters. Nearby bands share the work, so a group of bright notes can come down smoothly together. A narrow trigger can still produce a wider change in tone. For a muddy chorus, start with a broad point in the low mids. Keep Max cut modest and check the bass on quieter phrases. With Sharpness, or the Sharp of a point, near 100% Canopy can cut deeper than Max cut, and the curve does not show it.

## Swallow • follow a moving note

Swallow tracks small changes in the frequency of a peak. Give it a centre point and set Q above 5. Try 10–12 for a whistle that moves with a sung vowel. If the whistle jumps over a wide interval, a second point can catch the landing.

## Shelves • the whole side, or the peaks on it

A shelf listens to everything on its side of the corner. With Canopy and Swallow it has its own filters. With Heron it is a part of the same curve as everything else, so the main **Sharpness** counts on it too.

- **The broad move.** The shelf adds up what everything on its side asks for and brings the whole side down by one amount, never more than the strongest spot asks for. **Steepness** sets how fast it falls at the corner.
- **The peaks.** Each frequency on the side comes down by its own amount, so what sticks out gets the most.
- **Sharp** blends the two. At 0% only the broad move works. At 100% only the peaks count and the sound between them mostly comes back. A very low threshold on a dense track can still pull that sound down.
- **Edge** adds up to 12 dB toward 20 Hz or 20 kHz, never more than the shelf is already cutting. It uses the room that is left under Max cut. [Measurements](EDGE.md)
- **The filters.** With Canopy and Swallow, 64 fixed minimum-phase filters spread across the spectrum play the result. They don’t move with the notes. Only their depth and width change. With Heron, the shelf is drawn into the one curve.
- **Max cut** limits the broad move, the peaks and Edge together. With Heron the bass can still go deeper, as described above. Two shelves that overlap share the main Max cut. A bell inside a shelf gives way only where both together would pass it.
- A point with **Depth** at 0% protects that area. A shelf with **Sharp** at 0% keeps its curve intact and backs off as a whole near a protected area; at 100% it leaves peaks inside that area alone.
- **Listens to** can narrow what the shelf reacts to, in octaves from the corner. Each shelf can work on Stereo, Mid or Side.
- The coral curve is calculated from the filters that are running, so it shows the cut you hear from a shelf. The exception is again Heron in the bass.
- Max cut limits the gain reduction. It cannot guarantee an output peak level. With **Link left/right** below 100%, Threshold and a Mid or Side point can each cut up to Max cut.

Shelves from 1.5.0 and older keep their old sound. Change one in the window and it becomes a shelf like the ones above.

## Delay in samples at 48 kHz

| Filter | Live | Efficient with Lookahead at zero | Efficient with 10 ms Lookahead |
| --- | ---: | ---: | ---: |
| Heron | 0 | 1,024 | 1,504 |
| Canopy | 0 | 0 | 480 |
| Swallow | 0 | 0 | 480 |

Shelves add no delay of their own. Live skips Lookahead. In Efficient, set Lookahead from 0 to 40 ms in 0.1 ms steps. Stop and restart playback to apply a pending delay change.

## Parameters and control rate

- **REAPER JSFX:** `slider1`–`slider250` are the shared controls and `slider251` is Filter type. REAPER caps JSFX scripts at `256` sliders, so per-point **Max cut**, **Edge** and thresholds below −36 dB are saved with the project without automation envelopes.
- **VST3 and CLAP:** the same `250` shared controls, then `32` per-point Max cut, Filter type, `32` per-point Edge and `32` values for point thresholds below −36 dB. All of them can be automated.
- **Cross-format null test:** in `tests/e2e/sweep.cpp`, JSFX and native formats null below `−280 dBFS` on quiet signals (`−250 dBFS` on loud signals).

[Listening guide](WHY-THE-FILTERS.md) · [Controls by ear](GLOSSARY.md)
