# Spectral Temper

**Take 18 dB off a ringing note or ease the whole top end down by 2 dB.**

I pushed Heron to **18 dB of gain reduction** and it still sounded natural to me. That reading shows the deepest cut at one frequency. Switch on **Delta** to hear how much of the sound around it comes out.

Free, open-source spectral dynamics for vocals, instruments and full mixes • **1.6.0** • Stereo VST3, CLAP and REAPER JSFX

[**Windows x64 installer**](https://github.com/Babinci/spectral-temper/releases/download/v1.6.0/Spectral-Temper-Windows-x64.exe) · [macOS universal](https://github.com/Babinci/spectral-temper/releases/download/v1.6.0/Spectral-Temper-macOS-universal.zip) · [Linux x86-64](https://github.com/Babinci/spectral-temper/releases/download/v1.6.0/Spectral-Temper-Linux-x86_64.tar.gz) · [REAPER JSFX](https://github.com/Babinci/spectral-temper/releases/download/v1.6.0/Spectral-Temper.jsfx) · [SHA256SUMS](https://github.com/Babinci/spectral-temper/releases/download/v1.6.0/SHA256SUMS)

ReaPack index • `https://raw.githubusercontent.com/Babinci/spectral-temper/main/index.xml`

[Install and update](docs/INSTALL.md) · [Code signing policy](docs/CODE-SIGNING-POLICY.md) · [What’s new](docs/RELEASE-NOTES.md)

## Two ways to use it

**Resonance control.** If the same note rings on every loud word, put a narrow **Heron** point on it. Start at 80% Sharpness, Q 10 and 6 dB Max cut. Give it more room if the ring still pokes through. For a whistle that bends with the voice, try **Swallow**.

**Gentle spectral balance.** If the whole chorus gets bright, start with **Canopy** at 20% Sharpness, Q 0.7 and 2 dB Max cut. A wide point lets nearby peaks move separately. Choose a **High shelf** with **Sharp** at 0% to bring the whole top end down together on the loud phrases.

[Starting settings for vocals, buses and full mixes](docs/WHY-THE-FILTERS.md)

<img src="screenshots/demos/drag-and-drop.webp" width="600" alt="Pulling a point down on a peak, sweeping with Listen and watching gain reduction">

## How far does a point reach?

Select a bell or a shelf. **Q** sets its width. Drag **dB/oct** under Q to set **Steepness**, or right-click it for a list. A gentle fall blends the move into nearby notes. A steep fall keeps more of those notes untouched. Double-click to return to the original Q-linked slope. [How to read the number](docs/STEEPNESS.md)

## Find the sound you want to take out

1. Loop the phrase that gets harsh. Lower the gold **Threshold** line until you see the peaks crossing it.
2. Double-click the line at a peak. Drag down to catch more of it. Turn the wheel over the point to narrow or widen the band.
3. Hold the headphones (**Listen**) and sweep to find the note. Let go to hear the track. Use **Delta** to hear what the plug-in takes out.
4. If the words or the snap of the snare come through clearly in Delta, back off **Depth** or set a smaller **Max cut**. Switch Delta off, match the output level and check the whole mix.

## Pick the filter by ear

| What you hear | Where to start |
| --- | --- |
| The same sharp note rings on several words | **Heron** picks out a steady peak. Put a narrow point on it and leave the body of the vocal alone. |
| A bass line booms or the whole chorus gets hard | **Canopy** spreads the cut across nearby frequencies. Start wide and allow only a few dB. |
| A whistle slides with the melody | **Swallow** follows small pitch bends. Centre the point on the slide and try Q 10–12. |

**Heron and Swallow cut only at your points.** Without a point they leave the sound alone, apart from a little **Tilt**. A new instance starts with three points. Canopy also works without points, anywhere the sound crosses the gold line.

**Sharpness changes the sound differently in each filter.** With Canopy it makes the cut wider or narrower. With Heron and Swallow it narrows the coral curve and changes how deep the cut goes, but the cut you hear keeps nearly the same width. Set that width with **Q**. The coral curve of a bell is calculated, so trust **Delta** for what really comes out.

[Choosing a filter](docs/WHY-THE-FILTERS.md) · [How the filters work](docs/FILTER-DESIGN.md)

## Shelves that react

Right-click the graph and add a **High shelf** where the cymbals start to crowd the vocal. Pull the point down until the top settles on the loud hits. Drag it sideways to move the corner. A shelf cuts only while the sound on its side goes over the threshold, and the coral curve shows how much.

**Sharp** decides what comes down. At 0% the whole side moves together. At 100% the shelf finds the peaks on its side and cuts those. At 50% it does some of each. A ringing note that stands out of noise comes down further as you raise it: 3.7 dB at 0% and 5.4 dB at 100% in my test. A loud note that is already close to Max cut gets about the same at every setting. The sound between the peaks usually comes back. With a very low threshold on a dense track it can get darker instead.

**Edge** adds cut at the very bottom of a low shelf or the very top of a high shelf. **Max cut** is the limit for all of it together. You can use as many shelves as you have points. [Measured curves and settings](docs/EDGE.md)

## Bring up what is too quiet

Click **Lift** at the lower left of the graph and raise **Max lift** until the quiet words and endings come forward. Loud words stay where they are. Six green points set how much each range may rise. Each of them can add **Saturation**, soft harmonics of the part it lifts. Lift is off until you turn it up.

## Sound quality

How quickly the cut moves matters. A deep, steady cut can leave the vocal clear. A small cut that follows every cycle of a bass note can add a buzz. Spectral Temper smooths the level measurements that drive the cut and runs the audio at the project sample rate.

[Why there’s no oversampling switch](docs/WHY-NO-OVERSAMPLING.md) covers the gentle mix settings, deep parallel compression, the 17 kHz test and where the fastest timing falls short.

## Timing

**Live** adds zero samples of delay with all three filters. **Efficient** gives Heron 3 ms to separate a peak from nearby notes. Add up to 40 ms of **Lookahead** in Advanced if the front of a hit still gets through. Live remembers that setting for Efficient.

## More ways to use it

<details>
<summary>Vocal de-essing, mix balance, stereo width, Sharpness and a vocal chain</summary>

![Vocal de-essing in Spectral Temper: pulling a point down at 6.95 kHz catches only sharp sibilant bursts in coral, then Delta isolates the removed esses](screenshots/demos/de-essing.webp)

![Tonal rebalancing on a mix: sliding Sharpness toward 0% Wide produces a broad smooth coral contour calming boxy low-mids and upper-mid glare](screenshots/demos/tonal-rebalance.webp)

![Mid/Side per-point shaping: one point set to Mid eases crowded centre energy to open width while a high point set to Side tames wide bright hats](screenshots/demos/mid-side-width.webp)

![Per-point Sharpness control: dragging the top-strip Sharp slider morphs a broad coral dip at 3.2 kHz into a narrow surgical notch](screenshots/demos/band-sharpness.webp)

![Final Spectral Temper stage in a 3-plug-in vocal chain catching post-saturation upper-mid spikes, with a brief Bypass toggle revealing the raw peaks](screenshots/demos/chain-first-last.webp)

</details>

[Graph](screenshots/spectrum.png) · [Point controls](screenshots/controls.png) · [Help](screenshots/guide.png) · [Glossary](docs/GLOSSARY.md) · [Testing](docs/TESTING.md) · [Contributing](CONTRIBUTING.md)

The starting point was chmaha’s Intelligent Spectral Compressor, a JSFX port of Robbert van der Helm’s Spectral Compressor. [Source credits](PROVENANCE.md)

Copyright 2026 Wojtek and contributors. You may redistribute and modify Spectral Temper under the [GNU General Public License](LICENSE), version 3 or any later version. It comes without warranty. VST is a registered trademark of Steinberg Media Technologies GmbH, registered in Europe and other countries. See [CREDITS.md](CREDITS.md) and [THIRD-PARTY-NOTICES.md](THIRD-PARTY-NOTICES.md) for third-party notices.
