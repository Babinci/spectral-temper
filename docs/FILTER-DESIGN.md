# How Spectral Temper makes a cut

The gold line sets where a frequency starts to trigger gain reduction. A point changes that line locally. For a bell, the detector measures how far a frequency sticks out above its neighbours, so a quiet harsh word can trigger it like a loud one. A shelf measures how loud its side is. **Threshold** compares that with the line, **Knee** eases the start of the cut and **Depth** sets how much of the requested reduction to use. The filter determines where that reduction lands.

## Heron • one curve, wide or narrow

Heron works out one gain curve for the whole spectrum and plays it as a single minimum-phase filter. **Sharpness** sets how wide that curve is around each peak: at 0% a cut is about 1.7 octaves wide at half its depth, at 100% less than a tenth of one. It needs no point. **Threshold** alone is enough.

The filter has a step of about 12 Hz at 48 kHz. That is plenty for a whistle at 3 kHz and coarse for a bass note. Below about 300 Hz a cut can go much deeper than Max cut when Max cut is high, and the coral curve does not show it.

Live and Efficient cut the same. Live adds no delay. Efficient collects a block first, which costs less processor and adds 1,024 samples at 48 kHz.

## Canopy • even out a range

Canopy uses a fixed set of overlapping filters. Nearby bands share the work, so a group of bright notes can come down smoothly together. A narrow trigger can still produce a wider change in tone. For a muddy chorus, start with a broad point in the low mids. Keep Max cut modest and check the bass on quieter phrases. With Sharpness near 100% Canopy can cut deeper than Max cut, and the curve does not show it.

## Swallow • follow a moving note

Swallow tracks small changes in the frequency of a peak. Give it a centre point and set Q above 5. Try 10–12 for a whistle that moves with a sung vowel. If the whistle jumps over a wide interval, a second point can catch the landing.

## Shelves • the whole side, or the peaks on it

A shelf listens to everything on its side of the corner. With Canopy and Swallow it has its own filters, described below. With Heron it is a part of the same curve as everything else, so the main **Sharpness** counts on it too.

- **The broad move.** One shelving filter follows the loudness of the side, or its strongest peak, whichever asks for more. **Steepness** sets how fast it falls at the corner.
- **The peaks.** The shelf looks for up to six peaks on its side and puts a narrow filter on each one. The filters follow a peak that moves. Peaks up to 9 dB below the strongest get the full cut. Weaker ones get less.
- **Sharp** shares the cut between the two. At 0% only the broad move works. At 100% the peaks take over and the sound between them mostly comes back. A very low threshold on a dense track can still pull that sound down.
- **Edge** adds two gentle sections toward 20 Hz or 20 kHz. It uses the room the other two leave under Max cut. If a peak sits right at the end, the peak comes first. [Measurements](EDGE.md)
- **Max cut** limits the total of the three. Two shelves that overlap share the main Max cut. A bell inside a shelf gives way only where both together would pass it.
- A point with **Depth** at 0% protects that area. A shelf with **Sharp** at 0% keeps its curve intact and backs off as a whole near a protected area; at 100% it leaves peaks inside that area alone.
- **Listens to** can narrow what the shelf reacts to, in octaves from the corner. Each shelf can work on Stereo, Mid or Side.
- The coral curve is calculated from the filters that are running, so it shows the cut you hear from a shelf.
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
- **Shelf control step:** the shelf stage runs its control update every `64` samples (matching the `48 kHz` timing tables above and keeping CPU low when several shelves run together).
- **Cross-format null test:** in `tests/e2e/sweep.cpp`, JSFX and native formats null below `−280 dBFS` on quiet signals (`−250 dBFS` on loud signals).

[Listening guide](WHY-THE-FILTERS.md) · [Controls by ear](GLOSSARY.md)
