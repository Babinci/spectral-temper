# Spectral Temper

## 1.6.5

**One undo after a drag goes back exactly one step in the VST3 and CLAP.** Until now REAPER needed about half a second to put an edit on its undo list. An undo before that also took back the step before it. The VST3 and CLAP now list the drag when you let go of the mouse, on a track, on a take and in a background project.

**In the REAPER script, and after a wheel turn in all three formats,** an early undo is repaired when the step before it was also made in Spectral Temper. If that step was made elsewhere in REAPER, or was a click on **A/B** or **Bypass** in the VST3 or CLAP, wait about a second before you undo.

**A CLAP on a take now has undo steps at all.** REAPER did not notice its edits there.

**Undo, Redo and A/B bring back the Filter type.** Before, they changed every other setting and left the filter as it was. The other bank keeps its filter in a saved REAPER script project too.

**Playback starts without a pause in the VST3 and CLAP.** Each copy could hold up the sound for about 0.1 s when you pressed play.

**In the VST3 and CLAP, a damaged sample from another plug-in no longer silences the sound** until you restart playback. Samples that are not a number or are above +120 dBFS are replaced by silence.

**A full disk no longer closes the host.** This could happen during an update, and when the CLAP started for the first time. With a full disk or a settings folder it cannot write to, the CLAP now opens, passes the sound through, keeps the settings and says what is wrong.

**Three rare faults with many copies open are gone.** One copy could miss its engine during an update. When two hosts updated at the same moment, one could say that the update failed. A copy deleted at the wrong moment could stay on an internal list.

**The Updates window says what an update does.** Some updates apply at once in every open copy. Others replace the plug-in and need one restart. The window promised that no update needs a restart. After the install it now tells you in plain words what to do.

**On Linux, a click or a wheel turn in the CLAP window no longer waits for the mouse to move.** If it came while the window was drawing, nothing happened until the next movement, and one wheel turn could become two undo steps. The windows of older versions still have this fault, so when you press **Update** there, move the mouse a little afterwards.

**Restart your DAW once after this update.** It replaces the whole plug-in.

**Your projects sound the same.** [Release notes](docs/RELEASE-NOTES.md)

## 1.6.4

**Swallow points move without a click.** Drag a point, change its **Q**, **Threshold** or **Depth**, or automate them while the song plays. A new place or **Q** fades in within 3 ms, **Threshold** and **Depth** glide to their new value. Before, a new place or **Q** was a small jump you could hear as a click.

**Switching a Swallow point is smooth too.** The same short fade covers switching it on or off, deleting it, and changing its channel or shape.

**In the CLAP, a filter change in Efficient always takes effect.** With some Lookahead settings the old filter could go on playing, since 1.6.2. CLAP only. Restart your DAW once after the update to get this repair.

**Heron needs a little less processor.** Measured on Linux in Live: about 6 percent less in the VST3 and CLAP, about 4 percent less in the REAPER script.

**Swallow takes more processor while its points move**, because two settings run during the short fade: about 3 percent more with one point, up to 43 percent more with 32 points moving at once. Points that stand still cost about the same.

**Your projects sound the same**, except in the moments when a Swallow point changes. [Release notes](docs/RELEASE-NOTES.md)

## 1.6.3

**Max cut starts at 24 dB**, the top of its range, instead of 3 dB. A new copy can cut much deeper from the start. Lower **Max cut** when you want less. Double-click on it and the **Init** preset go to 24 dB too.

**Existing projects stay as they are.** They keep their Max cut, also when you never touched it. The other presets have not changed. [Release notes](docs/RELEASE-NOTES.md)

## 1.6.2

**Heron follows Sharpness.** At 0% the sound around a peak comes down with it. At 100% only the peak goes. It also cuts without a point: pull **Threshold** down and it works. Since 1.0 Sharpness in Heron changed how deep it cut, not how wide, and without a point Heron did nothing. That was my mistake.

**Projects that use Heron will sound different**, in every version from 1.0 to 1.6.1. Heron is the default filter, so check them before you render. Expect deeper cuts than in 1.6.1, also in the four Heron presets. If it is too much, raise **Threshold** or lower **Max cut**. Canopy and Swallow sound the same as in 1.6.1.

**In Efficient, Heron now has about 21 ms of delay** at 48 kHz instead of 3 ms. Your DAW lines the track up. Live still adds none.

**The curve for Swallow shows what it really cuts.** Without a point that is nothing.

**With Link left/right below 100%, Threshold and a Mid or Side point can each cut up to Max cut**, so together they can go twice as deep.

**In the bass, Heron can cut much deeper than Max cut.** This happens below about 300 Hz when Max cut is high, and the curve does not show it.

**The Updates window offers normal releases only**, and the Filter menu shows just the names. [Release notes](docs/RELEASE-NOTES.md)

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
