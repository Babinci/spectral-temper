# Spectral Temper v1.6.2

This version repairs Heron, the default filter. **Sharpness** now does what its name says, and Heron works without a point.

## Before you update

- **Projects that use Heron will sound different.** That goes for every version from 1.0 to 1.6.1, and Heron is the default filter. Keep a copy of a project you have already finished, or render it first. Canopy and Swallow sound the same as in 1.6.1.
- **Restart your DAW once after Update**, before you add another copy of the plug-in.
- **A VST3 or CLAP project saved here needs 1.6.1 or newer.** 1.5.0 and older open the plug-in with its starting values.
- **The REAPER script updates in ReaPack**, not with the Update button.

## Heron

**Sharpness goes from wide to narrow.** At 0% the sound around a peak comes down with it. At 100% only the peak goes. From 1.0 to 1.6.1 the slider changed how deep Heron cut, not how wide. That was my mistake.

**It needs no point.** Pull **Threshold** down and Heron cuts what sticks out above the line.

**A peak beside a point gets its cut too.** Before, Heron listened at the point only.

**Shelves follow Sharpness as well.** Point **Sharp** at 0% moves the whole side together. Around 50% the shelf follows the main Sharpness. Higher up it goes after the peaks.

**Efficient has more delay.** It is about 21 ms at 48 kHz, up from 3 ms, because Heron now listens to a longer stretch of sound before it cuts. Your DAW lines the track up. Live still adds none, so use Live for tracking.

## Good to know

In the bass Heron can’t cut as narrow as higher up. Below about 200 Hz the curve can be off by 1 to 3 dB, and a cut can go deeper than **Max cut**: by up to 6 dB at 18 dB, and by up to 15 dB at 24 dB. At 3 dB it stays within 1 dB.

With **Link left/right** below 100%, **Threshold** and a Mid or Side point can each cut up to **Max cut**, so together they can go twice as deep, and a bit more in the bass.

Swallow still cuts only at a point, and Sharpness does not change its width. Its curve now shows exactly that.

The **Updates** window offers normal releases only. The Filter menu shows just the names.

[Choosing a filter](https://github.com/Babinci/spectral-temper/blob/v1.6.2/docs/WHY-THE-FILTERS.md) · [Filter design](https://github.com/Babinci/spectral-temper/blob/v1.6.2/docs/FILTER-DESIGN.md) · [Controls by ear](https://github.com/Babinci/spectral-temper/blob/v1.6.2/docs/GLOSSARY.md) · [Installation](https://github.com/Babinci/spectral-temper/blob/v1.6.2/docs/INSTALL.md)
