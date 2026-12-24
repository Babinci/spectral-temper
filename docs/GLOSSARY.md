# Controls by ear

## Reading the graph

| Control | What to listen for |
| --- | --- |
| Threshold | The gold line. Lower it until the notes you want to control start crossing it. |
| Gain reduction | Coral shows how much comes out at each frequency. The cut meter holds the deepest cut briefly. |
| Carved spectrum, Cut curtain | Two ways to draw the cut, in the **View** menu. Carved spectrum colours the part of the sound that comes out. Cut curtain draws the cut as a curve from the top. The project remembers your choice. |
| Held peaks | Spots that stay high across several words or notes. Drag a peak to make a point. |
| Steepness | How quickly a point loses influence at the sides. Read it in dB/oct under Q. New points start at 12 dB/oct and keep it when you change Q. |
| View slope | Tilts the drawing. The sound stays the same. |
| Listen | Solo the input around a point. Click to latch, or hold and drag to sweep. |
| Delta | Hear the difference between the input and the processed sound. Return to the mix for the final call. |

## Selected point

| Control | What it changes |
| --- | --- |
| Freq | Centre of a bell or corner of a shelf. |
| Thresh | Offset from the main Threshold, down to −60 dB. Drag down for more action here. Two bells close together add up, and the dot then shows both numbers, for example `-14.5 dB   with others -27.2 dB`. Between shelves the deepest one wins. |
| Q | How narrow a bell is. On a shelf, how far the flat side reaches past the dot. Turn the wheel over the point. |
| Steep | How quickly the point fades out beside its centre or flat side, in dB/oct. It stays put when you change Q. |
| Edge | Extra cut toward 20 Hz on a low shelf or 20 kHz on a high shelf while it works. It stays inside Max cut. Starts at 50%. |
| Listens to | How much of the spectrum triggers the point, measured in octaves. Right-click the point, or Alt+wheel on it. A blue dot beside Q means it has its own width. |
| Sharp | On a bell, a local adjustment around the main Sharpness. With Canopy it goes from wide and soft to narrow. With Heron it makes the cut wider or narrower than the main Sharpness does. With Swallow, Q alone sets the width: above 50% the point cuts only a peak that sits on it, and below 50% nothing changes unless the main Sharpness is above 50%. On a shelf, 0% moves the whole side together and 100% mostly cuts its peaks. |
| Depth | How much of the requested cut to use here. |
| Max cut | The deepest cut this point can make. On a shelf it covers the broad move, the peaks and Edge together. |
| Shape | Bell, low shelf or high shelf. |
| Stereo, Mid, Side | Affect both channels together, the centre or the difference between left and right. |

## Several points at once

Draw a box around the points, or hold Shift and click them. Freq, Thresh, Q and Steep keep the points in proportion, and all of them stop when the first one reaches its limit. A `--` in the strip means the selected points have different values.

## Whole instance

| Control | What it changes |
| --- | --- |
| Filter type | Heron for steady peaks, Canopy for broad changes, Swallow for peaks that move. |
| Sharpness | Softer spreads a cut. Sharper concentrates it around a peak and tightens the shelf transition. |
| Depth | Scales the overall reduction. Zero leaves the signal uncut. |
| Max cut | Ceiling on the deepest cut across the whole instance (0–24 dB). Starts at 24 dB. With **Link left/right** below 100%, Threshold and a Mid or Side point can each cut this much, so together up to twice as deep. Set high, Heron can cut the bass much deeper, and Canopy can pass it when Sharpness, or the Sharp of a point, is near 100%. The curve shows neither. |
| Knee | How gradually gain reduction starts above the line (0–24 dB). |
| Speed and Timing | Set how quickly a cut builds and recovers (**Attack** and **Release** in **Advanced**). Use a longer release if the tone flutters between notes. |
| Lows slower | **Advanced.** Gives low frequencies more time to settle. |
| Protect attacks | **Advanced.** Holds back the cut slightly on sharp transients. |
| Peaks vs broad | **Advanced.** Shifts emphasis between narrow peaks and wider energy. |
| Tilt | **Advanced.** Restores some of the balance between lows and highs after processing (**Tilt centre** and **Tilt speed** set the pivot and follow speed). |
| Low edge / High edge | **Advanced.** Leave frequencies below or above these limits untouched. |
| Link left/right | **Advanced.** How closely left and right share the same cut. |
| Mid or side | **Advanced.** Weights detection toward the centre or the sides. |
| Key input | **Advanced.** **This track** (internal), **Make room** or **Match** from channels 3–4. |
| Resolution | **Advanced.** **Low**, **Balanced** or **High** analysis resolution. With Canopy and Swallow, Low sounds like High. |
| Live, Efficient and Lookahead | Choose zero added delay (**Live**) or give the detector more time (**Efficient**). **Lookahead** (0–40 ms) is in **Advanced** and applies in Efficient only. See [timing](FILTER-DESIGN.md). |
| Freeze | Snowflake icon in the header. Holds the current graph drawing in place while you inspect it. |
| Bypass | Passes the dry track through without processing. |
| A / B and To B | Compare two settings banks and copy A into B. |
| Updates and Feedback | Download icon beside **?** in the header. Checks GitHub Releases only on click (or optional check on open) and opens a prefilled issue/clipboard preview. |
| Mix and Output | Blend dry and processed sound, then match the listening level to bypass. |
