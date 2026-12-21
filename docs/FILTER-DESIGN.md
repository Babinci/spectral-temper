# How Spectral Temper makes a cut

The gold line sets the level where a frequency starts to trigger gain reduction. A point changes that line locally. The detector measures the signal against the line, **Knee** eases the start of the cut and **Depth** sets how much of the requested reduction to use. The filter determines where that reduction lands.

## Heron • separate a steady peak from the surrounding sound

Heron looks at the sound over two time spans to estimate how much of the signal belongs to a sustained frequency. It reduces that part and lets nearby sound through. A narrow point can take a deep bite out of one ringing note with little movement either side. Use Delta to check how much of the note you’re removing.

Live estimates the peak from the sound up to the current sample. Efficient gives the estimate another 3 ms. Both ease off below 300 Hz and stop targeting peaks at 150 Hz. To treat the bass, use Canopy or a Dynamic low shelf.

## Canopy • even out a range

Canopy uses a fixed set of overlapping filters. Nearby bands share the work, so a group of bright notes can come down smoothly together. A narrow trigger can still produce a wider change in tone. For a muddy chorus, start with a broad point in the low mids. Keep Max cut modest and check the bass on quieter phrases.

## Swallow • follow a moving note

Swallow tracks small changes in the frequency of a peak. Give it a centre point and set Q above 5. Try 10–12 for a whistle that moves with a sung vowel. If the whistle jumps over a wide interval, a second point can catch the landing.

## Dynamic Shelf • one gain move across a range

A regular shelf bends the trigger line across a range. Each frequency can react differently. A Dynamic Shelf measures the energy on one side of the corner and drives a single shelving filter with a smoothed gain. All three filter types can work alongside it.

- Add one low and one high shelf within the 32 points. Choosing the same Dynamic Shelf again selects the existing one.
- **Slope** shapes the transition around the corner. **Sharpness** adjusts the overall contour. **Listens to** can restrict the trigger to a band measured in octaves from the corner.
- Each shelf uses the shared timing and Knee. Choose Stereo, Mid or Side per point. Shelf and peak requests share the available reduction in each channel. When the point’s Max cut is off, the Dynamic Shelf starts with a 3 dB range, limited by the global Max cut.
- [Edge](EDGE.md) uses the shelf gain after protection and shared headroom. It adds a bounded cut beyond the main limit. Spectral points use the remaining room after the complete shelf curve, including Edge. On each channel the two shelves together can request at most the global limit plus 12 dB per enabled Steep end or 6 dB per Medium end.
- Use the cut meter and check Delta. Max cut controls requested gain reduction. It cannot guarantee an output peak level.

## Delay in samples at 48 kHz

| Filter | Live | Efficient with Lookahead at zero | Efficient with 10 ms Lookahead |
| --- | ---: | ---: | ---: |
| Heron | 0 | 144 | 624 |
| Canopy | 0 | 0 | 480 |
| Swallow | 0 | 0 | 480 |

Dynamic Shelf adds no delay of its own. Live skips Lookahead. In Efficient, set Lookahead from 0 to 40 ms in 0.1 ms steps. Stop and restart playback to apply a pending delay change.

[Listening guide](WHY-THE-FILTERS.md) · [Points and Depth](../DESIGN-depth-soul.md)
