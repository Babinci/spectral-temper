# Controls by ear

## Reading the graph

| Control | What to listen for |
| --- | --- |
| Threshold | The gold line. Lower it until the notes you want to control start crossing it. |
| Gain reduction | Coral shows how much comes out at each frequency. The cut meter holds the deepest cut briefly. |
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
| Dyn | Turns the selected low or high shelf into a Dynamic Shelf, and back. Sharp, Steepness and Edge come back, unless you closed the window, switched A / B or used Undo in between. |
| Edge | Extra cut toward 20 Hz or 20 kHz as a Dynamic Shelf moves. Off, 50% (Medium) or 100% (Steep). |
| Slope | How gradually a Dynamic Shelf reaches its full reduction. |
| Listens to | How much of the spectrum triggers the point, measured in octaves. Right-click the point, or Alt+wheel on it. A blue dot beside Q means it has its own width. |
| Sharp | Local adjustment around the main Sharpness setting for spectral points. |
| Depth | How much of the requested cut to use here. |
| Max cut | Limits the main cut. Edge can add up to 6 or 12 dB beyond it. |
| Shape | Bell, low shelf or high shelf. Choose a Dynamic Shelf for a single gain move across the range. |
| Stereo, Mid, Side | Affect both channels together, the centre or the difference between left and right. |

## Whole instance

| Control | What it changes |
| --- | --- |
| Filter type | Heron for steady peaks, Canopy for broad changes, Swallow for peaks that move. |
| Sharpness | Softer spreads a cut. Sharper concentrates it around a peak and tightens the shelf transition. |
| Depth | Scales the overall reduction. Zero leaves the signal uncut. |
| Knee | How gradually gain reduction starts above the line. |
| Speed and Timing | Set how quickly a cut builds and recovers. Use a longer release if the tone flutters between notes. |
| Tilt | Restores some of the balance between lows and highs after processing. |
| Live, Efficient and Lookahead | Choose zero added delay or give the detector more time. See [timing](FILTER-DESIGN.md). |
| Mix and Output | Blend dry and processed sound, then match the listening level. |
