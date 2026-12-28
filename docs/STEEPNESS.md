# Steepness

Play the line where one vowel jumps out. Put a bell on the harsh note, lower the threshold there and set **Q** so the note sits inside the shaded area. Leave the loop running while you drag **dB/oct** under Q.

Try **6** for a broad transition. At **48** or **96**, listen to the note beside it. Just outside the shaded area that note gets less of the cut. Just inside, the cut can get stronger. On a low or high shelf it sets how quickly the cut starts at the corner.

**Where it starts.** A new point starts at **12 dB/oct** and stays there when you change Q. A point from an older project can read **With Q**. It keeps its old curve and follows Q until you set a number.

Click to type, drag to sweep, hold Shift for fine moves or turn the wheel for half a dB/oct at a time. Right-click opens a list with 6, 12, 24, 48 and 96. Double-click for **12**.

| Control | What it changes |
|---|---|
| Q on a bell | How far you go from the point before its influence falls to half. |
| Q on a shelf | How far the flat side reaches past the dot. |
| Steepness | How quickly that influence falls at the halfway mark. |
| Sharpness | How narrowly the detector reads the peaks in the area. Canopy follows it with a wider or narrower cut. Heron and Swallow change the depth and keep nearly the same width. |
| Edge | How much more a shelf cuts toward the bottom or top while it works. |

A shelf with a low Steepness and some **Edge** starts gently and still gets the very end down. [Measured curves](EDGE.md)

## Reading the number

A curved point has a different slope at every frequency. The number here describes the local slope of its influence, measured in dB per octave where the point contributes half its threshold offset. For example, a −12 dB offset contributes −6 dB there. The cut you hear also depends on the level, timing and filter.

The range is 6–96 in half-dB steps. Existing projects keep their original curves.

Steepness shapes the threshold and how the point applies its cut. A separate **Listens to** band keeps its own width. To hear the effect, compare the processed sound with bypass at the same loudness.

For automation, the value travels with **Shape & channel** and point Sharpness. Use stepped changes for that combined parameter. Interpolating between packed values can cross other shapes.
