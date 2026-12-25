# Spectral Temper v1.6.5

**One undo goes back one step, and playback starts without a pause.** This version repairs undo right after an edit and a few rare faults that could stop the sound or close the host.

## What changed

- **Undo right after a drag, in the VST3 and CLAP.** One undo takes back that drag and nothing else, however fast you press it.
- **Undo right after a wheel turn, and in the REAPER script.** An early undo is repaired when the step before it was also made in Spectral Temper.
- **A CLAP on a take has undo steps.** REAPER did not notice its edits there.
- **Undo, Redo and A/B bring back the Filter type.** Before, they left the filter as it was.
- **Playback starts without a pause in the VST3 and CLAP.** Each copy could hold up the sound for about 0.1 s when you pressed play.
- **In the VST3 and CLAP, a damaged sample from another plug-in no longer silences the sound** until you restart playback.
- **A full disk no longer closes the host** during an update or when the CLAP starts for the first time.
- **The Updates window says when an update needs a restart.**
- **On Linux, a click or a wheel turn in the CLAP window no longer waits for the mouse to move.** One wheel turn could also become two undo steps.

## Before you update

- **Your projects sound the same.**
- **Restart your DAW once after Update**, before you add another copy of the plug-in. **Update** replaces the whole plug-in this time. Take care with this if you come from 1.4.0: a VST3 copy added before the restart can close REAPER.
- **Coming from 1.6.3 or older?** Swallow points no longer click or jump when you move or switch them. [What changed in 1.6.4](https://github.com/Babinci/spectral-temper/releases/tag/v1.6.4)
- **Coming from 1.6.2 or older?** A new copy starts with **Max cut** at 24 dB instead of 3 dB. Existing projects keep theirs. [What changed in 1.6.3](https://github.com/Babinci/spectral-temper/releases/tag/v1.6.3)
- **Coming from 1.6.1 or older?** Projects that use Heron will sound different, because 1.6.2 repaired that filter. [What changed in 1.6.2](https://github.com/Babinci/spectral-temper/releases/tag/v1.6.2)
- **A VST3 or CLAP project saved here needs 1.6.1 or newer.** 1.5.0 and older open the plug-in with its starting values.
- **On Linux, the CLAP window of an older version can keep your click on Update** until the mouse moves. Move it a little if nothing happens.
- **The REAPER script updates in ReaPack**, not with the Update button.

## Good to know

**An early undo can still go one step too far.** REAPER lists an edit in the script about half a second after its end, and the same goes for a wheel turn in all three formats. If you undo sooner and the step before was made elsewhere in REAPER, such as moving an item, that step is taken back too. In the VST3 and CLAP this also happens when you turn the wheel right after a click on **A/B** or **Bypass**. Wait about a second.

**In the bass, Heron can cut much deeper than Max cut.** This happens below about 300 Hz when **Max cut** is high, as it is in a new copy, and the curve does not show it. If the bass gets thin, lower **Max cut** or raise **Low edge** in **Advanced**.

**Canopy can also pass Max cut** when **Sharpness**, or the **Sharp** of a point, is near 100%. With **Link left/right** below 100%, **Threshold** and a Mid or Side point can together cut up to 8.6 dB more than **Max cut** in the bass.

[Choosing a filter](https://github.com/Babinci/spectral-temper/blob/v1.6.5/docs/WHY-THE-FILTERS.md) · [Filter design](https://github.com/Babinci/spectral-temper/blob/v1.6.5/docs/FILTER-DESIGN.md) · [Controls by ear](https://github.com/Babinci/spectral-temper/blob/v1.6.5/docs/GLOSSARY.md) · [Installation](https://github.com/Babinci/spectral-temper/blob/v1.6.5/docs/INSTALL.md)
