# Spectral Temper

## Unreleased

**The Updates window offers normal releases only.** The Channel list is gone. A choice made there in an older version no longer matters.

**The help for Sharpness and Sharp fits the filter you use.** With Heron and Swallow, Q alone sets the width of a bell.

The sound is the same as in 1.6.1.

## 1.6.1

**Shelves react on their own.** Add a low or high shelf, pull it down and it cuts when the sound on its side gets loud. **Q** sets how far the flat side reaches past the dot, **Steepness** how fast the line comes back. **Sharp** goes from the whole side at 0% to mostly the peaks at 100%. **Edge** adds cut at the very end and stays inside Max cut.

**Bells that overlap share Max cut.** With Heron they never cut deeper than it together, and the red curve draws what you hear. A bell you drag while the song plays no longer clicks.

**Point threshold goes down to -60 dB.** Several selected points keep their proportions when the first one reaches its limit.

**A new copy opens with nothing cut.** It shows three example points under a gold line above the sound, in Carved spectrum. The project remembers the view you choose.

**The window follows your hand.** Sliders and points stay under the mouse at every window size, one move is one undo step, and DELTA, BYPASS and FROZEN stay in sight.

**The Updates window tells you more.** It names the installed and the newest public version, and the Channel list keeps what you choose.

Existing projects sound the same until you change a shelf. A VST3 or CLAP project saved with this version needs this version: an older one opens the plug-in with its starting values. [Release notes](docs/RELEASE-NOTES.md)

## 1.5.0

**A tidier window.** Filter sits beside Efficient and Live. Steepness is under Q. Edge appears when you pick a shelf, and **Dyn** turns that shelf into a Dynamic Shelf and back. A new low or high shelf starts gentler, at 12 dB/oct instead of following Q. Existing projects sound the same. [Release notes](docs/RELEASE-NOTES.md)

## 1.4.0

**Steepness** brings the slope of each bell and spectral shelf to the point strip. Drag from 6 to 96 dB/oct or keep the original Q-linked response.

**Edge** adds a deeper bend to a Dynamic low or high shelf. Click through Off, Medium and Steep. The gold curve and end reading show the extra cut. [Release notes](docs/RELEASE-NOTES.md)
