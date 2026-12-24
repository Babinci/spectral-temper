# Sharp and Edge on a shelf

If a vocal brings up rumble with each loud word, put a **Low shelf** around **80 Hz** and pull it down until the coral curve moves on those words. Start with **3 dB Max cut**. Raise **Edge** if the lowest rumble still comes through. If the bass loses its weight, bring Edge back down.

![Low shelf with the coral curve falling toward 20 Hz](../screenshots/edge-low.png)

For splashy cymbals, try a **High shelf** around **6 kHz** with **2 dB Max cut**. Keep **Sharp** low to bring the whole top down together. If one whistle in there hurts, raise Sharp and the shelf goes after the whistle.

![High shelf with the coral curve falling toward 20 kHz](../screenshots/edge-high.png)

## What each control does

| Control | What you hear |
|---|---|
| Sharp 0% | The whole side of the shelf comes down together. |
| Sharp 50% | The peak gets its full cut. The rest of the side gets less, and least far away from the peak. |
| Sharp 100% | Mostly the peaks come down. Sound close to a peak follows it a little and the rest usually stays. With a very low threshold on a dense track the sound between the peaks can come down too. |
| Edge 0% | No extra cut at the end. |
| Edge 100% | Up to 12 dB more at 20 Hz or 20 kHz, and never more than the shelf is already cutting. |
| Max cut | The limit for the broad move, the peaks and Edge together. |

When the broad move already takes the side to Max cut, Edge has nothing to add. When the shelf rests, Edge does nothing.

The closer the corner is to 20 Hz or 20 kHz, the less room Edge has to bend.

## A ringing note at 95 Hz

A low shelf at 150 Hz, a tone at 95 Hz and noise around it. The table shows how much came out.

| Sharp | At the tone | A third of an octave below | At 22 Hz, Edge 0% | At 22 Hz, Edge 50% | At 22 Hz, Edge 100% |
|---:|---:|---:|---:|---:|---:|
| 0% | 4.4 | 4.7 | 4.4 | 6.4 | 8.4 |
| 25% | 6.8 | 2.5 | 2.2 | 4.2 | 6.2 |
| 50% | 9.3 | 0.4 | 0 | 1.9 | 4.0 |
| 75% | 10.1 | 0 | 0 | 1.7 | 3.5 |
| 100% | 10.3 | 0 | 0 | 1.5 | 3.1 |

At 0% the shelf spreads the cut over its whole side. As Sharp goes up, the tone gets more of it and the noise beside it comes back.

The filters are minimum phase, so Live still adds zero samples of delay. They shift phase around the bend. Check the low end in context when you blend in the dry track.

## A whistle on a high shelf

A high shelf at 3 kHz, noise and a tone at 4.7 kHz:

| Sharp | At the tone | Noise at 8 kHz |
|---:|---:|---:|
| 0% | 2.9 | 2.9 |
| 25% | 7.4 | 1.5 |
| 50% | 11.9 | 0 |
| 75% | 17.5 | 0 |
| 100% | 17.3 | 0 |

All values in dB, both tables. 48 kHz, Heron, Live, 12 dB/oct, Threshold +20 dB, point −16 dB, Depth 50%, main Sharpness 33%, Knee 6 dB, 18 dB Max cut, 100% wet.

## Processor load

A shelf that reacts takes some processing. On my Linux PC (Core i5-13600KF) the whole VST3 used about **2.4%** of one core with one shelf and **3.6%** with six. One bell took 0.8% and six bells 1.4%. That is the average of five renders of a one-minute mix in REAPER, with the window closed.

[How the filters work](FILTER-DESIGN.md) · [Back to Spectral Temper](../README.md)
