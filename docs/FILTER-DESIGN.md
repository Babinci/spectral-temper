# How Spectral Temper makes a cut

The gold line sets the level where a frequency starts to trigger gain reduction. A point changes that line locally. The detector measures the signal against the line, **Knee** eases the start of the cut and **Depth** sets how much of the requested reduction to use. The filter determines where that reduction lands.

Heron and Swallow place one filter on each bell. They read the requested cut at the centre of that point, so without a point they cut nothing. Freq and Q set the width of the cut. **Sharpness** changes the calculated curve and with it the depth at the centre, while the width you hear stays nearly the same. Canopy follows the whole calculated curve, with or without points, so Sharpness changes its width in the sound. The coral curve of a bell shows the calculated cut in all three.

## Heron • separate a steady peak from the surrounding sound

Heron looks at the sound over two time spans to estimate how much of the signal belongs to a sustained frequency. It reduces that part and lets nearby sound through. A narrow point can take a deep bite out of one ringing note with little movement either side. Use Delta to check how much of the note you’re removing.

Live estimates the peak from the sound up to the current sample. Efficient gives the estimate another 3 ms. Both ease off below 300 Hz and stop targeting peaks at 150 Hz. To treat the bass, use Canopy or a low shelf.

## Canopy • even out a range

Canopy uses a fixed set of overlapping filters. Nearby bands share the work, so a group of bright notes can come down smoothly together. A narrow trigger can still produce a wider change in tone. For a muddy chorus, start with a broad point in the low mids. Keep Max cut modest and check the bass on quieter phrases.

## Swallow • follow a moving note

Swallow tracks small changes in the frequency of a peak. Give it a centre point and set Q above 5. Try 10–12 for a whistle that moves with a sung vowel. If the whistle jumps over a wide interval, a second point can catch the landing.

## Shelves • the whole side, or the peaks on it

A shelf listens to everything on its side of the corner. It has its own filters, so it does the same job with Heron, Canopy and Swallow.

- **The broad move.** One shelving filter follows the loudness of the side, or its strongest peak, whichever asks for more. **Steepness** sets how fast it falls at the corner.
- **The peaks.** The shelf looks for up to six peaks on its side and puts a narrow filter on each one. The filters follow a peak that moves. Peaks up to 9 dB below the strongest get the full cut. Weaker ones get less.
- **Sharp** shares the cut between the two. At 0% only the broad move works, at 100% only the peaks.
- **Edge** adds two gentle sections toward 20 Hz or 20 kHz. It uses the room the other two leave under Max cut. If a peak sits right at the end, the peak comes first. [Measurements](EDGE.md)
- **Max cut** limits the total of the three. Two shelves that overlap share the main Max cut. A bell inside a shelf gives way only where both together would pass it.
- **Listens to** can narrow what the shelf reacts to, in octaves from the corner. Each shelf can work on Stereo, Mid or Side.
- The coral curve is calculated from the filters that are running, so it shows the cut you hear from a shelf.
- Max cut limits the gain reduction. It cannot guarantee an output peak level.

Shelves from 1.5.0 and older keep their old sound. Change one in the window and it becomes a shelf like the ones above.

## Delay in samples at 48 kHz

| Filter | Live | Efficient with Lookahead at zero | Efficient with 10 ms Lookahead |
| --- | ---: | ---: | ---: |
| Heron | 0 | 144 | 624 |
| Canopy | 0 | 0 | 480 |
| Swallow | 0 | 0 | 480 |

Shelves add no delay of their own. Live skips Lookahead. In Efficient, set Lookahead from 0 to 40 ms in 0.1 ms steps. Stop and restart playback to apply a pending delay change.

[Listening guide](WHY-THE-FILTERS.md) · [Points and Depth](../DESIGN-depth-soul.md)
