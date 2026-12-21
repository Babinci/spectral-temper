# Edge on a Dynamic Shelf

If a vocal brings up a little rumble with each loud word, try a **Dynamic low shelf** around **80 Hz**. Start with **3 dB Max cut**. Pull the point down until the shelf moves on those words. Raise **Edge** to go from **Off** to **50%** (Medium). Listen for a cleaner bottom end with the same weight in the voice. If the bass loses its fundamentals, go back to Off.

![Dynamic low shelf with the gold curve falling toward 20 Hz](../screenshots/edge-low.png)

For splashy cymbals, start with a **Dynamic high shelf** around **6 kHz**, **2 dB Max cut** and Edge at **50%**. Check the air above the vocal in the whole mix. Use **100%** (Steep) if the very top still pokes through. If a single frequency hurts, use a bell there instead.

![Dynamic high shelf with the gold curve falling toward 20 kHz](../screenshots/edge-high.png)

## How far does it go?

**Max cut** limits the main shelf. Edge can go beyond both the point and global Max cut. It follows the amount the shelf is actually cutting. When the shelf rests, Edge adds nothing.

| Edge | Extra at the far end | If the shelf is cutting 4 dB |
|---|---|---|
| Off | None | 4 dB total |
| 50% (Medium) | Up to half as much again, capped at 6 dB extra | Up to 6 dB total |
| 100% (Steep) | Up to the same again, capped at 12 dB extra | Up to 8 dB total |

**Slope** and **Sharpness** set the transition around the corner. **Listens to** sets which frequencies trigger the shelf. Edge changes the far end of the gold curve. The closer the corner is to 20 Hz or 20 kHz, the less room there is to bend. Read the actual end cut next to the main shelf reading. Both describe the wet shelf before Mix. At a partial Mix, phase also affects what you hear.

## An example at 50 Hz

With a 50 Hz tone driving an 80 Hz low shelf, a quiet 20 Hz tone came down an extra 5.23 dB at 100%. The change at 50 Hz was 0.03 dB.

| Edge | Cut at 20 Hz | At 50 Hz | At 80 Hz | At 120 Hz |
|---|---:|---:|---:|---:|
| Off | 5.70 | 4.42 | 3.00 | 1.75 |
| 50% (Medium) | 8.00 | 4.43 | 3.00 | 1.75 |
| 100% (Steep) | 10.93 | 4.45 | 3.00 | 1.75 |

All values in dB. Spectral Temper 1.4.0, 48 kHz, Live, stereo, 100% wet, 6 dB Max cut, Slope 4, Sharpness 33%, 12 ms attack and 70 ms release. A steady 50 Hz tone on the left held the shelf at its limit. Quiet tones on the right measured its response over the last second of three. A regular spectral shelf can give a different result because each frequency reacts separately.

Edge uses two minimum-phase shelf sections. They share the original gain movement, so Live still adds zero samples of delay. Like other minimum-phase filters, they shift phase around the bend. Check the low end in context when you blend in the dry track.

[How the filters work](FILTER-DESIGN.md) · [Back to Spectral Temper](../README.md)
