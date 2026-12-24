# Spectral Temper v1.6.3

**Max cut** now starts at 24 dB, the top of its range, instead of 3 dB. Pull **Threshold** or a point down and the cut goes as deep as the sound asks for.

## Before you update

- **A new copy can cut much deeper from the start.** If it takes too much, lower **Max cut** first. I’d try 3–6 dB on a mix and 6–12 dB on a vocal.
- **Existing projects stay as they are.** A project keeps the Max cut it was saved with, also when you never touched it, so one that stood at 3 dB still opens at 3 dB.
- **Restart your DAW once after Update**, before you add another copy of the plug-in. Take care with this if you come from 1.4.0: a VST3 copy added before the restart can close REAPER.
- **Coming from 1.6.1 or older?** Projects that use Heron will sound different, because 1.6.2 repaired that filter. [What changed in 1.6.2](https://github.com/Babinci/spectral-temper/releases/tag/v1.6.2)
- **A VST3 or CLAP project saved here needs 1.6.1 or newer.** 1.5.0 and older open the plug-in with its starting values.
- **The REAPER script updates in ReaPack**, not with the Update button.

## What else follows

Double-click on **Max cut** and the **Init** preset both go to 24 dB. The other presets bring their own Max cut and have not changed. **Max cut** of a single point still starts at Off, so a point follows the main one until you set it.

## Good to know

**In the bass, Heron can cut much deeper than Max cut.** This happens below about 300 Hz when **Max cut** is high, as it now is in a new copy, and the curve does not show it. If the bass gets thin, lower **Max cut** or raise **Low edge** in **Advanced**.

**Canopy can also pass Max cut** when **Sharpness**, or the **Sharp** of a point, is near 100%.

[Choosing a filter](https://github.com/Babinci/spectral-temper/blob/v1.6.3/docs/WHY-THE-FILTERS.md) · [Filter design](https://github.com/Babinci/spectral-temper/blob/v1.6.3/docs/FILTER-DESIGN.md) · [Controls by ear](https://github.com/Babinci/spectral-temper/blob/v1.6.3/docs/GLOSSARY.md) · [Installation](https://github.com/Babinci/spectral-temper/blob/v1.6.3/docs/INSTALL.md)
