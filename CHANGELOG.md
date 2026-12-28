# Spectral Temper

## 1.6.0

**Shelves react on their own.** Add a low or high shelf, pull it down and it cuts when the sound on its side gets loud. The gold line, the coral curve and the sound now show and do the same thing. The dot of a shelf has its full weight. **Q** sets how far the flat side reaches past the dot. **Steepness** sets how fast the line comes back. **Sharp** goes from the whole side at 0% to only the peaks at 100%. **Edge** adds cut at the very end and stays inside Max cut.

**Point threshold goes down to -60 dB.** The graph makes room when a point goes that low.

**Several points keep their proportions.** When you change Freq, Threshold, Q or Steepness of a selection, all points stop when the first one reaches its limit. If other points move the line at a dot, the dot shows both numbers while you drag it or point at it.

**Good to know.** Heron and Swallow cut only at points. Without a point they leave the sound alone, apart from Tilt. Their **Sharpness** narrows the coral curve and changes the depth, while the cut you hear keeps nearly the same width. Q sets that width. Canopy cuts without points too and follows Sharpness in the sound.

Existing projects sound the same until you change a shelf. A VST3 or CLAP project saved with this version needs this version: an older one opens the plug-in with its starting values. Adding a copy after **Update** and before a restart no longer closes the host. Delete and the arrow keys now also reach the selected point in the VST3 and CLAP. [Release notes](docs/RELEASE-NOTES.md)

## 1.5.0

**A tidier window.** Filter sits beside Efficient and Live. Steepness is under Q. Edge appears when you pick a shelf, and **Dyn** turns that shelf into a Dynamic Shelf and back. A new low or high shelf starts gentler, at 12 dB/oct instead of following Q. Existing projects sound the same. [Release notes](docs/RELEASE-NOTES.md)

## 1.4.0

**Steepness** brings the slope of each bell and spectral shelf to the point strip. Drag from 6 to 96 dB/oct or keep the original Q-linked response.

**Edge** adds a deeper bend to a Dynamic low or high shelf. Click through Off, Medium and Steep. The gold curve and end reading show the extra cut. [Release notes](docs/RELEASE-NOTES.md)
