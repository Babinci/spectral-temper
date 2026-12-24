# Spectral Temper v1.6.4

**Swallow points no longer click when you move them, and no longer jump when you switch them.** When you move a point, change its **Q** or shape, or switch it, the old setting fades into the new one in at most 3 ms. **Threshold** and **Depth** glide to their new value.

## What changed

- **Moving a Swallow point.** Drag it, change its **Q**, **Threshold** or **Depth**, or automate them while the song plays.
- **Switching a Swallow point.** Turn it on or off, delete it, or give it another channel or shape.
- **In the CLAP, a filter change in Efficient always takes effect.** With some Lookahead settings the old filter could go on playing, since 1.6.2. CLAP only.
- **Heron needs a little less processor.** Measured on Linux in Live: about 6 percent less in the VST3 and CLAP, about 4 percent less in the REAPER script.
- **Swallow takes more processor while its points move**, because two settings run during the short fade: about 3 percent more with one point, up to 43 percent more with 32 points moving at once. Points that stand still cost about the same.

## Before you update

- **Your projects sound the same**, except in the moments when a Swallow point changes.
- **Restart your DAW once after Update**, before you add another copy of the plug-in. **Update** replaces the whole plug-in this time. Take care with this if you come from 1.4.0: a VST3 copy added before the restart can close REAPER.
- **Coming from 1.6.2 or older?** A new copy starts with **Max cut** at 24 dB instead of 3 dB. Existing projects keep theirs. [What changed in 1.6.3](https://github.com/Babinci/spectral-temper/releases/tag/v1.6.3)
- **Coming from 1.6.1 or older?** Projects that use Heron will sound different, because 1.6.2 repaired that filter. [What changed in 1.6.2](https://github.com/Babinci/spectral-temper/releases/tag/v1.6.2)
- **A VST3 or CLAP project saved here needs 1.6.1 or newer.** 1.5.0 and older open the plug-in with its starting values.
- **The REAPER script updates in ReaPack**, not with the Update button.

## Good to know

**Undo right after a drag.** REAPER needs a moment, up to about a second, to put a drag on its undo list. An undo pressed sooner can go one step too far. This happens in the script, the VST3 and the CLAP, and it did in 1.6.3 too. Wait a second after a drag before you press undo.

**In the bass, Heron can cut much deeper than Max cut.** This happens below about 300 Hz when **Max cut** is high, as it is in a new copy, and the curve does not show it. If the bass gets thin, lower **Max cut** or raise **Low edge** in **Advanced**.

**Canopy can also pass Max cut** when **Sharpness**, or the **Sharp** of a point, is near 100%. With **Link left/right** below 100%, **Threshold** and a Mid or Side point can together cut up to 8.6 dB more than **Max cut** in the bass.

[Choosing a filter](https://github.com/Babinci/spectral-temper/blob/v1.6.4/docs/WHY-THE-FILTERS.md) · [Filter design](https://github.com/Babinci/spectral-temper/blob/v1.6.4/docs/FILTER-DESIGN.md) · [Controls by ear](https://github.com/Babinci/spectral-temper/blob/v1.6.4/docs/GLOSSARY.md) · [Installation](https://github.com/Babinci/spectral-temper/blob/v1.6.4/docs/INSTALL.md)
