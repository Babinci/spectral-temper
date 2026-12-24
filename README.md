# Spectral Temper

**A free plug-in that turns harsh sound down while it sticks out, and backs off in between.**

Pull the gold **Threshold** line down and it finds the harsh frequencies by itself, across the whole spectrum. Points on the line tell it where to cut more and where to cut less.

<img src="screenshots/first-opening.png" width="800" alt="Spectral Temper just after opening. A mix plays under the gold line with three example points, and hardly anything is cut">

*This is how it opens. The gold line sits high, so only what clearly sticks out is cut. Pull **Threshold** down and more of the sound gets tamed. **Max cut** starts at 24 dB, the top of its range. Lower it when a cut goes too deep. The three points are examples you can move or delete.*

<img src="screenshots/demos/voice-harsh.webp" width="800" alt="A sung voice playing in Spectral Temper. One point is dragged onto a harsh spot at 3.4 kHz, and the coral cut comes and goes with the singing">

*A sung voice, one point at 3.4 kHz. The lower the gold line, the more gets cut. Coral is what comes out right now. It comes and goes with the harshness.*

- **Harsh spots in a voice.** A ringing note, a sharp S or a broad harsh area. Put a point on it and pull it down. The cut comes only when it sticks out.
- **Balance of a full mix or master.** Broad points hold mud and glare back when they build up. Set **Max cut** to a few dB.
- **Gentle wide shelves.** Ease the whole top or bottom end down a little, only while something there sticks out.

**Sharpness** sets how wide each cut is. With Heron, the default filter, a cut at 2 kHz is at least 1.5 octaves wide at 0% and at most a fifth of an octave at 100%. You can ease a whole area or take out one ringing note. With Swallow, **Q** sets the width instead. The CUT meter shows the deepest cut at one frequency. Coral on the graph shows how wide it reaches.

**1.6.5** • VST3, CLAP and REAPER JSFX for Windows, macOS and Linux • Stereo • Open source

[**Windows x64 installer**](https://github.com/Babinci/spectral-temper/releases/download/v1.6.5/Spectral-Temper-Windows-x64.exe) · [macOS universal](https://github.com/Babinci/spectral-temper/releases/download/v1.6.5/Spectral-Temper-macOS-universal.zip) · [Linux x86-64](https://github.com/Babinci/spectral-temper/releases/download/v1.6.5/Spectral-Temper-Linux-x86_64.tar.gz) · [REAPER JSFX](https://github.com/Babinci/spectral-temper/releases/download/v1.6.5/Spectral-Temper.jsfx) · [SHA256SUMS](https://github.com/Babinci/spectral-temper/releases/download/v1.6.5/SHA256SUMS)

ReaPack index • `https://raw.githubusercontent.com/Babinci/spectral-temper/main/index.xml`

[Install and update](docs/INSTALL.md) · [What’s new](docs/RELEASE-NOTES.md) · [Code signing policy](docs/CODE-SIGNING-POLICY.md)

## Quick start

1. Loop the harsh or crowded phrase. Lower the gold **Threshold** line until the problem starts to come down.
2. Double-click the line at a peak, or right-click the graph to add a **Low** or **High shelf**. Drag down to catch more.
3. Hold the headphone icon under the point (**Listen**) and drag to sweep by ear. Let go to hear the track. Switch on **Delta** to hear only what is being removed.
4. If words or the snap of the drums come through in Delta, back off **Depth** or set a smaller **Max cut**. Turn Delta off, match **Output** to **Bypass** and check in the mix.

<img src="screenshots/demos/drag-and-drop.webp" width="600" alt="Double-clicking the gold line on a peak, pulling the point down, then holding Listen and sweeping to find the note">

**Threshold** sets how soon it cuts, **Depth** how strongly, and **Max cut** is the limit. Two exceptions: in the bass, Heron can cut much deeper than a high Max cut, and Canopy can pass it when Sharpness, or the **Sharp** of a point, is near 100%.

## Points

A point is a bell on the gold line. It reacts to how far a frequency sticks out above its neighbours, so a quiet harsh word can trigger it just like a loud one.

**Q** sets how wide the point is. **Steepness** (**dB/oct** under Q) sets how quickly the cut fades out beside it. Low numbers blend the cut into its surroundings. High numbers keep it tight. The two are separate: change Q and Steepness stays where you put it. [How to read Steepness](docs/STEEPNESS.md)

<img src="screenshots/demos/group-q.webp" width="600" alt="Three points are selected with a box. One drag on Q narrows and widens all three, and each stays in proportion to the others">

**Move several points together.** Draw a box around them and change Freq, Threshold, Q or Steepness once. They keep their proportions. If one point is twice as narrow as another, it stays twice as narrow. When the first one reaches its limit, they all stop.

**Two bells close together add up.** Point at a dot to see both numbers: its own threshold and where the line ends up with its neighbours. With Heron they share **Max cut**. In the bass a cut can still go deeper. Shelves don’t add up. The deepest one wins. With **Link left/right** below 100%, **Threshold** and a Mid or Side point can each cut up to Max cut, so together they can go twice as deep.

## Shelves that move with the song

A shelf reacts to what sticks out anywhere on its side. Right-click the graph, add a **High shelf** where the cymbals start to crowd the vocal and pull it down until the top settles on the loud hits. The coral curve shows how much comes out. The shelf pictures use **View → Cut curtain**, which draws the cut as a curve from the top.

<img src="screenshots/demos/shelf-gentle.webp" width="600" alt="A wide high shelf on a full mix. The coral curve eases the whole top end down by a couple of dB and moves with the music">

- **Q** sets how far the flat side reaches past the dot. **Steepness** sets how fast the line comes back.
- **Sharp** decides what comes down. At 0% the whole side moves together. At 100% the shelf mostly cuts the peaks on it. A ringing note that stands out of noise comes down further as you raise Sharp. A loud note that is already close to Max cut gets about the same. The sound between the peaks usually comes back, but with a very low threshold on a dense track it can get darker instead.
- **Edge** adds cut at the very bottom of a low shelf or the very top of a high shelf.
- **Max cut** is the limit for all of it together. With Heron the bass can still go deeper. You can use as many shelves as you have points.

[Measured shelf curves](docs/EDGE.md)

<details>
<summary><b>See Q, Steepness, Sharp and Edge on a shelf</b></summary>

![Q moves the edge of the flat side of a high shelf, then Steepness makes the line come back faster](screenshots/demos/q-steepness.webp)

![Sharp goes from 0 to about 90 percent on a high shelf. The coral curve changes from the whole top end to the peaks on it](screenshots/demos/shelf-sharp.webp)

![Edge goes from 0 to 100 percent on a low shelf and the coral curve bends down toward 20 Hz](screenshots/demos/shelf-edge.webp)

</details>

## Pick the filter by ear

| What you hear | Where to start |
| --- | --- |
| The same sharp note rings on several words | **Heron** picks out a steady peak. Put a narrow point on it and leave the body of the vocal alone. |
| A bass line booms or the whole chorus gets hard | **Canopy** spreads the cut across nearby frequencies. Start wide and allow only a few dB. |
| A whistle slides with the melody | **Swallow** follows small pitch bends. Centre the point on the slide and try Q 10–12. |

[Choosing a filter](docs/WHY-THE-FILTERS.md) · [How the filters work](docs/FILTER-DESIGN.md)

## Timing and sound quality

**Live** adds no delay with any filter or shelf, so you can track through it. **Efficient** uses less processor and delays Heron by about 21 ms at 48 kHz. Your DAW lines the track up. Add up to 40 ms of **Lookahead** in Advanced if the front of a hit still gets through.

The cut moves smoothly and the audio runs at the project sample rate. [Why there’s no oversampling switch](docs/WHY-NO-OVERSAMPLING.md) has the measurements and shows where the fastest timing falls short.

## More in action

<details>
<summary><b>Mix balance, de-essing, Mid/Side, a softer or tighter cut, vocal chain</b></summary>

![Wide Canopy points on a full mix ease the low mids and the upper mids by up to 4 dB](screenshots/demos/mix-balance.webp)

![De-essing: a point near 7 kHz catches the sharp S sounds, then Delta plays only what is removed](screenshots/demos/de-essing.webp)

![One Mid point eases the centre while a high Side point calms bright wide hats](screenshots/demos/mid-side-width.webp)

![With Canopy, Sharp on one point turns a broad dip at 3.2 kHz into a narrow one](screenshots/demos/band-sharpness.webp)

![Last plug-in in a vocal chain catching the bite that saturation brought up, with a short Bypass](screenshots/demos/chain-first-last.webp)

</details>

The pictures are silent recordings of the plug-in window. The moving pictures were recorded in 1.6.1. The ones with Heron, the default filter, look different now, because Heron cuts deeper at the same settings since 1.6.2. The voice and the mix are real recordings under open licences, the rest is made-up test sound. [Who sang and played](screenshots/SOURCES.md)

## Compatibility and honest limits

- **Same sound in JSFX, VST3 and CLAP.** Stereo inserts in all three formats. In the REAPER JSFX, a point’s **Max cut**, **Edge** and threshold below −36 dB are saved with the project but have no automation envelope. In the VST3 and CLAP you can automate every point control. The ReaPack script keeps its original filename inside `Effects/` so updates do not break saved sessions. [Parameter and delay details](docs/FILTER-DESIGN.md)
- **Projects.** Projects that use Heron and were saved before 1.6.2 will sound different, because 1.6.2 repaired that filter. A VST3 or CLAP project saved with 1.6.5 needs 1.6.1 or newer: 1.5.0 and older open the plug-in with its starting values. Keep a copy of the project before you update.
- **Undo right after an edit.** The VST3 and CLAP put a drag on REAPER’s undo list when you let go of the mouse. The script cannot do that, and REAPER lists its edit about half a second later. The same goes for a wheel turn in all three formats. If you undo sooner, Spectral Temper brings the step before back when that step was made in Spectral Temper too. If it was made elsewhere in REAPER, or was a click on **A/B** or **Bypass** in the VST3 or CLAP, that step is undone as well, so wait about a second.
- **Testing.** Live-tested in REAPER `v7.86` on Linux as JSFX, VST3 and CLAP. The Windows x64 and macOS universal builds compile in CI, are **unsigned** / ad-hoc-signed (not notarized), and are not yet tested on physical Windows or Mac hardware.
- **No Audio Unit (AU) yet.** Logic Pro needs one. Use a stereo track in hosts that separate mono and stereo inserts.

## Documentation

[Graph](screenshots/spectrum.png) · [Point controls](screenshots/controls.png) · [Low shelf & Edge](screenshots/edge-low.png) · [High shelf & Edge](screenshots/edge-high.png) · [Controls by ear](docs/GLOSSARY.md) · [Starting settings](docs/WHY-THE-FILTERS.md) · [Filter design & parameters](docs/FILTER-DESIGN.md) · [Sharp & Edge](docs/EDGE.md) · [Steepness](docs/STEEPNESS.md) · [Why no oversampling](docs/WHY-NO-OVERSAMPLING.md) · [Testing](docs/TESTING.md) · [Contributing](CONTRIBUTING.md)

---

If Spectral Temper helps your mix, a star on GitHub helps others find it.

The starting point was chmaha’s Intelligent Spectral Compressor, a JSFX port of Robbert van der Helm’s Spectral Compressor. [Source credits](PROVENANCE.md)

Copyright 2026 Wojtek and contributors. You may redistribute and modify Spectral Temper under the [GNU General Public License](LICENSE), version 3 or any later version. It comes without warranty. VST is a registered trademark of Steinberg Media Technologies GmbH, registered in Europe and other countries. See [CREDITS.md](CREDITS.md) and [THIRD-PARTY-NOTICES.md](THIRD-PARTY-NOTICES.md) for third-party notices.
