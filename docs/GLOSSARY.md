# Controls by ear

## Reading the graph

| Control | What to listen for |
| --- | --- |
| Threshold | The gold line. Lower it until the notes you want to control start crossing it. |
| Gain reduction | Coral shows the calculated cut at each frequency. On a shelf it matches what you hear. With Heron and Swallow the sound is cut only at your points, so check with Delta. The cut meter holds the deepest cut briefly. |
| Held peaks | Spots that stay high across several words or notes. Drag a peak to make a point. |
| Steepness | How quickly a point loses influence at the sides. Read it in dB/oct under Q. A bell follows Q. A new shelf starts at 12 dB/oct. |
| View slope | Tilts the drawing. The sound stays the same. |
| Listen | Solo the input around a point. Click to latch, or hold and drag to sweep. |
| Delta | Hear the difference between the input and the processed sound. Return to the mix for the final call. |

## Selected point

| Control | What it changes |
| --- | --- |
| Freq | Centre of a bell or corner of a shelf. |
| Thresh | Offset from the main Threshold. Drag down for more action here. |
| Q | How narrow the point is. Turn the wheel over the point. |
| Edge | Extra cut toward 20 Hz on a low shelf or 20 kHz on a high shelf while it works. It stays inside Max cut. Starts at 50%. |
| Listens to | How much of the spectrum triggers the point, measured in octaves. Right-click the point, or Alt+wheel on it. A blue dot beside Q means it has its own width. |
| Sharp | On a bell, a local adjustment around the main Sharpness. On a shelf, 0% moves the whole side together and 100% cuts only its peaks. |
| Depth | How much of the requested cut to use here. |
| Max cut | The deepest cut this point aims for. Canopy can go a few dB past it on a steady tone. On a shelf it covers the broad move, the peaks and Edge together. |
| Shape | Bell, low shelf or high shelf. |
| Stereo, Mid, Side | Affect both channels together, the centre or the difference between left and right. |

## Whole instance

| Control | What it changes |
| --- | --- |
| Filter type | Heron for steady peaks, Canopy for broad changes, Swallow for peaks that move. Heron and Swallow cut only at points. |
| Sharpness | In Canopy, softer spreads a cut and sharper concentrates it around a peak. In Heron and Swallow it narrows the coral curve and changes the depth. The cut you hear keeps nearly the same width, which you set with Q. |
| Depth | Scales the overall reduction. Zero leaves the signal uncut. |
| Knee | How gradually gain reduction starts above the line. |
| Speed and Timing | Set how quickly a cut builds and recovers. Use a longer release if the tone flutters between notes. |
| Tilt | Restores some of the balance between lows and highs after processing. |
| Live, Efficient and Lookahead | Choose zero added delay or give the detector more time. See [timing](FILTER-DESIGN.md). |
| Mix and Output | Blend dry and processed sound, then match the listening level. |
