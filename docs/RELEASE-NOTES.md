# Spectral Temper v1.6.1

Shelves now react to the music on their own, bells work together, and the window follows your hand better. This is what is new since 1.5.0.

## Before you update

- **Your projects sound the same.** A shelf from 1.5.0 or earlier keeps its old sound, also when a lane changes its shape. When you change that shelf in the window, it becomes a new one. Undo brings the old one back.
- **There is no way back for a saved project in the VST3 and CLAP.** 1.5.0 and older cannot read a project saved in 1.6.1. They open the plug-in with its starting values. Keep a copy of the project first. The REAPER script keeps its settings both ways.
- **Restart your DAW once after Update**, before you add another copy of the plug-in. If you got 1.5.0 through **Update** from 1.4.0, a copy added before that restart can close the DAW. A new version cannot repair that from outside.
- **The REAPER script updates in ReaPack**, not with the Update button.

## Shelves

**A shelf reacts by itself.** Add a low or high shelf, drag it where you want it and pull it down. It cuts when its side of the spectrum gets loud and lets go when it drops. There is no Dyn button to turn on any more.

**Q and Steepness are two separate things.** Q sets how far the flat side of a shelf reaches past the dot. Steepness sets how fast the line comes back to the main threshold. New points start at 12 dB/oct and keep it when you change Q.

**Sharp works on shelves.** At 0% the whole side comes down together. At 100% it mostly cuts the peaks on its side. The sound between the peaks usually comes back. With a very low threshold on a dense track it can get darker instead.

**Edge is a normal control.** It adds cut at the very bottom of a low shelf or the very top of a high shelf, from 0 to 100%. New shelves start at 50%. In the VST3 and CLAP you can automate it for every point.

**Max cut covers all of it.** The broad move, the peaks and Edge together stay inside the point's Max cut. The coral curve shows the real cut, and you can use as many shelves as you have points.

## Points

**A point can go down to -60 dB.** The graph makes room for it.

**Two close bells no longer dig a hole between them.** With Heron, bells that overlap share **Max cut**, so together they never cut deeper than it. A bell on its own sounds the same. Projects from earlier versions keep the sound they had.

**You can drag a bell while the song plays.** With Heron it glides to its new place without clicks.

**Several points keep their proportions.** Select a few and change Freq, Threshold, Q or Steepness. All of them stop when the first one reaches its limit.

## The window

**A new copy shows you what it can do.** It opens in Carved spectrum with three example points, and the gold line sits above the sound in most music, so nothing is cut. Pull Threshold down and the cut starts gently, at most 3 dB until you raise **Max cut**. The project now remembers whether you use Carved spectrum or Cut curtain. Projects you already have open in Cut curtain, as before.

**Sliders and points follow the mouse.** The knob stays under your hand at every window size, also in a fast drag.

**One move is one undo step.** A slow turn of the wheel and a drag with a rest in the middle are now a single step.

**You can see which state you are in.** DELTA, BYPASS and FROZEN stay in the corner of the graph. Menus tick the active entry. When a point's Max cut is above the main one, its label says MAIN and shows the value that wins.

**Menus and help leave the numbers free.** The point menu opens beside the point. The FILTER menu says what each filter is good at. The help for Sharp now says what it does with the filter you use.

**The Updates window tells you more.** When there is nothing to install, it names your version and the newest public one. The Channel list keeps what you choose. After this update it is set to Stable releases.

## Good to know

A shelf that reacts needs more processor than a bell. On my PC (Core i5-13600KF) the whole VST3 took about 2.4% of one core with one shelf, 3.6% with six, and 0.8% with one bell.

In the REAPER script, Edge, a point's Max cut and thresholds below -36 dB are saved with the project but have no envelope. REAPER allows 256 sliders for each script and nearly all of them are in use.

[Edge](https://github.com/Babinci/spectral-temper/blob/v1.6.1/docs/EDGE.md) · [Steepness](https://github.com/Babinci/spectral-temper/blob/v1.6.1/docs/STEEPNESS.md) · [Controls by ear](https://github.com/Babinci/spectral-temper/blob/v1.6.1/docs/GLOSSARY.md) · [Installation](https://github.com/Babinci/spectral-temper/blob/v1.6.1/docs/INSTALL.md)
