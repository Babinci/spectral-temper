# Steepness

Play the line where one vowel jumps out. Put a bell on the harsh note, lower the threshold there and set **Q** so the note sits inside the shaded area. Leave the loop running while you drag **dB/oct** under Q.

Try **6** for a broad transition. At **48** or **96**, listen to the note beside it. Just outside the shaded area that note gets less of the cut. Just inside, the cut can get stronger. On a spectral low or high shelf only the sloping side changes.

**Where it starts.** A bell follows Q. A new low or high shelf starts at **12 dB/oct** and stays there when you change Q. In 1.4.0 a new shelf followed Q too, about 14 dB/oct at Q 0.8. Turn the shelf back into a bell and it follows Q again, unless you set the Steepness yourself. Close the window or switch A / B in between and a 12 counts as the starting value.

Click to type, drag to sweep, hold Shift for fine moves or turn the wheel for half a dB/oct at a time. Right-click, or the small arrow in a wide window, opens a list with 6, 12, 24, 48 and 96. Double-click for **Soft slope**. Both **Soft slope** and **Steep slope** in the point menu follow Q. A manual setting holds its number when Q changes.

| Control | What it changes |
|---|---|
| Q | How far you go from the point before its influence falls to half. |
| Steepness | How quickly that influence falls at the halfway mark. |
| Sharpness | How narrowly the filter responds to peaks in the area. |
| Edge | How much farther a Dynamic Shelf cuts toward the bottom or top while it moves. |

On a Dynamic Shelf use **Slope** for the transition and **Edge** for the extra bend. [Hear what to listen for](EDGE.md)

## Reading the number

A curved point has a different slope at every frequency. The number here describes the local slope of its influence, measured in dB per octave where the point contributes half its threshold offset. For example, a −12 dB offset contributes −6 dB there. The cut you hear also depends on the level, timing and filter.

At Q 0.8 the original Soft and Steep curves read **14.1** and **28.3 dB/oct**. A narrow point following Q can read above 96. The manual range is 6–96 in half-dB steps. Existing projects keep their original curves.

Steepness shapes the threshold and how the point applies its cut. A separate **Listens to** band keeps its own width. To hear the effect, compare the processed sound with bypass at the same loudness.

For automation, the value travels with **Shape & channel** and point Sharpness. Use stepped changes for that combined parameter. Interpolating between packed values can cross other shapes.
